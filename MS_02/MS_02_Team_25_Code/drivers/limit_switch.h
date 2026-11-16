#ifndef LIMIT_SWITCH_H
#define LIMIT_SWITCH_H

#include <cstdint>
#include "config.h"
#include "pins.h"

// Win switch on a gpio interrupt so it reacts right away.
// The optional callback runs inside the ISR, keep it tiny (e.g. stop motors).
// Only one instance is supported.
class LimitSwitch {
public:
    using Callback = void (*)(void *ctx);

    explicit LimitSwitch(unsigned pin = PIN_LIMIT_SWITCH,
                         uint32_t debounce_ms = LIMIT_SWITCH_DEBOUNCE_MS);

    void init();
    void set_callback(Callback cb, void *ctx = nullptr);

    bool is_pressed() const;
    bool triggered() const { return triggered_; }
    void clear() { triggered_ = false; }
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

#endif
