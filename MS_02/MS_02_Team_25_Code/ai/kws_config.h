// Keyword spotting + voice game settings. Tune these on the real car.
#ifndef KWS_CONFIG_H
#define KWS_CONFIG_H

#include <cstdint>

// Inference
constexpr uint32_t KWS_STRIDE_MS     = 250;    // run the model on the last 1 s every 250 ms
constexpr float    KWS_THRESH        = 0.80f;  // score needed to accept a command
constexpr float    KWS_THRESH_STOP   = 0.65f;  // lower: a missed "stop" is worse than a false one
constexpr uint32_t KWS_REFRACTORY_MS = 1000;   // same word again within this time = same utterance
constexpr bool     KWS_DEBUG         = true;   // print every window's scores over usb serial

// Game
constexpr uint32_t GAME_ACTIVATION_TIMEOUT_MS = 5000;   // time to say "go car" after the button

#endif
