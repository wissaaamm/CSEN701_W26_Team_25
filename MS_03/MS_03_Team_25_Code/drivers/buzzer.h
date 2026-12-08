#ifndef BUZZER_H
#define BUZZER_H

#include <cstdint>
#include "pico/time.h"
#include "pins.h"

// active buzzer: pin high = sound. beep() uses a timer so it doesn't block
class Buzzer {
public:
    explicit Buzzer(unsigned pin = PIN_BUZZER);

    void init();

    void on();
    void off();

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

    // used by the alarm callback
    volatile bool       busy_ = false;
    volatile bool       sounding_ = false;
    volatile uint32_t   beeps_left_ = 0;
    volatile alarm_id_t alarm_id_ = 0;
    uint32_t on_us_ = 0;
    uint32_t off_us_ = 0;
};

#endif
