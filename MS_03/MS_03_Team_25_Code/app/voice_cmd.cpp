#include "voice_cmd.h"

#include <cstdlib>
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

constexpr const char *SEP = " \t\r\n";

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

bool voice_cmd_parse(char *line, VoiceCmd &cmd, uint8_t &score, uint32_t *seq) {
    char *save = nullptr;   // strtok_r: console and net tasks parse at the same time
    char *tok = strtok_r(line, SEP, &save);
    if (tok != nullptr && std::strcmp(tok, "CMD") == 0) tok = strtok_r(nullptr, SEP, &save);
    if (tok == nullptr) return false;

    const VoiceCmd c = voice_cmd_from_name(tok);
    if (c == VoiceCmd::NONE) return false;

    int s = 100;
    if (const char *t = strtok_r(nullptr, SEP, &save)) {
        s = std::atoi(t);
        if (s < 0) s = 0;
        if (s > 100) s = 100;
    }
    if (seq != nullptr) {
        const char *t = strtok_r(nullptr, SEP, &save);
        *seq = t ? static_cast<uint32_t>(std::strtoul(t, nullptr, 10)) : 0;
    }
    cmd = c;
    score = static_cast<uint8_t>(s);
    return true;
}
