#include "console.h"

#include <cstring>

#include "pico/stdlib.h"

#include "FreeRTOS.h"
#include "task.h"

#include "log.h"
#include "net_task.h"
#include "rtos_objects.h"
#include "voice_cmd.h"

namespace {

constexpr uint32_t POLL_MS  = 20;
constexpr uint32_t IDLE_END_MS = 1000;   // no line ending after this long = end of line
constexpr size_t   LINE_MAX = 48;

char     line[LINE_MAX];
size_t   len = 0;
bool     overflow = false;
uint32_t last_char_ms = 0;

uint32_t now_ms() {
    return to_ms_since_boot(get_absolute_time());
}

// finish the current line; true if it's worth handling
bool end_line() {
    const bool ok = !overflow && len > 0;
    if (overflow) log_printf("console: line too long, ignored\n");
    line[len] = '\0';
    len = 0;
    overflow = false;
    return ok;
}

// non-blocking: true when a full line is in `line`. A line ends with \r or \n,
// or after a 1 s pause (some serial monitors send without a line ending).
bool read_line() {
    int ch;
    while ((ch = getchar_timeout_us(0)) != PICO_ERROR_TIMEOUT) {
        last_char_ms = now_ms();
        if (ch == '\r' || ch == '\n') {
            if (end_line()) return true;
        } else if (len < LINE_MAX - 1) {
            line[len++] = static_cast<char>(ch);
        } else {
            overflow = true;
        }
    }
    if ((len > 0 || overflow) && now_ms() - last_char_ms >= IDLE_END_MS) return end_line();
    return false;
}

const char *state_letter(eTaskState s) {
    switch (s) {
        case eRunning:   return "run";
        case eReady:     return "ready";
        case eBlocked:   return "block";
        case eSuspended: return "susp";
        case eDeleted:   return "del";
        default:         return "?";
    }
}

void print_stats() {
    UBaseType_t n = uxTaskGetNumberOfTasks();
    auto *tasks = static_cast<TaskStatus_t *>(pvPortMalloc(n * sizeof(TaskStatus_t)));
    if (tasks == nullptr) {
        log_printf("stats: out of memory\n");
        return;
    }
    configRUN_TIME_COUNTER_TYPE total = 0;
    n = uxTaskGetSystemState(tasks, n, &total);
    total *= configNUMBER_OF_CORES;   // run time is counted per core
    if (total == 0) total = 1;

    log_printf("%-16s %4s %5s %5s %10s %5s\n", "task", "prio", "core", "state", "free stack", "cpu%");
    for (UBaseType_t i = 0; i < n; ++i) {
        const TaskStatus_t &t = tasks[i];
        const unsigned mask = static_cast<unsigned>(t.uxCoreAffinityMask);
        const char *core = mask == 1u ? "0" : mask == 2u ? "1" : "any";
        log_printf("%-16s %4u %5s %5s %5lu words %4lu\n", t.pcTaskName,
                   static_cast<unsigned>(t.uxCurrentPriority), core, state_letter(t.eCurrentState),
                   static_cast<unsigned long>(t.usStackHighWaterMark),
                   static_cast<unsigned long>(t.ulRunTimeCounter * 100u / total));
    }
    log_printf("heap: %u free now, %u lowest ever (of %u)\n",
               static_cast<unsigned>(xPortGetFreeHeapSize()),
               static_cast<unsigned>(xPortGetMinimumEverFreeHeapSize()),
               static_cast<unsigned>(configTOTAL_HEAP_SIZE));
    const EventBits_t bits = xEventGroupGetBits(eg_sys);
    log_printf("wifi %s, laptop link %s\n", (bits & EVT_WIFI_OK) ? "up" : "down",
               (bits & EVT_LINK_UP) ? "up" : "down");
    const NetCounters c = net_counters();
    log_printf("net: %lu packets in, %lu replies out, %lu send errors, %lu bad messages\n",
               static_cast<unsigned long>(c.rx), static_cast<unsigned long>(c.tx),
               static_cast<unsigned long>(c.tx_err), static_cast<unsigned long>(c.bad));
    vPortFree(tasks);
}

void handle_line() {
    if (std::strcmp(line, "STATS") == 0 || std::strcmp(line, "stats") == 0) {
        print_stats();
        return;
    }
    VoiceEvent ev;
    if (!voice_event_parse(line, ev)) {
        log_printf("console: unknown '%s' (try: go_car forward left right stop STATS)\n", line);
        return;
    }
    if (xQueueSend(q_voice, &ev, 0) != pdPASS) log_printf("console: voice queue full\n");
}

}  // namespace

void console_task(void *) {
    TickType_t wake = xTaskGetTickCount();
    while (true) {
        while (read_line()) handle_line();
        xTaskDelayUntil(&wake, pdMS_TO_TICKS(POLL_MS));
    }
}
