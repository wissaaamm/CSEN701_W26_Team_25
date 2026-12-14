// Queues, event group and timer shared between tasks. Created once in main()
// before the scheduler starts. Each queue has exactly one reader.
#ifndef RTOS_OBJECTS_H
#define RTOS_OBJECTS_H

#include "FreeRTOS.h"
#include "event_groups.h"
#include "queue.h"
#include "timers.h"

#include "events.h"

extern QueueHandle_t q_events;     // SysEvent    -> supervisor_task
extern QueueHandle_t q_drive;      // DriveCmd    -> drive_task
extern QueueHandle_t q_feedback;   // FeedbackCmd -> feedback_task
extern QueueHandle_t q_net_tx;     // NetLine     -> net_task (lines for the laptop)

struct NetLine {
    char text[48];
};

// status flags; each bit has exactly one writer, any task may read
extern EventGroupHandle_t eg_sys;
constexpr EventBits_t EVT_WIFI_OK = 1u << 0;   // net_task: joined the hotspot
constexpr EventBits_t EVT_LINK_UP = 1u << 1;   // net_task: laptop is talking to us
constexpr EventBits_t EVT_MOVING  = 1u << 2;   // supervisor: car is driving or turning

// one-shot "say go car within 5 s" timer; its callback posts ACTIVATION_TIMEOUT
extern TimerHandle_t tmr_activation;

bool rtos_objects_init();

// post to the supervisor from a task (never blocks; false if the queue is full)
bool post_event(EvType type, uint32_t arg = 0);
bool post_voice(VoiceCmd cmd, uint8_t score);

#endif
