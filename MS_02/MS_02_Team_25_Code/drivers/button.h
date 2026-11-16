/**
 * @file button.h
 * @brief Debounced push button (internal pull-up, active LOW).
 *
 * Polled and non-blocking: every public query calls update(), which samples
 * the pin and accepts a new state only after it has been stable for
 * BUTTON_DEBOUNCE_MS. Call update() (or any query) regularly from the main
 * loop, at least every few milliseconds, so short presses are not missed.
 */
#ifndef BUTTON_H
#define BUTTON_H

#include <cstdint>
#include "config.h"
#include "pins.h"

class Button {
public:
    explicit Button(unsigned pin = PIN_BUTTON,
                    uint32_t debounce_ms = BUTTON_DEBOUNCE_MS);

    /// Configure the pin as input with pull-up and read the initial state.
    void init();

    /// Sample the pin and run the debounce logic. Cheap; call often.
    void update();

    /// Debounced level: true while the button is held down.
    bool is_pressed();

    /// true exactly once per press (released -> pressed edge). Clears the event.
    bool was_pressed();

    /// true exactly once per release (pressed -> released edge). Clears the event.
    bool was_released();

private:
    bool read_raw() const;  // true = physically pressed (pin LOW)

    unsigned pin_;
    uint64_t debounce_us_;
    bool     raw_last_ = false;
    bool     stable_ = false;
    uint64_t last_change_us_ = 0;
    bool     pressed_event_ = false;
    bool     released_event_ = false;
};

#endif // BUTTON_H
