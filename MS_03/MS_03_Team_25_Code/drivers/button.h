#ifndef BUTTON_H
#define BUTTON_H

#include <cstdint>
#include "config.h"
#include "pins.h"

// debounced push button, pull-up, active low. Polled by input_task every 10 ms.
class Button {
public:
    explicit Button(unsigned pin = PIN_BUTTON,
                    uint32_t debounce_ms = BUTTON_DEBOUNCE_MS);

    void init();
    bool was_pressed();   // true once per press

private:
    bool read_raw() const;

    unsigned pin_;
    uint64_t debounce_us_;
    bool     raw_last_ = false;
    bool     stable_ = false;
    uint64_t last_change_us_ = 0;
};

#endif
