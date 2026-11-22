// voice settings, tune on the car
#ifndef KWS_CONFIG_H
#define KWS_CONFIG_H

#include <cstdint>

constexpr uint32_t KWS_STRIDE_MS     = 250;           // run model every 250 ms

constexpr float    KWS_THRESH        = 0.80f;         // min score to accept a command
constexpr float    KWS_THRESH_STOP   = 0.65f;         // stop is easier to trigger on purpose
constexpr float    KWS_THRESH_STOP_MOVING = 0.40f;    // stop threshold while driving (motor noise lowers the stop score)

constexpr uint32_t KWS_CONFIRM_WINDOWS = 1;           // windows in a row needed for forward/left/right. 1 = off

constexpr uint32_t KWS_REFRACTORY_MS = 1000;          // ignore the same word again for 1 s

constexpr bool     KWS_DEBUG         = true;          // print scores on serial

constexpr uint32_t GAME_ACTIVATION_TIMEOUT_MS = 5000; // time to say "go car"

#endif
