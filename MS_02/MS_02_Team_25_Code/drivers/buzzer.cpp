#include "buzzer.h"

#include "config.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

Buzzer::Buzzer(unsigned pin) : pin_(pin) {}

void Buzzer::init() {
    if (BUZZER_IS_ACTIVE) {
        gpio_init(pin_);
        gpio_set_dir(pin_, GPIO_OUT);
        gpio_put(pin_, false);
    } else {
        gpio_set_function(pin_, GPIO_FUNC_PWM);
        pwm_set_gpio_level(pin_, 0);
        pwm_set_enabled(pwm_gpio_to_slice_num(pin_), true);
        tone_hz_ = 0;
    }
    busy_ = false;
    sounding_ = false;
}

void Buzzer::sound_on() {
    if (BUZZER_IS_ACTIVE) {
        gpio_put(pin_, true);
        return;
    }
    // passive: smallest divider that fits the period in 16 bits, 50% duty
    const uint32_t freq = tone_hz_ ? tone_hz_ : BUZZER_DEFAULT_TONE_HZ;
    const uint32_t sys_hz = clock_get_hz(clk_sys);
    uint32_t div = sys_hz / (freq * 65536u) + 1u;
    if (div > 255u) {
        div = 255u;
    }
    uint32_t wrap = sys_hz / (div * freq) - 1u;
    if (wrap > 65535u) {
        wrap = 65535u;
    }
    const unsigned slice = pwm_gpio_to_slice_num(pin_);
    pwm_set_clkdiv_int_frac(slice, static_cast<uint8_t>(div), 0);
    pwm_set_wrap(slice, static_cast<uint16_t>(wrap));
    pwm_set_gpio_level(pin_, static_cast<uint16_t>((wrap + 1u) / 2u));
}

void Buzzer::sound_off() {
    if (BUZZER_IS_ACTIVE) {
        gpio_put(pin_, false);
    } else {
        pwm_set_gpio_level(pin_, 0);
    }
}

void Buzzer::on() {
    cancel();
    tone_hz_ = 0;
    sound_on();
}

void Buzzer::off() {
    cancel();
}

void Buzzer::tone(uint32_t freq_hz) {
    cancel();
    tone_hz_ = freq_hz;
    sound_on();
}

void Buzzer::beep_blocking(uint32_t count, uint32_t on_ms, uint32_t off_ms) {
    cancel();
    tone_hz_ = 0;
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
    tone_hz_ = 0;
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
    // irqs off so the alarm can't run while we grab and clear the state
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

// runs in irq context. returning > 0 reschedules, 0 stops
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
