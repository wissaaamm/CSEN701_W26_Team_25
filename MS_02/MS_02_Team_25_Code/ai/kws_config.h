// Keyword spotting + voice game settings. Tune these on the real car.
#ifndef KWS_CONFIG_H
#define KWS_CONFIG_H

#include <cstdint>

// Inference
constexpr uint32_t KWS_STRIDE_MS     = 250;    // run the model on the last 1 s every 250 ms
constexpr float    KWS_THRESH        = 0.80f;  // score needed to accept a command
constexpr float    KWS_THRESH_STOP   = 0.65f;  // lower: a missed "stop" is worse than a false one
// while the car moves only "stop" matters, and motor noise pushes the "noise"
// score up. so "stop" is accepted at this score even if "noise" is higher.
// calibrate: say "stop" over the motors and read the stop score in the debug log
constexpr float    KWS_THRESH_STOP_MOVING = 0.40f;
// forward/left/right must win this many windows in a row (cuts false triggers
// from normal talking). "stop" and "go car" need only one window.
// 1 = off. model v1 rarely scores >= KWS_THRESH twice in a row, so 2 blocked
// real commands. try 2 again after retraining.
constexpr uint32_t KWS_CONFIRM_WINDOWS = 1;
constexpr uint32_t KWS_REFRACTORY_MS = 1000;   // same word again within this time = same utterance
constexpr bool     KWS_DEBUG         = true;   // print every window's scores over usb serial

// Game
constexpr uint32_t GAME_ACTIVATION_TIMEOUT_MS = 5000;   // time to say "go car" after the button

#endif
