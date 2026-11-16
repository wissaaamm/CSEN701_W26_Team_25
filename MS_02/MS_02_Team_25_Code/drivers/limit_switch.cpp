#include "limit_switch.h"

#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/sync.h"
#include "hardware/timer.h"

LimitSwitch *LimitSwitch::instance_ = nullptr;

static constexpr uint32_t EDGE_MASK = GPIO_IRQ_EDGE_FALL | GPIO_IRQ_EDGE_RISE;

LimitSwitch::LimitSwitch(unsigned pin, uint32_t debounce_ms)
    : pin_(pin), debounce_us_(static_cast<uint64_t>(debounce_ms) * 1000u) {}

void LimitSwitch::init() {
    gpio_init(pin_);
    gpio_set_dir(pin_, GPIO_IN);
    gpio_pull_up(pin_);
    busy_wait_us(50);  // let the pull-up settle before enabling the IRQ

    instance_ = this;
    triggered_ = false;
    press_count_ = 0;
    last_edge_us_ = time_us_64();

    // A raw per-pin handler lets other drivers use GPIO IRQs on other pins
    // without fighting over the SDK's single shared GPIO callback.
    gpio_acknowledge_irq(pin_, EDGE_MASK);
    gpio_add_raw_irq_handler(pin_, &LimitSwitch::irq_handler);
    // Both edges: rising edges are only used to reset the "quiet" timer.
    gpio_set_irq_enabled(pin_, EDGE_MASK, true);
    irq_set_enabled(IO_IRQ_BANK0, true);
}

void LimitSwitch::set_callback(Callback cb, void *ctx) {
    // Update both fields atomically with respect to the ISR.
    const uint32_t saved = save_and_disable_interrupts();
    callback_ = cb;
    callback_ctx_ = ctx;
    restore_interrupts(saved);
}

bool LimitSwitch::is_pressed() const {
    return !gpio_get(pin_);  // active LOW
}

// ISR: keep it short. No printf, no sleeping.
void LimitSwitch::irq_handler() {
    LimitSwitch *self = instance_;
    if (self == nullptr) {
        return;
    }
    const uint32_t events = gpio_get_irq_event_mask(self->pin_) & EDGE_MASK;
    if (events == 0) {
        return;
    }
    gpio_acknowledge_irq(self->pin_, events);

    const uint64_t now = time_us_64();
    const bool line_was_quiet = (now - self->last_edge_us_) >= self->debounce_us_;
    self->last_edge_us_ = now;

    if ((events & GPIO_IRQ_EDGE_FALL) && line_was_quiet) {
        self->triggered_ = true;
        self->press_count_ = self->press_count_ + 1;
        if (self->callback_ != nullptr) {
            self->callback_(self->callback_ctx_);
        }
    }
}
