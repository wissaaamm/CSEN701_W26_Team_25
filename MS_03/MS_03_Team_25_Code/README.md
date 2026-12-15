# Car Voice Commands (Team 25, CSEN701 MS3)

A 4-motor car controlled by voice. Press the start button and say **"Go Car"** (the LED turns green), then steer through the maze with **Forward / Left / Right / Stop**. When the car hits the limit switch at the end, it stops, the LED turns blue, and the servo releases the reward.

- **AI (laptop):** `voice_recognition/voice_bridge.py` recognises the words offline with Vosk and sends them to the car over WiFi (UDP).
- **Car (Pico W):** FreeRTOS on both cores. Core 1 handles WiFi and the laptop link. Core 0 runs the game: the supervisor (state machine), drive, feedback (LED/buzzer/servo), input (button), console tasks, plus the limit-switch interrupt. See the table at the top of `app/main.cpp`.
- **Network:** the car and the laptop both join a **phone hotspot** (2.4 GHz, WPA2). The laptop finds the car by itself.

## Folder layout

```
app/        game logic (car_state_machine), one file per RTOS task, events + queues, log
drivers/    one class per part: motors (L298N), RGB LED, buzzer, servo, button, limit switch
include/    pins.h, config.h (all tunables), FreeRTOSConfig.h, lwipopts.h
tests/      PC unit test of the game logic (not part of the Pico build)
third_party/FreeRTOS-Kernel
voice_recognition/   laptop program (see its README)
```

## Build

You don't need to be on the hotspot to build.

**1. WiFi credentials (once).** Copy `include/wifi_credentials.example.h` to `include/wifi_credentials.h` and put in the hotspot name and password. That file is not in git. The name and password are built into the firmware, so rebuild and reflash after you change them. Without the file the firmware still builds, but it uses a placeholder network name and the car never joins.

**2a. Build in VS Code (easiest).**
1. Install the **Raspberry Pi Pico** extension.
2. Open the `MS_03_Team_25_Code` folder (this folder, not `MS_03`).
3. If the extension asks, import it as a Pico project with SDK **2.3.1** and board **pico_w**.
4. Click **Compile** in the bottom status bar.

**2b. Build from a terminal.** Run every command from **inside `MS_03_Team_25_Code`**. `cmake ..` means "the CMakeLists.txt is one folder up", so it only works from inside `build/`.

PowerShell:
```powershell
cd MS_03_Team_25_Code
# only if cmake/ninja are "not recognized": use the copies installed by the VS Code extension
$env:Path = "$env:USERPROFILE\.pico-sdk\cmake\v4.3.4\bin;$env:USERPROFILE\.pico-sdk\ninja\v1.13.2;$env:Path"
mkdir build
cd build
cmake -G Ninja ..
ninja
```
Git Bash / Linux / macOS:
```bash
cd MS_03_Team_25_Code
mkdir build && cd build
cmake -G Ninja ..
ninja
```
After the first time, just run `ninja` inside `build/` to rebuild. If CMake complains about a different generator or a moved folder, delete `build/` and start again.

Without the VS Code extension, set `PICO_SDK_PATH` to a Pico SDK 2.x and have the ARM GCC toolchain on the PATH.

**Output:** `build/voice_car.uf2`.

## Flash

Hold **BOOTSEL** on the Pico, plug in USB, and drag `voice_car.uf2` onto the `RPI-RP2` drive.

## Run

1. Turn on the phone hotspot, then power the car. The Pico W's own green LED turns on once it has joined the hotspot.
2. Connect the laptop to the same hotspot and start the recogniser: `voice_recognition\.venv\Scripts\python voice_recognition\voice_bridge.py`. It prints `found the car at ...` and then `LINK UP`.
3. Press the button on the car (LED yellow) and say "go car" (LED green). A wrong phrase, or no "go car" within 5 s, gives 3 beeps. (Secret words: "tutorial", "dashboard", "Domain Expansion")
4. Drive: "forward" runs until "stop". "left"/"right" turn 90° and stop by themselves. Only "stop" is accepted while the car is moving.
5. If the laptop link is lost for 1 s while the car is moving, the car stops by itself.
6. Press the button again at any time to reset.

**USB serial console** (115200, any serial monitor): `stats` prints the RTOS tasks (core, priority, free stack, CPU %), the heap and the WiFi state. `button`, `limit`, `go_car`, `forward`, `left`, `right` and `stop` act as if the button, the limit switch or the voice was used, so you can test without the laptop.

## Test the game logic on a PC

```bash
g++ -std=c++17 -Iapp -Iinclude -Idrivers tests/test_state_machine.cpp app/car_state_machine.cpp app/voice_cmd.cpp -o sm_test
./sm_test
```
