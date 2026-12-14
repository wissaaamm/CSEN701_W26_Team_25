// input_task (core 0, priority 3): polls the start button every 10 ms.
// The limit switch is a GPIO interrupt instead: it must stop the motors at once.
#include "FreeRTOS.h"
#include "task.h"

#include "button.h"
#include "config.h"
#include "limit_switch.h"
#include "log.h"
#include "rtos_objects.h"
#include "tasks.h"

namespace {

Button      button;
LimitSwitch limit_switch;

// GPIO interrupt: cut the motors (a few register writes), then hand the
// rest to the supervisor through the queue. No printf, no waiting.
void on_limit_switch() {
    drive_emergency_stop();
    BaseType_t woken = pdFALSE;
    const SysEvent ev{EvType::LIMIT, VoiceCmd::NONE, 0, 0};
    xQueueSendFromISR(q_events, &ev, &woken);
    portYIELD_FROM_ISR(woken);
}

}  // namespace

void input_init() {
    button.init();
    limit_switch.init();
}

void input_task(void *) {
    // enabled here, not in main(), so the interrupt can only fire once the
    // scheduler runs, and it is taken on this task's core (core 0)
    limit_switch.enable_irq(on_limit_switch);

    TickType_t wake = xTaskGetTickCount();
    while (true) {
        if (button.was_pressed() && !post_event(EvType::BUTTON)) {
            log_printf("input: event queue full, button press dropped\n");
        }
        xTaskDelayUntil(&wake, pdMS_TO_TICKS(INPUT_PERIOD_MS));
    }
}
