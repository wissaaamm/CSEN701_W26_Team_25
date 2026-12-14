#ifndef LIMIT_SWITCH_H
#define LIMIT_SWITCH_H

#include <cstdint>
#include "config.h"
#include "pins.h"

// win switch on a GPIO interrupt (falling edge, debounced).
// The callback runs inside the interrupt, so it must be short.
class LimitSwitch {
public:
    using Callback = void (*)();

    explicit LimitSwitch(unsigned pin = PIN_LIMIT_SWITCH,
                         uint32_t debounce_ms = LIMIT_SWITCH_DEBOUNCE_MS);

    void init();                           // pin + pull-up; call before the scheduler
    void enable_irq(Callback on_press);    // interrupt on the calling core

private:
    static void irq_handler();
    static LimitSwitch *instance_;

    unsigned pin_;
    uint64_t debounce_us_;
    volatile uint64_t last_edge_us_ = 0;
    Callback callback_ = nullptr;
};

#endif
