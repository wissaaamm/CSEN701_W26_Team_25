#include "rgb_led.h"

#include "config.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"

// wrap 254 -> level 255 is above wrap so the pin stays fully on
static constexpr uint16_t RGB_PWM_WRAP = 254;

RgbLed::RgbLed(unsigned pin_r, unsigned pin_g, unsigned pin_b)
    : pins_{pin_r, pin_g, pin_b} {}

void RgbLed::init() {
    const float div = static_cast<float>(clock_get_hz(clk_sys)) /
                      (static_cast<float>(RGB_PWM_FREQ_HZ) * (RGB_PWM_WRAP + 1));

    pwm_config cfg = pwm_get_default_config();
    pwm_config_set_clkdiv(&cfg, div);
    pwm_config_set_wrap(&cfg, RGB_PWM_WRAP);
    pwm_config_set_output_polarity(&cfg, RGB_LED_COMMON_ANODE, RGB_LED_COMMON_ANODE);

    for (unsigned pin : pins_) {
        gpio_set_function(pin, GPIO_FUNC_PWM);
        pwm_init(pwm_gpio_to_slice_num(pin), &cfg, true);
    }

    initialised_ = true;
    color_ = rgb::OFF;
    apply();
}

void RgbLed::set(uint8_t r, uint8_t g, uint8_t b) {
    color_ = {r, g, b};
    apply();
}

void RgbLed::set(RgbColor c) {
    color_ = c;
    apply();
}

void RgbLed::off() {
    set(rgb::OFF);
}

void RgbLed::set_brightness(uint8_t level) {
    brightness_ = level;
    apply();
}

void RgbLed::apply() {
    if (!initialised_) {
        return;
    }
    const uint8_t ch[3] = {color_.r, color_.g, color_.b};
    for (int i = 0; i < 3; ++i) {
        const uint16_t level = static_cast<uint16_t>((ch[i] * brightness_ + 127) / 255);
        pwm_set_gpio_level(pins_[i], level);
    }
}
