#ifndef BUTTON_H
#define BUTTON_H

#include <cstdint>
#include "config.h"
#include "pins.h"

// Polled + debounced button (pull-up, active low).
// Call update() or any of the getters often from the main loop.
class Button {
public:
    explicit Button(unsigned pin = PIN_BUTTON,
                    uint32_t debounce_ms = BUTTON_DEBOUNCE_MS);

    void init();
    void update();

    bool is_pressed();
    bool was_pressed();    // true once per press
    bool was_released();   // true once per release

private:
    bool read_raw() const;

    unsigned pin_;
    uint64_t debounce_us_;
    bool     raw_last_ = false;
    bool     stable_ = false;
    uint64_t last_change_us_ = 0;
    bool     pressed_event_ = false;
    bool     released_event_ = false;
};

#endif
