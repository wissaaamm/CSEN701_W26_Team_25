// Queues and event group shared between tasks. Created once in main()
// before the scheduler starts. See docs/RTOS_DESIGN.md section 4.
#ifndef RTOS_OBJECTS_H
#define RTOS_OBJECTS_H

#include "FreeRTOS.h"
#include "event_groups.h"
#include "queue.h"

// net_task / console_task -> game task: voice commands (VoiceEvent)
extern QueueHandle_t q_voice;

// any task -> net_task: text lines to send to the laptop (NetLine)
extern QueueHandle_t q_net_tx;

struct NetLine {
    char text[48];
};

// system status flags, each bit has one writer
extern EventGroupHandle_t eg_sys;
constexpr EventBits_t EVT_LINK_UP = 1u << 0;   // written by net_task
constexpr EventBits_t EVT_WIFI_OK = 1u << 1;   // written by net_task

bool rtos_objects_init();

#endif
