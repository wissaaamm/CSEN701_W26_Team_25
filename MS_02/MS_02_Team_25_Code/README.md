# Car Voice Commands: Team 25 (CSEN701, MS2)

Firmware for a 4-motor car on a Raspberry Pi **Pico W**. Press the start button
and say **"Go Car"**. Then steer it through a maze with **Forward / Left / Right /
Stop**. When the car hits the limit switch at the end, it stops, the LED turns blue and the servo releases the reward.

This README covers **building and flashing**. Related docs:

| File | What's in it |
|---|---|
| [WIRING.md](WIRING.md) | How every component connects to the Pico W |
| [AI_TWIST.md](AI_TWIST.md) | Keyword spotting (Edge Impulse model) end to end |
| [RETRAIN_GUIDE.md](RETRAIN_GUIDE.md) | Recording data and retraining the voice model |

---

## 1. What gets built

The project builds **two firmwares** from the same drivers:

| Target | Output file | Purpose |
|---|---|---|
| `MS_02_Team_25_Code` | `build/MS_02_Team_25_Code.uf2` | **Driver tests**: one test per sensor/actuator, picked with `TEST_MODE` |
| `voice_car` | `build/voice_car.uf2` | **The full system**: voice control + game. Only built when the Edge Impulse export is in `third_party/edge-impulse/` (it is in the repo) |

---

## 2. One-time setup

### Option A: VS Code (recommended)
1. Install **VS Code** and the **Raspberry Pi Pico** extension.
2. Open this folder (`MS_02_Team_25_Code`). The extension downloads the right
   SDK (2.3.1), ARM toolchain, Ninja, CMake and picotool by itself
   (into `~/.pico-sdk`).

### Option B: Command line
You need the **Pico SDK 2.x**, the **ARM GCC toolchain** (`arm-none-eabi-gcc`),
**CMake ≥ 3.13**, and **Ninja** or **Make**. Set `PICO_SDK_PATH` to your SDK folder.

The board is already set to `pico_w` in `CMakeLists.txt`.

---

## 3. Build

### VS Code
Click **Compile** in the status bar, or run the **Compile Project** task.

### Command line
From this folder:

```bash
mkdir build
cd build
cmake -G Ninja ..        # or plain "cmake .." and use make
ninja                    # builds both targets
```

Build just one target:

```bash
ninja voice_car              # full system
ninja MS_02_Team_25_Code     # driver tests
```

The first build takes a few minutes (the Edge Impulse SDK is large). Later builds
are fast.

### Build options

Set an option with `cmake -D<OPTION>=<value> ..` from inside `build/`, then rebuild.
CMake remembers the value, so it stays until you change it again.

**`TEST_MODE`** (driver test firmware, default `6`):

| Value | Test | What you should see |
|---|---|---|
| 1 | Mic → LED | Louder sound = brighter LED, level printed on serial |
| 2 | Button → LED | Pressed = green, released = off |
| 3 | Limit switch → LED + buzzer | Pressed = blue + beep |
| 4 | Motors | Speed ramps, forward/reverse, turn split. **Lift the car first!** |
| 5 | Servo | Steps 0/90/180°, smooth sweep, then the reward move (90° for 2 s and back) |
| 6 | RGB LED | Colour cycle + brightness fade |
| 7 | Buzzer | One beep, then the 3-beep error pattern |
| 8 | KWS recorder | Streams mic audio over USB for `tools/record.py` (data collection) |

Example: build the servo test:

```bash
cmake -DTEST_MODE=5 ..
ninja MS_02_Team_25_Code
```

**`KWS_DEMO`** (voice_car firmware, default `OFF`):

| Value | Behaviour |
|---|---|
| `OFF` | Full game (normal use) |
| `ON` | Model test only: no motors, no game. Each recognised word flashes a colour on the LED (go car = green, forward = white, left = yellow, right = cyan, stop = red) |

```bash
cmake -DKWS_DEMO=OFF ..
ninja voice_car
```

---

## 4. Flash

