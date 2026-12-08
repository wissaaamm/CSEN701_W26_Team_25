# Car Voice Commands (Team 25, CSEN701)

A 4-motor car controlled by voice, running on a Raspberry Pi Pico W. Press the start button and say **"Go Car"**, then steer through a maze with **Forward / Left / Right / Stop**. When the car hits the limit switch at the end, it stops, the LED turns blue, and a servo releases the reward.

## Build

**VS Code (easiest):** install the **Raspberry Pi Pico** extension, open this folder, and click **Compile**.

**Command line** (needs Pico SDK 2.x, ARM GCC, CMake, Ninja, and `PICO_SDK_PATH` set):

```bash
mkdir build
cd build
cmake -G Ninja ..
ninja
```

This builds two files in `build/`:
- `voice_car.uf2`: the full voice-controlled car
- `MS_03_Team_25_Code.uf2`: driver tests. Pick a test with `cmake -DTEST_MODE=<2-7> ..`, then run `ninja` again (2 button, 3 limit switch, 4 motors, 5 servo, 6 RGB, 7 buzzer)

## Run

1. Flash `voice_car.uf2` (below). The car makes its own WiFi network **`TEAM25-CAR`** (password `voicecar25`).
2. Connect the laptop to that network (Windows may say "No internet"; that's expected).
3. Run the voice recogniser: see `voice_recognition/README.md` (`.venv\Scripts\python voice_bridge.py`).
4. Press the button on the car and say "go car".

Without WiFi you can also type commands (`go_car`, `forward`, `left`, `right`, `stop`) in a USB serial monitor; `STATS` prints the RTOS task table.

## Flash

1. Hold the **BOOTSEL** button on the Pico and plug in USB. A drive called `RPI-RP2` appears.
2. Drag the `.uf2` file onto it. The Pico restarts and runs it.
