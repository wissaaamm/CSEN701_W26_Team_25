// Voice commands typed over USB serial, for testing the game without wifi.
// Accepts the same line format the laptop sends over UDP: "CMD forward 95 12",
// or just the word: "forward". Temporary until net_task (wifi) exists.
#ifndef SERIAL_CMD_H
#define SERIAL_CMD_H

#include "voice_cmd.h"

// non-blocking: reads whatever arrived, true when a full valid command line is ready
bool serial_cmd_poll(VoiceEvent &out);

#endif
