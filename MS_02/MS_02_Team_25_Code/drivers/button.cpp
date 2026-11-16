#include "button.h"

#include "hardware/gpio.h"
#include "hardware/timer.h"

Button::Button(unsigned pin, uint32_t debounce_ms)
    : pin_(pin), debounce_us_(static_cast<uint64_t>(debounce_ms) * 1000u) {}

void Button::init() {
    gpio_init(pin_);
    gpio_set_dir(pin_, GPIO_IN);
    gpio_pull_up(pin_);
    busy_wait_us(50);  // let the pull-up charge the line before the first read

    raw_last_ = read_raw();
    stable_ = raw_last_;
    last_change_us_ = time_us_64();
    pressed_event_ = false;
    released_event_ = false;
}

bool Button::read_raw() const {
    return !gpio_get(pin_);  // active LOW
}

void Button::update() {
    const bool raw = read_raw();
    const uint64_t now = time_us_64();

    if (raw != raw_last_) {
        // Still bouncing: restart the stability timer.
        raw_last_ = raw;
        last_change_us_ = now;
    } else if (raw != stable_ && (now - last_change_us_) >= debounce_us_) {
        // Stable long enough in a new state: accept it.
        stable_ = raw;
        if (stable_) {
            pressed_event_ = true;
        } else {
            released_event_ = true;
        }
    }
}

bool Button::is_pressed() {
    update();
    return stable_;
}

bool Button::was_pressed() {
    update();
    const bool ev = pressed_event_;
    pressed_event_ = false;
    return ev;
}

bool Button::was_released() {
    update();
    const bool ev = released_event_;
    released_event_ = false;
    return ev;
}
