#include "rtos_objects.h"

#include <cstdint>

#include "hardware/timer.h"

#include "config.h"

// clock for FreeRTOS run-time stats (CPU % per task), see FreeRTOSConfig.h
extern "C" uint64_t rtos_runtime_us(void) {
    return time_us_64();
}

QueueHandle_t      q_events       = nullptr;
QueueHandle_t      q_drive        = nullptr;
QueueHandle_t      q_feedback     = nullptr;
QueueHandle_t      q_net_tx       = nullptr;
EventGroupHandle_t eg_sys         = nullptr;
TimerHandle_t      tmr_activation = nullptr;

// runs in the timer service task: just hand the timeout to the supervisor
static void activation_timeout_cb(TimerHandle_t t) {
    post_event(EvType::ACTIVATION_TIMEOUT, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(pvTimerGetTimerID(t))));
}

bool rtos_objects_init() {
    q_events   = xQueueCreate(16, sizeof(SysEvent));
    q_drive    = xQueueCreate(4, sizeof(DriveCmd));
    q_feedback = xQueueCreate(8, sizeof(FeedbackCmd));
    q_net_tx   = xQueueCreate(8, sizeof(NetLine));
    eg_sys     = xEventGroupCreate();
    tmr_activation = xTimerCreate("activation", pdMS_TO_TICKS(GAME_ACTIVATION_TIMEOUT_MS),
                                  pdFALSE, nullptr, activation_timeout_cb);
    return q_events && q_drive && q_feedback && q_net_tx && eg_sys && tmr_activation;
}

bool post_event(EvType type, uint32_t arg) {
    const SysEvent ev{type, VoiceCmd::NONE, 0, arg};
    return xQueueSend(q_events, &ev, 0) == pdPASS;
}

bool post_voice(VoiceCmd cmd, uint8_t score) {
    const SysEvent ev{EvType::VOICE, cmd, score, 0};
    return xQueueSend(q_events, &ev, 0) == pdPASS;
}
