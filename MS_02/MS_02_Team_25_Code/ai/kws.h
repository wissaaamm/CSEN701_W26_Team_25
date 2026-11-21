// On-device keyword spotting (the AI twist).
//
// Core 0 owns the mic: kws_poll() moves new mic blocks into a 1 s ring buffer.
// Core 1 runs the Edge Impulse model on the latest 1 s every KWS_STRIDE_MS,
// filters the scores and posts accepted commands to a queue that core 0 reads
// with kws_get(). Inference never blocks the game loop.
#ifndef KWS_H
#define KWS_H

#include <cstdint>

#include "mic_max9814.h"

enum class VoiceCmd : uint8_t { NONE, GO_CAR, FORWARD, LEFT, RIGHT, STOP };

struct KwsEvent {
    VoiceCmd cmd;
    uint8_t  score_pct;
    uint32_t time_ms;
};

const char *voice_cmd_name(VoiceCmd c);

bool kws_init(MicMax9814 &mic);   // starts the mic and launches core 1
void kws_poll();                  // call often (at least every ~20 ms) on core 0
bool kws_get(KwsEvent &out);      // next accepted command, false if none
void kws_flush();                 // drop commands nobody has read yet
void kws_set_moving(bool moving);  // core 0: car is driving -> listen mainly for "stop"

#endif
