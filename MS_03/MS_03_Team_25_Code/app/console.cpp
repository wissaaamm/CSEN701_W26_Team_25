// console_task (core 0, priority 1): USB serial debug console, best effort.
//   go_car / forward / left / right / stop   same as a voice command from the laptop
//   button / limit                           pretend the start button / win switch was pressed
//   stats                                    tasks: priority, core, free stack, CPU %; heap; wifi
//   speed <pct> / left <ms> / right <ms>     calibration until reboot: forward speed, 90 deg turn times
//   turn <ms> / tune                         both turn times / print the current values
//   servo <deg>                              calibration: move the reward servo to 0..180 deg
#include <cstdlib>
#include <cstring>
#include <strings.h>

#include "pico/stdlib.h"

#include "FreeRTOS.h"
#include "task.h"

#include "config.h"
#include "log.h"
#include "rtos_objects.h"
#include "tasks.h"
#include "voice_cmd.h"

namespace {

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

const char *state_text(eTaskState s) {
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
                   static_cast<unsigned>(t.uxCurrentPriority), core, state_text(t.eCurrentState),
                   static_cast<unsigned long>(t.usStackHighWaterMark),
                   static_cast<unsigned long>(t.ulRunTimeCounter * 100u / total));
    }
    log_printf("heap: %u free now, %u lowest ever (of %u)\n",
               static_cast<unsigned>(xPortGetFreeHeapSize()),
               static_cast<unsigned>(xPortGetMinimumEverFreeHeapSize()),
               static_cast<unsigned>(configTOTAL_HEAP_SIZE));
    const EventBits_t bits = xEventGroupGetBits(eg_sys);
    log_printf("wifi \"%s\" %s, laptop link %s, car %s\n", WIFI_SSID,
               (bits & EVT_WIFI_OK) ? "joined" : "not joined", (bits & EVT_LINK_UP) ? "up" : "down",
               (bits & EVT_MOVING) ? "moving" : "not moving");
    const NetCounters c = net_counters();
    log_printf("net: %lu packets in, %lu replies out, %lu send errors, %lu bad messages\n",
               static_cast<unsigned long>(c.rx), static_cast<unsigned long>(c.tx),
               static_cast<unsigned long>(c.tx_err), static_cast<unsigned long>(c.bad));
    vPortFree(tasks);
}

// "speed 56" / "left 650" / "right 700" / "turn 700" / "tune": calibration, true if it was one.
// "left" / "right" alone are still drive commands.
bool handle_tune() {
    char *space = strchr(line, ' ');
    if (space == nullptr) {
        if (strcasecmp(line, "tune") != 0) return false;
        const char *err = drive_tune("show", nullptr);
        if (err) log_printf("console: %s\n", err);
        return true;
    }
    *space = '\0';
    const char *value = space + 1;
    while (*value == ' ') ++value;
    if (strcasecmp(line, "speed") != 0 && strcasecmp(line, "turn") != 0 &&
        strcasecmp(line, "left") != 0 && strcasecmp(line, "right") != 0) {
        *space = ' ';
        return false;
    }
    const char *err = drive_tune(line, value);
    if (err) log_printf("console: %s\n", err);
    return true;
}

// "servo 90": sent to feedback_task, which owns the servo
bool handle_servo(const char *arg) {
    char *end = nullptr;
    const long v = strtol(arg, &end, 10);
    if (end == arg || *end != '\0' || v < 0 || v > 180) {
        log_printf("console: give a number 0..180 deg\n");
        return true;
    }
    FeedbackCmd cmd{FbOp::SERVO_ANGLE, rgb::OFF};
    cmd.angle = static_cast<uint8_t>(v);
    return xQueueSend(q_feedback, &cmd, 0) == pdPASS;
}

void handle_line() {
    bool ok = true;
    if (strcasecmp(line, "stats") == 0) {
        print_stats();
        return;
    }
    if (handle_tune()) return;
    if (strncasecmp(line, "servo ", 6) == 0) {
        if (!handle_servo(line + 6)) log_printf("console: feedback queue full\n");
        return;
    }
    if (strcasecmp(line, "button") == 0) {
        ok = post_event(EvType::BUTTON);
    } else if (strcasecmp(line, "limit") == 0) {
        drive_emergency_stop();   // same as the real switch's interrupt
        ok = post_event(EvType::LIMIT);
    } else {
        VoiceCmd cmd;
        uint8_t  score = 100;
        if (!voice_cmd_parse(line, cmd, score)) {
            log_printf("console: unknown '%s' (try: button go_car forward left right stop limit stats, speed <pct>, left/right/turn <ms>, tune, servo <deg>)\n", line);
            return;
        }
        ok = post_voice(cmd, score);
    }
    if (!ok) log_printf("console: event queue full\n");
}

}  // namespace

void console_task(void *) {
    TickType_t wake = xTaskGetTickCount();
    while (true) {
        while (read_line()) handle_line();
        xTaskDelayUntil(&wake, pdMS_TO_TICKS(CONSOLE_PERIOD_MS));
    }
}
