// drive_task (core 0, priority 5, the highest on the control core).
// Only this task sets the motors. It sleeps on q_drive; during a 90 deg turn or an
// autopilot MOVE the queue timeout is the time left, so a "stop" that arrives
// mid-run is handled at once, and a newer MOVE simply replaces the running one.
#include <cstdlib>
#include <strings.h>

#include "FreeRTOS.h"
#include "task.h"

#include "config.h"
#include "log.h"
#include "motor_l298n.h"
#include "rtos_objects.h"
#include "tasks.h"

namespace {
MotorL298N motors;
}

void drive_init() {
    motors.init();
}

void drive_emergency_stop() {
    motors.emergency_stop();
}

const char *drive_tune(const char *what, const char *value) {
    struct Knob {
        const char *name;
        DriveOp     op;
        long        lo, hi;
    };
    static constexpr Knob KNOBS[] = {
        {"speed", DriveOp::TUNE_FORWARD_PCT, 1, 100}, {"left", DriveOp::TUNE_LEFT_MS, 100, 3000},
        {"right", DriveOp::TUNE_RIGHT_MS, 100, 3000}, {"turn", DriveOp::TUNE_TURN_MS, 100, 3000},
        {"show", DriveOp::TUNE_SHOW, 0, 0},
    };
    for (const Knob &k : KNOBS) {
        if (strcasecmp(what, k.name) != 0) continue;
        long v = 0;
        if (k.op != DriveOp::TUNE_SHOW) {
            char *end = nullptr;
            v = value ? std::strtol(value, &end, 10) : 0;
            if (value == nullptr || end == value || *end != '\0' || v < k.lo || v > k.hi) {
                return k.op == DriveOp::TUNE_FORWARD_PCT ? "speed must be 1..100 (%)" : "time must be 100..3000 (ms)";
            }
        }
        const DriveCmd cmd{k.op, static_cast<uint32_t>(v)};
        return xQueueSend(q_drive, &cmd, 0) == pdPASS ? nullptr : "drive queue full, try again";
    }
    return "unknown setting (speed, left, right, turn, show)";
}

void drive_task(void *) {
    bool       timed = false;         // a turn or MOVE is running until run_end
    bool       turn_running = false;  // ...and it is a turn: report TURN_DONE when it ends
    TickType_t run_end = 0;
    uint32_t   turn_id = 0;
    // calibration values, changed by drive_tune() until reboot
    int        forward_pct = MOTOR_FORWARD_PCT;
    uint32_t   left_ms = T_TURN_LEFT_MS;
    uint32_t   right_ms = T_TURN_RIGHT_MS;

    while (true) {
        TickType_t wait = portMAX_DELAY;
        if (timed) {
            const TickType_t now = xTaskGetTickCount();
            wait = static_cast<int32_t>(run_end - now) > 0 ? run_end - now : 0;
        }

        DriveCmd cmd;
        if (xQueueReceive(q_drive, &cmd, wait) != pdPASS) {
            // time is up: stop, and tell the supervisor if it was a turn
            motors.stop();
            timed = false;
            if (turn_running) post_event(EvType::TURN_DONE, turn_id);
            turn_running = false;
            continue;
        }

        if (cmd.op >= DriveOp::TUNE_FORWARD_PCT) {
            // calibration: used from the next forward / turn, a running turn goes on
            if (cmd.op == DriveOp::TUNE_FORWARD_PCT) forward_pct = static_cast<int>(cmd.turn_id);
            if (cmd.op == DriveOp::TUNE_LEFT_MS || cmd.op == DriveOp::TUNE_TURN_MS) left_ms = cmd.turn_id;
            if (cmd.op == DriveOp::TUNE_RIGHT_MS || cmd.op == DriveOp::TUNE_TURN_MS) right_ms = cmd.turn_id;
            log_printf("drive: speed %d%%, left %lu ms, right %lu ms (put the final values in config.h)\n",
                       forward_pct, static_cast<unsigned long>(left_ms), static_cast<unsigned long>(right_ms));
            net_post("TUNE speed=%d left=%lu right=%lu", forward_pct,
                     static_cast<unsigned long>(left_ms), static_cast<unsigned long>(right_ms));
            continue;
        }

        timed = false;
        turn_running = false;
        switch (cmd.op) {
            case DriveOp::STOP:
                motors.stop();
                break;
            case DriveOp::FORWARD:
                motors.set(forward_pct, forward_pct);
                break;
            case DriveOp::LEFT:    // left wheels slow, right wheels fast
            case DriveOp::RIGHT:
                if (cmd.op == DriveOp::LEFT) {
                    motors.set(MOTOR_TURN_SLOW_PCT, MOTOR_TURN_FAST_PCT);
                } else {
                    motors.set(MOTOR_TURN_FAST_PCT, MOTOR_TURN_SLOW_PCT);
                }
                timed = true;
                turn_running = true;
                turn_id = cmd.turn_id;
                run_end = xTaskGetTickCount() + pdMS_TO_TICKS(cmd.op == DriveOp::LEFT ? left_ms : right_ms);
                break;
            case DriveOp::MOVE: {  // camera autopilot: already range-checked by net_task
                const uint32_t ms = move_ms(cmd.turn_id);
                if (ms == 0) {
                    motors.stop();
                    break;
                }
                motors.set(move_left(cmd.turn_id), move_right(cmd.turn_id));
                timed = true;
                run_end = xTaskGetTickCount() + pdMS_TO_TICKS(ms);
                break;
            }
            case DriveOp::RESET:
                motors.stop();
                motors.release_emergency_stop();
                break;
            default:   // TUNE_*: handled above
                break;
        }
        if (motors.is_emergency_stopped() && cmd.op != DriveOp::STOP) {
            log_printf("drive: motors locked by the limit switch\n");
        }
    }
}
