#include "voice_cmd.h"

#include <cstring>

namespace {

struct Entry {
    VoiceCmd    cmd;
    const char *name;
};

constexpr Entry NAMES[] = {
    {VoiceCmd::GO_CAR, "go_car"},   {VoiceCmd::FORWARD, "forward"}, {VoiceCmd::LEFT, "left"},
    {VoiceCmd::RIGHT, "right"},     {VoiceCmd::STOP, "stop"},       {VoiceCmd::UNKNOWN, "unknown"},
};

}  // namespace

const char *voice_cmd_name(VoiceCmd c) {
    for (const Entry &e : NAMES) {
        if (e.cmd == c) return e.name;
    }
    return "none";
}

VoiceCmd voice_cmd_from_name(const char *name) {
    for (const Entry &e : NAMES) {
        if (std::strcmp(e.name, name) == 0) return e.cmd;
    }
    return VoiceCmd::NONE;
}