1. **Unplug** the Pico's USB cable.
2. **Hold the BOOTSEL button** on the Pico and plug the USB back in. Then let go.
3. A drive called **`RPI-RP2`** appears on the computer.
4. **Drag the `.uf2` file** onto that drive (for example `build/voice_car.uf2`).
5. The Pico reboots by itself and runs the new firmware. The drive disappears. That's normal.

**VS Code:** click **Run** in the status bar (or run the **Run Project** task). It
loads the firmware with `picotool load -fx`. While our firmware is running, the
`-f` flag reboots the Pico into BOOTSEL by itself, so you usually don't need to press the button.
If it can't find the Pico, do steps 1–2 above and run it again.

**Command line with picotool** (Pico in BOOTSEL mode):

```bash
picotool load -x build/voice_car.uf2
```

---

## 5. Watch the serial output

Both firmwares print debug messages over **USB serial** (115200 baud, but the baud
rate doesn't matter for USB). The firmware waits about 2 s at startup so you have time to open a monitor.

- **VS Code:** the *Serial Monitor* extension, then pick the Pico's COM port.
- **Windows:** check *Device Manager → Ports* for the COM number.
- Any terminal works too (PuTTY, `screen`, Arduino serial monitor, …).

In the full game, every recognised word is printed with its score, e.g.
`game: heard forward (92%)`. State changes are printed too, e.g. `game: LISTEN -> IDLE`.

---

## 6. Using the full system (`voice_car.uf2`)

Before you start: battery pack **on** (motors + 5 V rail), all grounds shared (see
[WIRING.md](WIRING.md)).

| Step | Do | Result |
|---|---|---|
| 1 | Power on | Nothing happens. The car waits |
| 2 | Press the **start button** | LED **yellow**: listening for "Go Car" for **5 s** |
| 3 | Say **"Go Car"** | LED **green**. Voice commands are now active |
| 3b | No "Go Car" within 5 s | **3 beeps**, LED off, back to step 2 |
| 4 | **"Forward"** | Drives forward until "Stop" |
| 5 | **"Stop"** | All motors stop |
| 6 | **"Left"** / **"Right"** (only while stopped) | Turns ~90°, then stops by itself |
| 7 | Car hits the **limit switch** | Motors stop, LED **blue**, servo turns to **90° and stays there** |
| - | Press the **button** at any time | Resets to step 1 (servo goes back to 0°) |

Notes:
- While the car is moving, **only "Stop" works**. Say "Stop" before turning.
- Turn angle is time-based (`T_TURN_MS` in `include/config.h`). Re-tune it if the
  turns are short or long, especially as the battery drains.

---

## 7. Where to change things

| What | File |
|---|---|
| Pin numbers | `include/pins.h` (the only place pins are defined) |
| Speeds, turn time, servo pulses, buzzer type/beep length | `include/config.h` |
| Voice thresholds, "go car" timeout | `ai/kws_config.h` |
| Game logic (states, what each command does) | `app/game.cpp` |
| Drivers | `drivers/*.h` / `drivers/*.cpp` |
| Driver tests | `tests/main_test.cpp` |

---

## 8. Troubleshooting

| Problem | Fix |
|---|---|
| `RPI-RP2` drive doesn't appear | Hold BOOTSEL **before** plugging in. Try another cable (some are charge-only) |
| `voice_car` isn't built | `third_party/edge-impulse/edge-impulse-sdk` is missing. Re-export from Edge Impulse (see AI_TWIST.md) |
| CMake can't find the SDK | Set `PICO_SDK_PATH`, or build through the VS Code extension |
| Changed a `-D` option but nothing changed | Run `cmake -D... ..` **inside `build/`**, then build again |
| Pico resets when motors/servo start | Servo/motors are powered from the Pico. Move them to the 5 V rail / battery |
| Servo jitters | Missing common ground |
| Buzzer silent or only clicks | Check `BUZZER_IS_ACTIVE` in `config.h` (ours is **active** → `true`) |
| LED colours wrong | Check `RGB_LED_COMMON_ANODE` in `config.h` |
| Wrong words detected | Read the `game: heard ...` lines on serial and tune `ai/kws_config.h` |
