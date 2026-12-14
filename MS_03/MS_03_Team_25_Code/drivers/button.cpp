#include "button.h"

#include "hardware/gpio.h"
#include "hardware/timer.h"

Button::Button(unsigned pin, uint32_t debounce_ms)
    : pin_(pin), debounce_us_(static_cast<uint64_t>(debounce_ms) * 1000u) {}

void Button::init() {
    gpio_init(pin_);
    gpio_set_dir(pin_, GPIO_IN);
    gpio_pull_up(pin_);
    busy_wait_us(50);   // let the pull-up settle (runs once, before the scheduler)

    raw_last_ = read_raw();
    stable_ = raw_last_;
    last_change_us_ = time_us_64();
}

bool Button::read_raw() const {
    return !gpio_get(pin_);
}

// the level must stay the same for debounce_ms before it counts
bool Button::was_pressed() {
    const bool raw = read_raw();
    const uint64_t now = time_us_64();

    if (raw != raw_last_) {
        raw_last_ = raw;
        last_change_us_ = now;
        return false;
    }
    if (raw != stable_ && (now - last_change_us_) >= debounce_us_) {
        stable_ = raw;
        return stable_;
    }
    return false;
}
