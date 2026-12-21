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
| `--threshold 0.50` | minimum confidence to send a command (was 0.70 until 2026-12-21) |
| `--forward-threshold 0.50` | minimum confidence for "forward" only (it scores lower than the other words) |
| `--level` | print the mic level every second (to check the mic works) |
| `--wav file.wav` | use a 16-bit mono WAV file instead of the mic (for testing) |
| `--web-port 8765` | local port of the pop-up pages |
| `--no-web` | no pop-up pages |
| `--cam-port 8766` | https port the phone camera connects to |
| `--no-camera` | no camera autopilot |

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

## Camera autopilot ("camera" and "autopilot")

A phone camera watches the board and the laptop drives the car through the maze by itself.

**Once:**
1. `pip install -r requirements.txt` (adds OpenCV, NumPy, segno for the QR code, cryptography for the https certificate).
2. Print `markers.pdf` (or `web/markers.html`) on A4 at **100 % / actual size**. Cut out the 5 squares.
3. Tape them flat, red arrow towards the GAME OVER end (picture: `marker_placement.png`):
   - **1** top-right corner, **2** bottom-right corner, **3** bottom-left corner: two edges flush with the board edges.
   - **0** on the left edge just below the GAME OVER box (it can't go in the corner). Its position is learned the first time all four are in view.
   - **CAR (7)** flat on the car's roof, in the middle, red arrow to the car's **front**.
4. Measure the height of the car's roof above the board and put it in `CAR_MARKER_HEIGHT_CM` at the top of `camera.py` (default 9 cm). The board size is `BOARD_W_CM`/`BOARD_H_CM` (80.5 × 120).

**Each game:** button + "go car" as usual, then say **"camera"**. A page opens with a QR code. Scan it with any phone on the hotspot, accept the "not private" warning (it's this laptop's own certificate; iPhone: *Show Details → visit this website*, Android: *Advanced → Proceed*), allow the camera, and hold the phone over the board (about 1.2–1.5 m up, whole board in view). The laptop page switches to a live bird's-eye view, finds the black tape and traces the route (it needs the car on the tape, facing along it). Say **"autopilot"** (or press the button on the laptop page or the phone). Any voice command, "stop" or the car's button takes over again at once.

Typed in the terminal: `camera` (open the page, print the phone link), `ap` (start), `ap stop`, `ap scan` (trace the tape again), `ap show`, `ap <setting> <value>`:

| Setting | Default | What |
|---|---|---|
| `cruise` / `approach` | 36 / 30 | % speed on a straight / in the last `approach_cm` before a turn |
| `steer_gain` / `steer_max` | 0.8 / 16 | % wheel difference per degree of heading error / its limit |
| `lookahead_cm` | 15 | aims at the tape this far ahead |
| `pivot` / `pivot_fine` | 70 / 60 | % for turning on the spot / for small heading fixes |
| `align_tol_deg` / `corner_tol_cm` | 3.5 / 2.0 | how exact a turn / a stop must be |
| `latency_s` | 0.15 | camera-to-car delay it predicts ahead by |

How it works: `camera.py` finds the ArUco markers in each frame (OpenCV), works out where the phone is (SQPNP), and gets the car's position and heading from its marker, corrected for the marker being on the roof (~1 mm accuracy in tests). It warps the frame into a top-down view of the board and follows the dark tape like a line-follower to get the corners. `autopilot.py` then repeats, per straight: pivot on the spot until the heading is within 3.5° (it learns degrees per ms), drive with steering (pure pursuit, `MOVE` ~12 a second), stop at the corner early by the camera delay (it learns how far the car coasts), check, creep if short. The last straight drives on until the limit switch makes the car report `WON`. Every `MOVE` stops by itself after its time (max 500 ms), so a lost phone, laptop or WiFi stops the car; a car marker out of view for 0.4 s stops it too and the run goes on when it's back. An autopilot win goes on the leaderboard as "Autopilot".

Tested on 2026-12-21 against the board photo with a simulated car and phone (lopsided motors, 3 % lost packets, wrong lens guess, shaky hand-held phone, camera drop-outs): 5 of 5 runs reached the switch in 24–30 s, at most 2.4 cm from the tape's middle. Don't draw on the tape with light pens (white/silver/gold): it can break the trace. Dark pens are fine. **Not yet tried on the real car**: calibrate `pivot`/`cruise` there first.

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
| laptop → car | `MOVE <left%> <right%> <ms>` | camera autopilot, about 12 a second. Speeds -100..100, time 0..500 ms, then the car stops by itself. Only acted on while the car is stopped (IDLE); no ACK (the next one replaces a lost one) |
| car → laptop | `STATE <name>` | on every state change (INERT, LISTEN, IDLE, FORWARD, TURNING, WON) |
| car → laptop | `STATUS state=<s> moving=<0/1> heap=<n>` | every 500 ms |
| car → laptop | `ERR <text>` | malformed message (ignored) |

- **Reliability:** a command is re-sent every 100 ms, up to 5 times, until its `ACK` arrives. The car acts on each `seq` only once, so a retry never repeats a command. If the car hears nothing for 1 s (no pings), it treats the link as lost and stops if it was moving.

Each line on the console shows the time, what Vosk heard, the command sent (`>>> FORWARD`), its ACK time, `LINK UP/DOWN` and the car's `STATE`.
