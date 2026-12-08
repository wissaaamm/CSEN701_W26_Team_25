#include "net_task.h"

#include <atomic>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"

#include "lwip/ip4_addr.h"
#include "lwip/sockets.h"

#include "FreeRTOS.h"
#include "task.h"

#include "config.h"
extern "C" {
#include "dhcpserver.h"   // C code from pico-examples
}
#include "log.h"
#include "rtos_objects.h"
#include "voice_cmd.h"

namespace {

constexpr const char *SEP = " \t\r\n";

dhcp_server_t dhcp;
int           sock = -1;

sockaddr_in laptop{};            // where replies go: sender of the last valid packet
bool        have_laptop = false;
bool        link_up = false;
uint32_t    last_rx_ms = 0;

uint32_t last_cmd_seq = 0;       // retries of the same CMD are ACKed but not acted on twice
bool     have_cmd_seq = false;

char state_name[sizeof(NetLine::text)] = "?";   // last state the game reported, for STATUS lines

// diagnostics for STATS: written only by net_task, read by the console (atomic, no lock needed)
std::atomic<uint32_t> cnt_rx{0}, cnt_tx{0}, cnt_tx_err{0}, cnt_bad{0};

uint32_t now_ms() {
    return to_ms_since_boot(get_absolute_time());
}

void send_line(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void send_line(const char *fmt, ...) {
    if (!have_laptop) return;
    char buf[64];
    va_list args;
    va_start(args, fmt);
    const int n = vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    if (n <= 0) return;
    const size_t len = n < static_cast<int>(sizeof(buf)) ? static_cast<size_t>(n) : sizeof(buf) - 1;
    if (lwip_sendto(sock, buf, len, 0, reinterpret_cast<const sockaddr *>(&laptop), sizeof(laptop)) < 0) {
        if (cnt_tx_err.fetch_add(1) == 0) log_printf("net: sendto failed, errno %d\n", errno);
    } else {
        cnt_tx.fetch_add(1);
    }
}

bool start_wifi() {
    if (cyw43_arch_init() != 0) {
        log_printf("net: wifi chip init failed\n");
        return false;
    }
    // the wifi driver task is already on this core (cyw43_arch_init pins it to the
    // caller's core); lwIP creates its tcpip_thread without a core, so pin it here
    // too, keeping all network work off the motor-control core
    if (TaskHandle_t tcpip = xTaskGetHandle("tcpip_thread")) {
        vTaskCoreAffinitySet(tcpip, 1u << CORE_NET);
    }
    cyw43_arch_enable_ap_mode(WIFI_AP_SSID, WIFI_AP_PASSWORD, CYW43_AUTH_WPA2_AES_PSK);

    ip4_addr_t gw, mask;
    gw.addr = PP_HTONL(CYW43_DEFAULT_IP_AP_ADDRESS);    // 192.168.4.1
    mask.addr = PP_HTONL(CYW43_DEFAULT_IP_MASK);
    cyw43_arch_lwip_begin();                            // raw lwIP calls need the lwIP lock
    dhcp_server_init(&dhcp, &cyw43_state.netif[CYW43_ITF_AP], &gw, &mask);
    cyw43_arch_lwip_end();
    if (dhcp.udp == nullptr) log_printf("net: DHCP server could not start (no UDP pcb)\n");

    sock = lwip_socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        log_printf("net: socket failed\n");
        return false;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = PP_HTONS(NET_UDP_PORT);
    addr.sin_addr.s_addr = PP_HTONL(INADDR_ANY);
    if (lwip_bind(sock, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) < 0) {
        log_printf("net: bind failed\n");
        return false;
    }
    timeval tv{};
    tv.tv_usec = NET_RX_TIMEOUT_MS * 1000;
    lwip_setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    log_printf("net: wifi \"%s\" up, laptop -> 192.168.4.1:%u\n", WIFI_AP_SSID, NET_UDP_PORT);
    return true;
}

void handle_cmd(char *line) {
    VoiceEvent ev;
    uint32_t seq = 0;
    if (!voice_event_parse(line, ev, &seq)) {
        cnt_bad.fetch_add(1);
        send_line("ERR bad command");
        return;
    }
    if (have_cmd_seq && seq == last_cmd_seq) {   // laptop retry, ACK got lost
        send_line("ACK %lu", static_cast<unsigned long>(seq));
        return;
    }
    if (xQueueSend(q_voice, &ev, 0) != pdPASS) {
        log_printf("net: voice queue full, dropped %s\n", voice_cmd_name(ev.cmd));
        return;   // no ACK, the laptop will retry
    }
    last_cmd_seq = seq;
    have_cmd_seq = true;
    send_line("ACK %lu", static_cast<unsigned long>(seq));
}

void handle_packet(char *msg) {
    if (std::strncmp(msg, "CMD ", 4) == 0) {
        handle_cmd(msg);
        return;
    }
    char *save = nullptr;
    const char *kind = strtok_r(msg, SEP, &save);
    if (kind == nullptr) return;
    if (std::strcmp(kind, "PING") == 0) {
        const char *seq = strtok_r(nullptr, SEP, &save);
        send_line("PONG %s", seq ? seq : "0");
    } else {
        cnt_bad.fetch_add(1);
        send_line("ERR unknown message");
    }
}

void set_link(bool up) {
    if (up == link_up) return;
    link_up = up;
    if (up) {
        xEventGroupSetBits(eg_sys, EVT_LINK_UP);
        log_printf("net: link up, laptop %s\n", ip4addr_ntoa(reinterpret_cast<const ip4_addr_t *>(&laptop.sin_addr)));
        send_line("STATE %s", state_name);
        return;
    }
    xEventGroupClearBits(eg_sys, EVT_LINK_UP);
    have_cmd_seq = false;   // the laptop may restart and reuse sequence numbers
    log_printf("net: link lost (no packet for %lu ms)\n", static_cast<unsigned long>(NET_LINK_TIMEOUT_MS));
    if (LINK_LOSS_STOPS_CAR) {
        // "stop" can't reach the car any more, so stop it ourselves
        VoiceEvent stop{VoiceCmd::STOP, 0, now_ms()};
        xQueueSend(q_voice, &stop, 0);
    }
}

void send_queued_lines() {
    NetLine line;
    while (xQueueReceive(q_net_tx, &line, 0) == pdPASS) {
        if (std::strncmp(line.text, "STATE ", 6) == 0) {
            std::snprintf(state_name, sizeof(state_name), "%s", line.text + 6);
        }
        if (link_up) send_line("%s", line.text);
    }
}

}  // namespace

NetCounters net_counters() {
    return {cnt_rx.load(), cnt_tx.load(), cnt_tx_err.load(), cnt_bad.load()};
}

void net_post(const char *fmt, ...) {
    NetLine line;
    va_list args;
    va_start(args, fmt);
    vsnprintf(line.text, sizeof(line.text), fmt, args);
    va_end(args);
    xQueueSend(q_net_tx, &line, 0);
}

void net_task(void *) {
    if (!start_wifi()) {
        // the car still works from the USB console; just stop here
        log_printf("net: no wifi, laptop link disabled\n");
        vTaskDelete(nullptr);
        return;
    }
    xEventGroupSetBits(eg_sys, EVT_WIFI_OK);

    char buf[72];
    uint32_t next_status = now_ms();
    while (true) {
        // blocks for up to NET_RX_TIMEOUT_MS, so the watchdog/status below still run
        sockaddr_in from{};
        socklen_t from_len = sizeof(from);
        const int n = lwip_recvfrom(sock, buf, sizeof(buf) - 1, 0,
                                    reinterpret_cast<sockaddr *>(&from), &from_len);
        const uint32_t now = now_ms();
        if (n > 0) {
            buf[n] = '\0';
            cnt_rx.fetch_add(1);
            laptop = from;
            have_laptop = true;
            last_rx_ms = now;
            set_link(true);
            handle_packet(buf);
        }

        if (link_up && now - last_rx_ms > NET_LINK_TIMEOUT_MS) set_link(false);

        send_queued_lines();

        if (link_up && static_cast<int32_t>(now - next_status) >= 0) {
            send_line("STATUS state=%s link=1 heap=%u", state_name,
                      static_cast<unsigned>(xPortGetMinimumEverFreeHeapSize()));
            next_status = now + NET_STATUS_PERIOD_MS;
        }
    }
}
