// drive_task (core 0, priority 5, the highest on the control core).
// Only this task sets the motors. It sleeps on q_drive; during a 90 deg turn the
// queue timeout is the turn time, so a "stop" that arrives mid-turn is handled at once.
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

void drive_task(void *) {
    bool       turning = false;
    TickType_t turn_end = 0;
    uint32_t   turn_id = 0;
    uint32_t   turn_ms = T_TURN_MS;           // can be tuned from the console
    int        forward_pct = MOTOR_FORWARD_PCT;

    while (true) {
        TickType_t wait = portMAX_DELAY;
        if (turning) {
            const TickType_t now = xTaskGetTickCount();
            wait = static_cast<int32_t>(turn_end - now) > 0 ? turn_end - now : 0;
        }

        DriveCmd cmd;
        if (xQueueReceive(q_drive, &cmd, wait) != pdPASS) {
            // turn time is up: stop and tell the supervisor
            motors.stop();
            turning = false;
            post_event(EvType::TURN_DONE, turn_id);
            continue;
        }

        if (cmd.op == DriveOp::TUNE_TURN_MS || cmd.op == DriveOp::TUNE_FORWARD_PCT) {
            // calibration from the console: used from the next turn / forward, a running turn goes on
            if (cmd.op == DriveOp::TUNE_TURN_MS) {
                turn_ms = cmd.turn_id;
            } else {
                forward_pct = static_cast<int>(cmd.turn_id);
            }
            log_printf("drive: turn %lu ms, forward speed %d%% (put the final values in config.h)\n",
                       static_cast<unsigned long>(turn_ms), forward_pct);
            continue;
        }

        turning = false;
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
                turning = true;
                turn_id = cmd.turn_id;
                turn_end = xTaskGetTickCount() + pdMS_TO_TICKS(turn_ms);
                break;
            case DriveOp::RESET:
                motors.stop();
                motors.release_emergency_stop();
                break;
            case DriveOp::TUNE_TURN_MS:      // handled above
            case DriveOp::TUNE_FORWARD_PCT:
                break;
        }
        if (motors.is_emergency_stopped() && cmd.op != DriveOp::STOP) {
            log_printf("drive: motors locked by the limit switch\n");
        }
    }
}
