#include "voice_cmd.h"

#include <cstdlib>
#include <cstring>

#include "pico/time.h"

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

bool voice_event_parse(char *line, VoiceEvent &out, uint32_t *seq) {
    char *save = nullptr;   // strtok_r: console and net tasks parse at the same time
    char *tok = strtok_r(line, SEP, &save);
    if (tok != nullptr && std::strcmp(tok, "CMD") == 0) tok = strtok_r(nullptr, SEP, &save);
    if (tok == nullptr) return false;

    const VoiceCmd cmd = voice_cmd_from_name(tok);
    if (cmd == VoiceCmd::NONE) return false;

    int score = 100;
    if (const char *s = strtok_r(nullptr, SEP, &save)) {
        score = std::atoi(s);
        if (score < 0) score = 0;
        if (score > 100) score = 100;
    }
    if (seq != nullptr) {
        const char *s = strtok_r(nullptr, SEP, &save);
        *seq = s ? static_cast<uint32_t>(std::strtoul(s, nullptr, 10)) : 0;
    }
    out = {cmd, static_cast<uint8_t>(score), to_ms_since_boot(get_absolute_time())};
    return true;
}
