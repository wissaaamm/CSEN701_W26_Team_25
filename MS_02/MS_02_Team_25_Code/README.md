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
- `MS_02_Team_25_Code.uf2`: driver tests. Pick a test with `cmake -DTEST_MODE=<1-8> ..`, then run `ninja` again (1 mic, 2 button, 3 limit switch, 4 motors, 5 servo, 6 RGB, 7 buzzer, 8 mic recorder)

## Flash

1. Hold the **BOOTSEL** button on the Pico and plug in USB. A drive called `RPI-RP2` appears.
2. Drag the `.uf2` file onto it. The Pico restarts and runs it.
