// supervisor_task (core 0, priority 4): the state machine. It sleeps on q_events
// and handles one event at a time, so the game stages run strictly in order
// without any polling loop. Its decisions go out through queues: only drive_task
// touches the motors, only feedback_task the LED/buzzer/servo, only net_task the socket.
#include <cstdint>

#include "FreeRTOS.h"
#include "task.h"

#include "car_state_machine.h"
#include "config.h"
#include "log.h"
#include "rtos_objects.h"
#include "tasks.h"

namespace {

constexpr TickType_t SEND_WAIT = pdMS_TO_TICKS(10);

class RtosOutputs final : public CarOutputs {
public:
    void drive(DriveOp op, uint32_t turn_id) override {
        const DriveCmd cmd{op, turn_id};
        // stop/reset jump the queue so nothing queued before them can move the car
        const bool urgent = op == DriveOp::STOP || op == DriveOp::RESET;
        const BaseType_t ok = urgent ? xQueueSendToFront(q_drive, &cmd, SEND_WAIT)
                                     : xQueueSend(q_drive, &cmd, SEND_WAIT);
        if (ok != pdPASS) log_printf("supervisor: drive queue full\n");
    }
    void led(RgbColor c) override { feedback({FbOp::LED, c}); }
    void error_beeps() override { feedback({FbOp::ERROR_BEEPS, rgb::OFF}); }
    void release_reward() override { feedback({FbOp::REWARD, rgb::OFF}); }
    void all_off() override { feedback({FbOp::ALL_OFF, rgb::OFF}); }

    void start_activation_timer(uint32_t generation) override {
        vTimerSetTimerID(tmr_activation, reinterpret_cast<void *>(static_cast<uintptr_t>(generation)));
        xTimerReset(tmr_activation, SEND_WAIT);   // (re)starts the one-shot timer
    }
    void stop_activation_timer() override {
        xTimerStop(tmr_activation, SEND_WAIT);
    }

    void state_changed(CarState s) override {
        net_post("STATE %s", car_state_name(s));
        if (s == CarState::FORWARD || s == CarState::TURNING) {
            xEventGroupSetBits(eg_sys, EVT_MOVING);
        } else {
            xEventGroupClearBits(eg_sys, EVT_MOVING);
        }
    }

private:
    void feedback(const FeedbackCmd &cmd) {
        if (xQueueSend(q_feedback, &cmd, SEND_WAIT) != pdPASS) log_printf("supervisor: feedback queue full\n");
    }
};

}  // namespace

void supervisor_task(void *) {
    // the timer service task only posts the activation timeout; keep it on the control core
    vTaskCoreAffinitySet(xTimerGetTimerDaemonTaskHandle(), 1u << CORE_CONTROL);

    RtosOutputs     out;
    CarStateMachine sm(out);
    sm.begin();

    while (true) {
        SysEvent ev;
        xQueueReceive(q_events, &ev, portMAX_DELAY);   // sleeps until something happens
        sm.handle(ev);
    }
}
