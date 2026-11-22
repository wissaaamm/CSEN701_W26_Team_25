// core 0 reads the mic into a 1 s ring buffer (kws_poll)
// core 1 runs the edge impulse model on it and puts commands in a queue (kws_get)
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

bool kws_init(MicMax9814 &mic);    // starts mic + core 1
void kws_poll();                   // call every loop on core 0
bool kws_get(KwsEvent &out);       // false if no new command
void kws_flush();                  // clear old commands
void kws_set_moving(bool moving);  // while moving we only listen for stop

#endif
