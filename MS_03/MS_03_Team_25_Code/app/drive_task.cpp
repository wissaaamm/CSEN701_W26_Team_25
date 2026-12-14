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

        turning = false;
        switch (cmd.op) {
            case DriveOp::STOP:
                motors.stop();
                break;
            case DriveOp::FORWARD:
                motors.set(MOTOR_FORWARD_PCT, MOTOR_FORWARD_PCT);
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
                turn_end = xTaskGetTickCount() + pdMS_TO_TICKS(T_TURN_MS);
                break;
            case DriveOp::RESET:
                motors.stop();
                motors.release_emergency_stop();
                break;
        }
        if (motors.is_emergency_stopped() && cmd.op != DriveOp::STOP) {
            log_printf("drive: motors locked by the limit switch\n");
        }
    }
}
