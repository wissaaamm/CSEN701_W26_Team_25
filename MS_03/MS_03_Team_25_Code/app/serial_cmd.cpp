#include "serial_cmd.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "pico/stdlib.h"

namespace {

constexpr size_t LINE_MAX = 48;
char   line[LINE_MAX];
size_t len = 0;
bool   overflow = false;

// "CMD <word> [score] [seq]" or "<word>"
bool parse(char *text, VoiceEvent &out) {
    char *tok = std::strtok(text, " \t");
    if (tok == nullptr) return false;
    if (std::strcmp(tok, "CMD") == 0) tok = std::strtok(nullptr, " \t");
    if (tok == nullptr) return false;

    const VoiceCmd cmd = voice_cmd_from_name(tok);
    if (cmd == VoiceCmd::NONE) {
        printf("serial: unknown command '%s'\n", tok);
        return false;
    }
    int score = 100;
    if (const char *s = std::strtok(nullptr, " \t")) {
        score = std::atoi(s);
        if (score < 0) score = 0;
        if (score > 100) score = 100;
    }
    out = {cmd, static_cast<uint8_t>(score), to_ms_since_boot(get_absolute_time())};
    return true;
}

}  // namespace

bool serial_cmd_poll(VoiceEvent &out) {
    int ch;
    while ((ch = getchar_timeout_us(0)) != PICO_ERROR_TIMEOUT) {
        if (ch == '\r' || ch == '\n') {
            const bool ok = !overflow && len > 0;
            line[len] = '\0';
            len = 0;
            if (overflow) printf("serial: line too long, ignored\n");
            overflow = false;
            if (ok && parse(line, out)) return true;
        } else if (len < LINE_MAX - 1) {
            line[len++] = static_cast<char>(ch);
        } else {
            overflow = true;
        }
    }
    return false;
}
