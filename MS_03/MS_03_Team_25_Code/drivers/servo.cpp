#include "servo.h"

#include <cstdint>

#include "config.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"

static constexpr uint32_t SERVO_TICK_HZ = 1000000;
static constexpr uint16_t SERVO_WRAP = SERVO_TICK_HZ / SERVO_PWM_FREQ_HZ - 1;  // 19999

Servo::Servo(unsigned pin) : pin_(pin) {}

void Servo::init() {
    const float div = static_cast<float>(clock_get_hz(clk_sys)) / SERVO_TICK_HZ;

    pwm_config cfg = pwm_get_default_config();
    pwm_config_set_clkdiv(&cfg, div);
    pwm_config_set_wrap(&cfg, SERVO_WRAP);

    gpio_set_function(pin_, GPIO_FUNC_PWM);
    pwm_init(pwm_gpio_to_slice_num(pin_), &cfg, true);

    set_angle(SERVO_REST_ANGLE);
}

void Servo::set_angle(float deg) {
    if (deg < 0.0f) {
        deg = 0.0f;
    } else if (deg > 180.0f) {
        deg = 180.0f;
    }
    const float span = static_cast<float>(SERVO_MAX_PULSE_US - SERVO_MIN_PULSE_US);
    const uint32_t us = SERVO_MIN_PULSE_US + static_cast<uint32_t>(deg * span / 180.0f + 0.5f);
    pwm_set_gpio_level(pin_, static_cast<uint16_t>(us));   // 1 tick = 1 us
}
