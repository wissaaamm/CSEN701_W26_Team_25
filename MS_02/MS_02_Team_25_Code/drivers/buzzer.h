/**
 * @file buzzer.h
 * @brief Driver for an active or passive buzzer (selected in config.h).
 *
 * - Active buzzer: the pin is simply switched HIGH/LOW.
 * - Passive buzzer: the pin outputs a 50 % PWM square wave at the tone frequency.
 *
 * beep() / error_pattern() are NON-blocking: they run from a hardware alarm,
 * so the main loop (and later audio capture) keeps running while it beeps.
 * beep_blocking() is the simple blocking version for tests.
 */
#ifndef BUZZER_H
#define BUZZER_H

#include <cstdint>
#include "pico/time.h"
#include "pins.h"

class Buzzer {
public:
    explicit Buzzer(unsigned pin = PIN_BUZZER);

    /// Configure the pin (GPIO output or PWM) and make sure the buzzer is silent.
    void init();

    /// Continuous sound on (passive: at BUZZER_DEFAULT_TONE_HZ). Cancels any beep pattern.
    void on();
    /// Silence. Cancels any beep pattern.
    void off();

    /// Continuous tone at @p freq_hz (passive buzzer only; an active buzzer
    /// just turns on, since its pitch is fixed). Range ~20..20000 Hz.
    void tone(uint32_t freq_hz);

    /// Beep @p count times: @p on_ms sound, @p off_ms silence. Blocks until done.
    void beep_blocking(uint32_t count, uint32_t on_ms, uint32_t off_ms);

    /// Same as beep_blocking() but returns immediately; runs in the background.
    /// A new call replaces any pattern still running.
    /// @return false if the alarm could not be scheduled.
    bool beep(uint32_t count, uint32_t on_ms, uint32_t off_ms);

    /// Spec error signal: 3 short beeps (non-blocking). Timings in config.h.
    bool error_pattern();

    /// true while a non-blocking beep pattern is still running.
    bool is_busy() const { return busy_; }

    /// Stop a running beep pattern and silence the buzzer.
    void cancel();

private:
    static int64_t alarm_callback(alarm_id_t id, void *user_data);
    void sound_on();   // raw on, does not touch the pattern state
    void sound_off();  // raw off, does not touch the pattern state

    unsigned pin_;
    uint32_t tone_hz_ = 0;

    // Shared with the alarm callback (runs in IRQ context).
    volatile bool       busy_ = false;
    volatile bool       sounding_ = false;
    volatile uint32_t   beeps_left_ = 0;
    volatile alarm_id_t alarm_id_ = 0;
    uint32_t on_us_ = 0;
    uint32_t off_us_ = 0;
};

#endif // BUZZER_H
