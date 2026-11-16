#include "motor_l298n.h"

#include <initializer_list>

#include "config.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"

// level = duty% * 10, and 1000 (> wrap) means fully on
static constexpr uint16_t MOTOR_PWM_WRAP = 999;

MotorL298N::MotorL298N(unsigned ena, unsigned in1, unsigned in2,
                       unsigned enb, unsigned in3, unsigned in4)
    : left_{ena, in1, in2, MOTOR_LEFT_INVERT},
      right_{enb, in3, in4, MOTOR_RIGHT_INVERT} {}

void MotorL298N::init() {
    const float div = static_cast<float>(clock_get_hz(clk_sys)) /
                      (static_cast<float>(MOTOR_PWM_FREQ_HZ) * (MOTOR_PWM_WRAP + 1));

    pwm_config cfg = pwm_get_default_config();
    pwm_config_set_clkdiv(&cfg, div);
    pwm_config_set_wrap(&cfg, MOTOR_PWM_WRAP);

    for (const Side *s : {&left_, &right_}) {
        gpio_init(s->in_a);
        gpio_set_dir(s->in_a, GPIO_OUT);
        gpio_put(s->in_a, false);
        gpio_init(s->in_b);
        gpio_set_dir(s->in_b, GPIO_OUT);
        gpio_put(s->in_b, false);

        gpio_set_function(s->en, GPIO_FUNC_PWM);
        pwm_set_gpio_level(s->en, 0);
        pwm_init(pwm_gpio_to_slice_num(s->en), &cfg, true);
    }
    stop();
}

// any non-zero speed gets mapped to MIN_DUTY..100% so the motors don't just hum
uint16_t MotorL298N::pct_to_level(int magnitude_pct) {
    if (magnitude_pct <= 0) {
        return 0;
    }
    if (magnitude_pct > 100) {
        magnitude_pct = 100;
    }
    const int duty = MOTOR_MIN_DUTY_PCT + (100 - MOTOR_MIN_DUTY_PCT) * magnitude_pct / 100;
    return static_cast<uint16_t>(duty * (MOTOR_PWM_WRAP + 1) / 100);
}

void MotorL298N::drive(const Side &s, int pct) {
    bool forward = pct >= 0;
    if (s.invert) {
        forward = !forward;
    }
    const int magnitude = pct >= 0 ? pct : -pct;

    if (magnitude == 0) {
        pwm_set_gpio_level(s.en, 0);
        gpio_put(s.in_a, false);
        gpio_put(s.in_b, false);
        return;
    }
    const bool dir_ok = gpio_get_out_level(s.in_a) == forward &&
                        gpio_get_out_level(s.in_b) == !forward;
    if (!dir_ok) {
        pwm_set_gpio_level(s.en, 0);
        gpio_put(s.in_a, forward);
        gpio_put(s.in_b, !forward);
    }
    pwm_set_gpio_level(s.en, pct_to_level(magnitude));

    // the limit switch ISR might have fired in the middle of this, undo if so
    if (locked_) {
        pwm_set_gpio_level(s.en, 0);
    }
}

void MotorL298N::set_left(int pct) {
    if (locked_) return;
    if (pct > 100) pct = 100;
    if (pct < -100) pct = -100;
    left_pct_ = pct;
    drive(left_, pct);
}

void MotorL298N::set_right(int pct) {
    if (locked_) return;
    if (pct > 100) pct = 100;
    if (pct < -100) pct = -100;
    right_pct_ = pct;
    drive(right_, pct);
}

void MotorL298N::set(int left_pct, int right_pct) {
    set_left(left_pct);
    set_right(right_pct);
}

void MotorL298N::stop() {
    pwm_set_gpio_level(left_.en, 0);
    pwm_set_gpio_level(right_.en, 0);
    left_pct_ = 0;
    right_pct_ = 0;
}

void MotorL298N::emergency_stop() {
    locked_ = true;   // has to be set before stop(), see drive()
    stop();
}

void MotorL298N::brake() {
    for (const Side *s : {&left_, &right_}) {
        gpio_put(s->in_a, false);
        gpio_put(s->in_b, false);
        pwm_set_gpio_level(s->en, MOTOR_PWM_WRAP + 1);
    }
    left_pct_ = 0;
    right_pct_ = 0;
}
