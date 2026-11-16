#include "servo.h"

#include "config.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "pico/stdlib.h"

// 1 MHz counter tick -> one count = 1 us.
static constexpr uint32_t SERVO_TICK_HZ = 1000000;
static constexpr uint16_t SERVO_WRAP = SERVO_TICK_HZ / SERVO_PWM_FREQ_HZ - 1;  // 19999

Servo::Servo(unsigned pin) : pin_(pin) {}

void Servo::init() {
    // Derived from the real system clock, so it stays correct if the clock
    // is changed later with set_sys_clock_khz().
    const float div = static_cast<float>(clock_get_hz(clk_sys)) / SERVO_TICK_HZ;

    pwm_config cfg = pwm_get_default_config();
    pwm_config_set_clkdiv(&cfg, div);
    pwm_config_set_wrap(&cfg, SERVO_WRAP);

    gpio_set_function(pin_, GPIO_FUNC_PWM);
    pwm_init(pwm_gpio_to_slice_num(pin_), &cfg, true);

    busy_ = false;
    set_angle(SERVO_REST_ANGLE);
}

void Servo::set_pulse_us(uint32_t us) {
    if (us < SERVO_MIN_PULSE_US) {
        us = SERVO_MIN_PULSE_US;
    } else if (us > SERVO_MAX_PULSE_US) {
        us = SERVO_MAX_PULSE_US;
    }
    pulse_us_ = us;
    angle_ = static_cast<float>(us - SERVO_MIN_PULSE_US) * 180.0f /
             static_cast<float>(SERVO_MAX_PULSE_US - SERVO_MIN_PULSE_US);
    pwm_set_gpio_level(pin_, static_cast<uint16_t>(us));
}

void Servo::set_angle(float deg) {
    if (deg < 0.0f) {
        deg = 0.0f;
    } else if (deg > 180.0f) {
        deg = 180.0f;
    }
    const float span = static_cast<float>(SERVO_MAX_PULSE_US - SERVO_MIN_PULSE_US);
    const uint32_t us = SERVO_MIN_PULSE_US + static_cast<uint32_t>(deg * span / 180.0f + 0.5f);
    set_pulse_us(us);
    angle_ = deg;  // keep the exact requested angle
}

void Servo::disable() {
    pwm_set_gpio_level(pin_, 0);
}

void Servo::release_reward_blocking() {
    set_angle(SERVO_RELEASE_ANGLE);
    sleep_ms(SERVO_RELEASE_HOLD_MS);
    set_angle(SERVO_REST_ANGLE);
}

bool Servo::release_reward() {
    if (busy_) {
        return true;  // already releasing
    }
    set_angle(SERVO_RELEASE_ANGLE);
    busy_ = true;
    const alarm_id_t id = add_alarm_in_ms(SERVO_RELEASE_HOLD_MS, &Servo::return_callback, this, true);
    if (id < 0) {
        busy_ = false;
        return false;
    }
    if (id > 0) {
        alarm_id_ = id;
    }
    return true;
}

// IRQ context: only touches the PWM compare register.
int64_t Servo::return_callback(alarm_id_t /*id*/, void *user_data) {
    Servo *self = static_cast<Servo *>(user_data);
    self->set_angle(SERVO_REST_ANGLE);
    self->alarm_id_ = 0;
    self->busy_ = false;
    return 0;  // one-shot
}
