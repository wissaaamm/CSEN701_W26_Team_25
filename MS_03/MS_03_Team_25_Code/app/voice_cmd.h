// voice commands, recognised on the laptop (voice_recognition/voice_bridge.py) and sent to the car
#ifndef VOICE_CMD_H
#define VOICE_CMD_H

#include <cstdint>

enum class VoiceCmd : uint8_t { NONE, GO_CAR, FORWARD, LEFT, RIGHT, STOP, UNKNOWN };

struct VoiceEvent {
    VoiceCmd cmd;
    uint8_t  score_pct;   // confidence from the laptop, 0..100
    uint32_t time_ms;     // when the car received it
};

const char *voice_cmd_name(VoiceCmd c);

// "go_car", "forward", ... -> command. NONE if the word isn't a command.
VoiceCmd voice_cmd_from_name(const char *name);

#endif
