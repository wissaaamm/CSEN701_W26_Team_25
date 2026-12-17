# Laptop voice bridge (AI twist)

Listens to the laptop microphone, recognises **go car / forward / left / right / stop** with [Vosk](https://alphacephei.com/vosk/) (offline speech recognition, limited to these phrases), and sends each command to the car's Pico W over WiFi (UDP).

## Setup (once)

Needs Python 3.10 or newer. From this `voice_recognition/` folder:

```
python -m venv .venv
.venv\Scripts\python -m pip install -r requirements.txt
```

Download the model `vosk-model-small-en-us-0.15.zip` from https://alphacephei.com/vosk/models and unzip it into `models/`, so that `models/vosk-model-small-en-us-0.15/am` exists. The model is not in git.

## Run

Connect the laptop to the **same phone hotspot** as the car, then:

```
.venv\Scripts\python voice_bridge.py --list-mics            # find your mic number
.venv\Scripts\python voice_bridge.py --offline              # test recognition only, no car
.venv\Scripts\python voice_bridge.py                        # real use: finds the car on the hotspot
```

| Option | Meaning |
|---|---|
| `--mic N` | input device (default: the system default mic) |
| `--offline` | don't send anything, just print what was recognised |
| `--host IP` | the car's address, if the automatic search fails (the car prints it on USB serial) |
| `--port 4210` | the car's UDP port |
| `--threshold 0.70` | minimum confidence to send a command |
| `--forward-threshold 0.50` | minimum confidence for "forward" only (it scores lower than the other words) |
| `--level` | print the mic level every second (to check the mic works) |
| `--wav file.wav` | use a 16-bit mono WAV file instead of the mic (for testing) |
| `--web-port 8765` | local port of the pop-up pages |
| `--no-web` | no pop-up pages |

## Pop-up pages ("tutorial" and "dashboard")

Two extra words are handled on the laptop and never sent to the car. Each one opens its page as a separate window (Edge or Chrome app window; any other browser gets a new tab). Saying the word again replaces the window instead of opening another one.

| Say | Page | Shows |
|---|---|---|
| **"tutorial"** | `http://127.0.0.1:8765/help` | How to play. The step the player is on lights up from the car's live state, and so does the command card while the car drives or turns. Also the run clock (from "go car" to the limit switch) and the **leaderboard** of the fastest runs |
| **"dashboard"** | `http://127.0.0.1:8765/dashboard` | Live stats: car state, WiFi round trip + lost pings (the MS3 "stable WiFi" check), commands sent/ACKed/resent, mic level, last thing heard, a confidence chart with the thresholds, and a log of every word and what happened to it |

- When a run ends on the limit switch, the tutorial page pops up by itself with the time and its place on the board. The player can type a name there.
- The leaderboard is saved in `leaderboard.json` next to the script (git-ignored). Delete the file to clear it.
- Why these words: "help" sounds like "left" (a mix-up would turn the car), and "stats" starts like "stop" (it could set off the fast stop). Both words are confirmed by the second recognizer, like the driving words.
- The pages only use Python's standard library (`http.server`) and the files in `web/`. They need no internet and no extra packages.

## Calibration (typed in the same terminal)

While `voice_bridge.py` runs, type one of these and press Enter. It goes to the car over WiFi:

| Type | Changes |
|---|---|
| `speed 56` | forward speed, 1..100 % PWM duty |
| `left 650` / `right 700` | 90° turn time in ms (100..3000), left and right separately |
| `turn 700` | both turn times |
| `tune` | just show the current values |

The car answers with all its values (`CAR TUNE speed=56 left=650 right=700`). They last until
the car reboots; put the final ones in `include/config.h` (`MOTOR_FORWARD_PCT`,
`T_TURN_LEFT_MS`, `T_TURN_RIGHT_MS`). The USB serial console takes the same words.

## How a command is accepted

Two Vosk recognizers listen to the same audio. One only knows our phrases (it ignores chatter well, but turns "light" into "right"). The other knows the whole English vocabulary (it tells sound-alikes apart). A command is sent only if **both agree**. Forward/left/right/go car must also be said **on their own**, not inside a sentence. "Stop" is the exception: it is never held back (a missed stop is dangerous, a false one just halts the car), and it is sent early, before the end of the phrase.

While the car waits for "go car" (state `LISTEN`), any other real speech, such as "hello" or the sound-alike "go far", is sent as `unknown`, and the car answers with 3 error beeps. Noise with no words in it is ignored.

## Link to the car

- **Finding the car:** the phone gives the car its address. The bridge broadcasts `PING` on every local network, and every 3 s it also asks each address of the network (some hotspots don't pass broadcasts). The car answers `PONG`, and the bridge prints `found the car at <ip>`. If the car goes silent for 3 s, the bridge searches again.
- **Messages (UDP port 4210, one text line per packet):**

| Direction | Message | Meaning |
|---|---|---|
| laptop → car | `CMD <go_car\|forward\|left\|right\|stop\|unknown> <score> <seq>` | voice command; the car answers `ACK <seq>` |
| laptop → car | `TUNE <speed\|left\|right\|turn\|show> <value> <seq>` | calibration; the car answers `ACK <seq>` and `TUNE speed=.. left=.. right=..` |
| laptop → car | `PING <seq>` | heartbeat every 200 ms; the car answers `PONG <seq> team25-car` |
| car → laptop | `STATE <name>` | on every state change (INERT, LISTEN, IDLE, FORWARD, TURNING, WON) |
| car → laptop | `STATUS state=<s> moving=<0/1> heap=<n>` | every 500 ms |
| car → laptop | `ERR <text>` | malformed message (ignored) |

- **Reliability:** a command is re-sent every 100 ms, up to 5 times, until its `ACK` arrives. The car acts on each `seq` only once, so a retry never repeats a command. If the car hears nothing for 1 s (no pings), it treats the link as lost and stops if it was moving.

Each line on the console shows the time, what Vosk heard, the command sent (`>>> FORWARD`), its ACK time, `LINK UP/DOWN` and the car's `STATE`.
