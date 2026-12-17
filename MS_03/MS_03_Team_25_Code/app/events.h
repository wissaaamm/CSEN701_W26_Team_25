// Messages passed between tasks through queues (copied, never shared).
#ifndef EVENTS_H
#define EVENTS_H

#include <cstdint>

#include "rgb_led.h"
#include "voice_cmd.h"

// anything -> supervisor_task (q_events)
enum class EvType : uint8_t {
    BUTTON,               // input_task: start button pressed (debounced)
    LIMIT,                // limit-switch ISR: win switch hit (motors already cut in the ISR)
    VOICE,                // net_task / console_task: a recognised word (cmd, score)
    TURN_DONE,            // drive_task: 90 deg turn finished (arg = turn id)
    ACTIVATION_TIMEOUT,   // activation timer: no "go car" in time (arg = listen generation)
    LINK_LOST,            // net_task: no packet from the laptop for NET_LINK_TIMEOUT_MS
    LINK_OK,              // net_task: laptop packets again
};

struct SysEvent {
    EvType   type;
    VoiceCmd cmd;     // VOICE only
    uint8_t  score;   // VOICE only, 0..100
    uint32_t arg;     // TURN_DONE / ACTIVATION_TIMEOUT: id to drop stale events
};

// supervisor -> drive_task (q_drive). TUNE_* are calibration, from the USB console or the laptop.
enum class DriveOp : uint8_t {
    STOP, FORWARD, LEFT, RIGHT, RESET,
    TUNE_FORWARD_PCT, TUNE_LEFT_MS, TUNE_RIGHT_MS, TUNE_TURN_MS, TUNE_SHOW
};

struct DriveCmd {
    DriveOp  op;
    uint32_t turn_id;   // LEFT / RIGHT: echoed back in TURN_DONE. TUNE_*: the new value
};

// supervisor -> feedback_task (q_feedback)
enum class FbOp : uint8_t { LED, ERROR_BEEPS, REWARD, ALL_OFF, SERVO_ANGLE };

struct FeedbackCmd {
    FbOp     op;
    RgbColor color;       // LED only
    uint8_t  angle = 0;   // SERVO_ANGLE only (console calibration), 0..180 deg
};

#endif
