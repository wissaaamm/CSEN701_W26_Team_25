#include "buzzer.h"

#include "hardware/gpio.h"

Buzzer::Buzzer(unsigned pin) : pin_(pin) {}

void Buzzer::init() {
    gpio_init(pin_);
    gpio_set_dir(pin_, GPIO_OUT);
    gpio_put(pin_, false);
}

void Buzzer::on() {
    gpio_put(pin_, true);
}

void Buzzer::off() {
    gpio_put(pin_, false);
}
