// net_task (core 1, priority 5): joins the phone hotspot and talks UDP to the
// laptop's voice recogniser (voice_recognition/voice_bridge.py).
//
//   laptop -> car   CMD <word> <score> <seq>   voice command, answered with ACK <seq>
//                   TUNE <what> <value> <seq>   calibration typed on the laptop (see drive_tune), ACK <seq>
//                   PING <seq>                  heartbeat every 200 ms (also used to find the car)
//                   MOVE <left%> <right%> <ms>  camera autopilot, about every 100 ms while it drives.
//                                               No seq/ACK: a lost one is replaced by the next, and
//                                               each run stops by itself after <ms> (max MOVE_MAX_MS)
//   car -> laptop   ACK <seq> | PONG <seq> team25-car | STATE <name> | STATUS ... | TUNE ... | ERR ...
//
// Retried CMDs (same seq) are ACKed again but acted on once. If no packet comes
// for NET_LINK_TIMEOUT_MS the supervisor gets LINK_LOST (stops a moving car).
// Replies go to whoever sent the last valid packet, so the laptop's address
// never has to be configured; the laptop finds the car by broadcasting PING.
#include <atomic>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"

#include "lwip/ip4_addr.h"
#include "lwip/netif.h"
#include "lwip/sockets.h"

#include "FreeRTOS.h"
#include "task.h"

#include "config.h"
#include "log.h"
#include "rtos_objects.h"
#include "tasks.h"
#include "voice_cmd.h"

namespace {

constexpr const char *SEP = " \t\r\n";
constexpr uint32_t WIFI_LOST_REJOIN_MS = 3000;   // wifi down this long -> join again

int sock = -1;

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

bool wifi_up() {
    return cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA) == CYW43_LINK_UP;
}

const char *join_error(int err) {
    switch (err) {
        case PICO_ERROR_BADAUTH: return "wrong password";
        case PICO_ERROR_TIMEOUT: return "timeout (hotspot off or out of range? it must be 2.4 GHz)";
        default:                 return "connect failed";
    }
}

// Blocks only this task until the hotspot is joined. The game keeps running on core 0
// (voice commands just can't arrive yet). The Pico W's own LED is on while joined.
void wifi_join() {
    xEventGroupClearBits(eg_sys, EVT_WIFI_OK);
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, false);
    for (uint32_t attempt = 1;; ++attempt) {
        log_printf("net: joining wifi \"%s\" (try %lu)\n", WIFI_SSID, static_cast<unsigned long>(attempt));
        const int err = cyw43_arch_wifi_connect_timeout_ms(WIFI_SSID, WIFI_PASSWORD,
                                                           CYW43_AUTH_WPA2_AES_PSK, WIFI_JOIN_TIMEOUT_MS);
        if (err == 0) break;
        log_printf("net: join failed: %s\n", join_error(err));
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    // no wifi power saving: the chip would otherwise sleep between beacons and
    // delay commands by up to a few hundred ms
    cyw43_wifi_pm(&cyw43_state, CYW43_NONE_PM);
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, true);
    xEventGroupSetBits(eg_sys, EVT_WIFI_OK);
    log_printf("net: on wifi \"%s\", car address %s, UDP port %u\n", WIFI_SSID,
               ip4addr_ntoa(netif_ip4_addr(&cyw43_state.netif[CYW43_ITF_STA])), NET_UDP_PORT);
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
    cyw43_arch_enable_sta_mode();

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
    return true;
}

// whole-string integer in [lo, hi]
bool parse_long(const char *s, long lo, long hi, long &out) {
    if (s == nullptr) return false;
    char *end = nullptr;
    out = std::strtol(s, &end, 10);
    return end != s && *end == '\0' && out >= lo && out <= hi;
}

void handle_cmd(char *line) {
    VoiceCmd cmd;
    uint8_t  score = 0;
    uint32_t seq = 0;
    if (!voice_cmd_parse(line, cmd, score, &seq)) {
        cnt_bad.fetch_add(1);
        send_line("ERR bad command");
        return;
    }
    if (have_cmd_seq && seq == last_cmd_seq) {   // laptop retry, our ACK got lost
        send_line("ACK %lu", static_cast<unsigned long>(seq));
        return;
    }
    if (!post_voice(cmd, score)) {
        log_printf("net: event queue full, dropped %s\n", voice_cmd_name(cmd));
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
        send_line("PONG %s team25-car", seq ? seq : "0");
    } else if (std::strcmp(kind, "MOVE") == 0) {
        const char *l = strtok_r(nullptr, SEP, &save);
        const char *r = strtok_r(nullptr, SEP, &save);
        const char *t = strtok_r(nullptr, SEP, &save);
        long left = 0, right = 0, ms = 0;
        if (!parse_long(l, -100, 100, left) || !parse_long(r, -100, 100, right) ||
            !parse_long(t, 0, MOVE_MAX_MS, ms)) {
            cnt_bad.fetch_add(1);
            send_line("ERR bad move");
            return;
        }
        // the supervisor drops it unless the car is stopped (IDLE)
        post_event(EvType::MOVE, move_pack(static_cast<int>(left), static_cast<int>(right),
                                           static_cast<uint32_t>(ms)));
    } else if (std::strcmp(kind, "TUNE") == 0) {
        // setting a value twice is harmless, so retries need no seq check
        const char *what = strtok_r(nullptr, SEP, &save);
        const char *value = strtok_r(nullptr, SEP, &save);
        const char *seq = strtok_r(nullptr, SEP, &save);
        if (what == nullptr || value == nullptr || seq == nullptr) {
            cnt_bad.fetch_add(1);
            send_line("ERR bad tune");
            return;
        }
        if (const char *err = drive_tune(what, value)) send_line("ERR %s", err);
        send_line("ACK %s", seq);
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
        post_event(EvType::LINK_OK);
        send_line("STATE %s", state_name);
        return;
    }
    xEventGroupClearBits(eg_sys, EVT_LINK_UP);
    have_cmd_seq = false;   // the laptop may restart and reuse sequence numbers
    log_printf("net: link lost (no packet for %lu ms)\n", static_cast<unsigned long>(NET_LINK_TIMEOUT_MS));
    post_event(EvType::LINK_LOST);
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
    xQueueSend(q_net_tx, &line, 0);   // dropped if full; STATUS repeats the state anyway
}

void net_task(void *) {
    if (!start_wifi()) {
        // the game still works from the USB console
        log_printf("net: no wifi, laptop link disabled\n");
        vTaskDelete(nullptr);
        return;
    }
    wifi_join();

    char buf[72];
    uint32_t next_status = now_ms();
    uint32_t wifi_down_since = 0;
    while (true) {
        // blocks for up to NET_RX_TIMEOUT_MS, so the watchdogs below still run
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
            const bool moving = xEventGroupGetBits(eg_sys) & EVT_MOVING;
            send_line("STATUS state=%s moving=%d heap=%u", state_name, moving ? 1 : 0,
                      static_cast<unsigned>(xPortGetMinimumEverFreeHeapSize()));
            next_status = now + NET_STATUS_PERIOD_MS;
        }

        // hotspot gone (phone locked, out of range): join again
        if (wifi_up()) {
            wifi_down_since = 0;
        } else if (wifi_down_since == 0) {
            wifi_down_since = now;
        } else if (now - wifi_down_since > WIFI_LOST_REJOIN_MS) {
            log_printf("net: wifi lost, joining again\n");
            set_link(false);
            wifi_join();
            wifi_down_since = 0;
        }
    }
}
