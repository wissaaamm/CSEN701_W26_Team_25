#include "buzzer.h"

#include "config.h"
#include "hardware/gpio.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

Buzzer::Buzzer(unsigned pin) : pin_(pin) {}

void Buzzer::init() {
    gpio_init(pin_);
    gpio_set_dir(pin_, GPIO_OUT);
    gpio_put(pin_, false);
    busy_ = false;
    sounding_ = false;
}

void Buzzer::sound_on() {
    gpio_put(pin_, true);
}

void Buzzer::sound_off() {
    gpio_put(pin_, false);
}

void Buzzer::on() {
    cancel();
    sound_on();
}

void Buzzer::off() {
    cancel();
}

void Buzzer::beep_blocking(uint32_t count, uint32_t on_ms, uint32_t off_ms) {
    cancel();
    for (uint32_t i = 0; i < count; ++i) {
        sound_on();
        sleep_ms(on_ms);
        sound_off();
        if (i + 1 < count) {
            sleep_ms(off_ms);
        }
    }
}

bool Buzzer::beep(uint32_t count, uint32_t on_ms, uint32_t off_ms) {
    cancel();
    if (count == 0) {
        return true;
    }
    on_us_ = on_ms * 1000u;
    off_us_ = off_ms * 1000u;
    beeps_left_ = count;
    sounding_ = true;
    busy_ = true;
    sound_on();

    const alarm_id_t id = add_alarm_in_us(on_us_, &Buzzer::alarm_callback, this, true);
    if (id < 0) {
        busy_ = false;
        sounding_ = false;
        sound_off();
        return false;
    }
    if (id > 0) {   // 0 means it already fired
        alarm_id_ = id;
    }
    return true;
}

bool Buzzer::error_pattern() {
    return beep(BUZZER_ERROR_BEEPS, BUZZER_ERROR_ON_MS, BUZZER_ERROR_OFF_MS);
}

void Buzzer::cancel() {
    // irqs off so the alarm doesn't run in the middle
    const uint32_t irq = save_and_disable_interrupts();
    const bool was_busy = busy_;
    const alarm_id_t id = alarm_id_;
    busy_ = false;
    sounding_ = false;
    alarm_id_ = 0;
    restore_interrupts(irq);

    if (was_busy && id > 0) {
        cancel_alarm(id);
    }
    sound_off();
}

// runs in irq. return 0 to stop, > 0 to run again after that many us
int64_t Buzzer::alarm_callback(alarm_id_t, void *user_data) {
    Buzzer *self = static_cast<Buzzer *>(user_data);

    if (!self->busy_) {
        self->sound_off();
        return 0;
    }

    if (self->sounding_) {
        self->sound_off();
        self->sounding_ = false;
        self->beeps_left_ = self->beeps_left_ - 1;
        if (self->beeps_left_ == 0) {
            self->busy_ = false;
            self->alarm_id_ = 0;
            return 0;
        }
        return self->off_us_;
    }

    self->sound_on();
    self->sounding_ = true;
    return self->on_us_;
}
