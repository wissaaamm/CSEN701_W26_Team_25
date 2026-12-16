// feedback_task (core 0, priority 2): RGB LED, buzzer and reward servo.
// Patterns (3 beeps, the servo hold) are stepped with queue-receive timeouts,
// so the task never sleeps blindly and a reset in the middle of a pattern is
// handled at once.
#include <algorithm>

#include "FreeRTOS.h"
#include "task.h"

#include "buzzer.h"
#include "config.h"
#include "log.h"
#include "rgb_led.h"
#include "rtos_objects.h"
#include "servo.h"
#include "tasks.h"

namespace {

RgbLed led;
Buzzer buzzer;
Servo  servo;

// ticks left until `at` (0 if already reached)
TickType_t until(TickType_t at, TickType_t now) {
    return static_cast<int32_t>(at - now) > 0 ? at - now : 0;
}

bool reached(TickType_t at, TickType_t now) {
    return static_cast<int32_t>(at - now) <= 0;
}

}  // namespace

void feedback_init() {
    led.init();
    buzzer.init();
    servo.init();
}

void feedback_fault_led() {
    led.set(rgb::RED);
}

void feedback_task(void *) {
    uint32_t   beeps_left = 0;   // beeps still to finish in the error pattern
    bool       buzz_on = false;
    TickType_t beep_at = 0;      // next buzzer on/off edge
    bool       reward_out = false;
    TickType_t servo_back_at = 0;

    while (true) {
        TickType_t now = xTaskGetTickCount();
        TickType_t wait = portMAX_DELAY;
        if (beeps_left > 0) wait = std::min(wait, until(beep_at, now));
        if (reward_out) wait = std::min(wait, until(servo_back_at, now));

        FeedbackCmd cmd;
        if (xQueueReceive(q_feedback, &cmd, wait) == pdPASS) {
            now = xTaskGetTickCount();
            switch (cmd.op) {
                case FbOp::LED:
                    led.set(cmd.color);
                    break;
                case FbOp::ERROR_BEEPS:   // (re)start the pattern
                    beeps_left = BUZZER_ERROR_BEEPS;
                    buzzer.on();
                    buzz_on = true;
                    beep_at = now + pdMS_TO_TICKS(BUZZER_ERROR_ON_MS);
                    break;
                case FbOp::REWARD:
                    servo.set_angle(SERVO_RELEASE_ANGLE);
                    reward_out = true;
                    servo_back_at = now + pdMS_TO_TICKS(SERVO_RELEASE_HOLD_MS);
                    log_printf("reward: servo at %.0f deg\n", static_cast<double>(SERVO_RELEASE_ANGLE));
                    break;
                case FbOp::ALL_OFF:
                    led.off();
                    buzzer.off();
                    beeps_left = 0;
                    buzz_on = false;
                    servo.set_angle(SERVO_REST_ANGLE);
                    reward_out = false;
                    break;
                case FbOp::SERVO_ANGLE:   // console calibration, stays until the next reset/reward
                    servo.set_angle(cmd.angle);
                    reward_out = false;
                    log_printf("servo: %u deg\n", static_cast<unsigned>(cmd.angle));
                    break;
            }
        }

        now = xTaskGetTickCount();
        if (beeps_left > 0 && reached(beep_at, now)) {
            if (buzz_on) {
                buzzer.off();
                buzz_on = false;
                if (--beeps_left > 0) beep_at = now + pdMS_TO_TICKS(BUZZER_ERROR_OFF_MS);
            } else {
                buzzer.on();
                buzz_on = true;
                beep_at = now + pdMS_TO_TICKS(BUZZER_ERROR_ON_MS);
            }
        }
        if (reward_out && reached(servo_back_at, now)) {
            servo.set_angle(SERVO_REST_ANGLE);
            reward_out = false;
            log_printf("reward: released, servo back at rest\n");
        }
    }
}
