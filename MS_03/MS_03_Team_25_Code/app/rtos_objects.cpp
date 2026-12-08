#include "rtos_objects.h"

#include "hardware/timer.h"

#include "voice_cmd.h"

// clock for FreeRTOS run-time stats (CPU % per task), see FreeRTOSConfig.h
extern "C" uint64_t rtos_runtime_us(void) {
    return time_us_64();
}

QueueHandle_t      q_voice  = nullptr;
QueueHandle_t      q_net_tx = nullptr;
EventGroupHandle_t eg_sys   = nullptr;

bool rtos_objects_init() {
    q_voice  = xQueueCreate(8, sizeof(VoiceEvent));
    q_net_tx = xQueueCreate(8, sizeof(NetLine));
    eg_sys   = xEventGroupCreate();
    return q_voice && q_net_tx && eg_sys;
}
