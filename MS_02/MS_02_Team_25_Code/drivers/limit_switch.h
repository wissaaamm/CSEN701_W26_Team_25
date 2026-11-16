/**
 * @file limit_switch.h
 * @brief Win limit switch (KW11-3Z, COM + NO), internal pull-up, active LOW.
 *
 * Interrupt driven: a falling edge fires a GPIO IRQ, so the press is seen
 * immediately even while the main loop is busy. An optional callback runs
 * inside the ISR. Use it only for something tiny and ISR-safe, such as
 * MotorL298N::stop(), so the car halts at once. Everything else (LED, servo,
 * buzzer) should poll triggered() from the main loop.
 *
 * Debounce: a falling edge counts only if the line had no edges for
 * LIMIT_SWITCH_DEBOUNCE_MS before it. The first edge of a real press is
 * accepted with zero delay; bounce and release chatter are ignored.
 *
 * Only one LimitSwitch object may be initialised (the ISR uses a static pointer).
 */
#ifndef LIMIT_SWITCH_H
#define LIMIT_SWITCH_H

#include <cstdint>
#include "config.h"
#include "pins.h"

class LimitSwitch {
public:
    /// Function called from the ISR on each accepted press. Must be short and ISR-safe.
    using Callback = void (*)(void *ctx);

    explicit LimitSwitch(unsigned pin = PIN_LIMIT_SWITCH,
                         uint32_t debounce_ms = LIMIT_SWITCH_DEBOUNCE_MS);

    /// Configure the pin (input, pull-up) and enable the edge interrupt.
    void init();

    /// Register (or clear with nullptr) the ISR callback.
    void set_callback(Callback cb, void *ctx = nullptr);

    /// Raw current level: true while the lever is held down.
    bool is_pressed() const;

    /// true if a press has been latched since the last clear().
    bool triggered() const { return triggered_; }

    /// Clear the latched press.
    void clear() { triggered_ = false; }

    /// Total accepted presses since init (useful for testing the debounce).
    uint32_t press_count() const { return press_count_; }

private:
    static void irq_handler();
    static LimitSwitch *instance_;

    unsigned pin_;
    uint64_t debounce_us_;
    volatile bool     triggered_ = false;
    volatile uint32_t press_count_ = 0;
    volatile uint64_t last_edge_us_ = 0;
    Callback callback_ = nullptr;
    void    *callback_ctx_ = nullptr;
};

#endif // LIMIT_SWITCH_H
