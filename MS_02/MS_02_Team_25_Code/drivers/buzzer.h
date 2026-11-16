#ifndef BUZZER_H
#define BUZZER_H

#include <cstdint>
#include "pico/time.h"
#include "pins.h"

// Works with an active buzzer (plain on/off) or a passive one (pwm tone),
// see BUZZER_IS_ACTIVE in config.h. beep() runs on a timer and doesn't block.
class Buzzer {
public:
    explicit Buzzer(unsigned pin = PIN_BUZZER);

    void init();

    void on();
    void off();
    void tone(uint32_t freq_hz);   // passive only, active buzzer just turns on

    void beep_blocking(uint32_t count, uint32_t on_ms, uint32_t off_ms);
    bool beep(uint32_t count, uint32_t on_ms, uint32_t off_ms);
    bool error_pattern();          // 3 short beeps

    bool is_busy() const { return busy_; }
    void cancel();

private:
    static int64_t alarm_callback(alarm_id_t id, void *user_data);
    void sound_on();
    void sound_off();

    unsigned pin_;
    uint32_t tone_hz_ = 0;

    // shared with the alarm callback
    volatile bool       busy_ = false;
    volatile bool       sounding_ = false;
    volatile uint32_t   beeps_left_ = 0;
    volatile alarm_id_t alarm_id_ = 0;
    uint32_t on_us_ = 0;
    uint32_t off_us_ = 0;
};

#endif
