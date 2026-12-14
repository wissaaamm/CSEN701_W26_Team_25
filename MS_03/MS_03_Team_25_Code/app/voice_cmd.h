// voice commands, recognised on the laptop (voice_recognition/voice_bridge.py) and sent to the car
#ifndef VOICE_CMD_H
#define VOICE_CMD_H

#include <cstdint>

enum class VoiceCmd : uint8_t { NONE, GO_CAR, FORWARD, LEFT, RIGHT, STOP, UNKNOWN };

const char *voice_cmd_name(VoiceCmd c);

// "go_car", "forward", ... -> command. NONE if the word isn't a command.
VoiceCmd voice_cmd_from_name(const char *name);

// Parses "CMD <word> [score] [seq]" or just "<word>" (changes the buffer).
// score defaults to 100, seq to 0. Safe to call from several tasks at once.
bool voice_cmd_parse(char *line, VoiceCmd &cmd, uint8_t &score, uint32_t *seq = nullptr);

#endif
