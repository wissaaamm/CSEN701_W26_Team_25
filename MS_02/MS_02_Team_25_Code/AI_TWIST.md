# AI Twist: On-Device Voice Command Recognition

Team 25, CSEN701 Embedded Systems Architecture (GUC), **Project 1: Car Voice Commands**.

This document explains the AI twist end to end: what it does, how it's built, how to record data, train the model, run it on the car, and tune it. It is written for the team and for any AI assistant helping us later. **Read it fully before changing the AI code.**

---

## 1. Quick summary

- The car is controlled by spoken words: **"Go Car"** (activation), **"Forward"**, **"Left"**, **"Right"** and **"Stop"**.
- A small neural network (built with **Edge Impulse**) runs **on the Raspberry Pi Pico W itself**. No PC, phone or Wi-Fi is involved in recognising words. This is the "AI twist" required by the project description: *On-device Voice Command Classification (Keyword Spotting)*.
- The project description makes the AI twist a required feature, and the course said by email that the code is due in **MS2** (deadline **Mon 23 Nov 2026, 23:59**).
- Pipeline: **MAX9814 mic → ADC + DMA at 16 kHz → 1 s rolling buffer → MFCC features → int8 neural network → filter → game state machine → motors / LED / buzzer / servo**.

### Status

| Part | Status |
|---|---|
| Drivers (motors, LED, buzzer, servo, button, limit switch, mic) | Done, tested with `tests/main_test.cpp` |
| Recorder firmware (`TEST_MODE 8`) + `tools/record.py` | Done, compiled, script logic tested |
| Dataset in `data/` | Done: 880 clips, 3 speakers (alaa, wissam, yahia). Words over running motors **not recorded yet** (planned for MS3) |
| Model training (Edge Impulse) | Done: model v1, 19 Nov 2026 (see 7.1). Test set 78%; no command ever confused with another command |
| Model export in `third_party/edge-impulse/` | Done (int8, EON compiler) |
| Inference module `ai/` + game `app/` + `voice_car` target | Done. **Builds against the real export** (LED demo and full game). **Not yet run on the car** |
| Tuning thresholds and `T_TURN_MS` on the real car | **To do** |

---

## 2. Game behaviour (from the project spec)

1. The car is inert. The agent presses the **push button** and says **"Go Car"**.
2. Correct phrase → **RGB LED green**, the car accepts commands. Wrong phrase (or nothing within 5 s) → **three short error beeps**, back to inert.
3. Commands:
   - **Forward**: all motors forward PWM, keeps driving until "Stop".
   - **Left / Right**: inside wheels slow, outside wheels fast, for a timed **90° turn**, then stop.
   - **Stop**: all motors 0 PWM. Works at any time, including mid-turn.
4. The car hits the **limit (winning) switch** at the end of the maze → motors stop, **LED blue**, **servo turns 90° for 2 s** to release the reward.

Additions of ours (not in the spec):
- LED **yellow** while waiting for "Go Car".
- While the car is moving (forward or turning), **only "Stop" is accepted**. Motor noise makes the other words unreliable, so the player says "Stop" and then the next command (20 Nov 2026).
- Pressing the button while playing, or after winning, **resets** to inert.

---

## 3. Hardware

| Item | Detail |
|---|---|
| Board | **Raspberry Pi Pico W** (RP2040: 2× Cortex-M0+ @ 125 MHz, **no FPU**, 264 KB SRAM, 2 MB flash). CMake uses `PICO_BOARD pico_w`. GP23/24/25/29 belong to the Wi-Fi chip, so don't use them. |
| Microphone | **MAX9814** (analog, auto gain, DC bias ≈ 1.25 V) on **GP26 / ADC0** |
| Motors | 4 TT motors on an **L298N**: ENA GP2, ENB GP3, IN1–IN4 GP4–GP7. Left side and right side are paired. |
| RGB LED | R GP10, G GP11, B GP12 (PWM) |
| Button | GP14 (pull-up, active low) |
| Limit switch | GP15 (GPIO interrupt) |
| Servo | SG90 on GP16 |
| Buzzer | GP22 (active buzzer, `BUZZER_IS_ACTIVE = true`) |

All pins are in `include/pins.h` and all tunable values in `include/config.h`. Wiring details are in `WIRING.md`.

---

## 4. The technology, explained

### 4.1 Keyword spotting (KWS)

Keyword spotting means recognising a small, fixed set of words, not full speech-to-text. The model looks at **1 second of audio** and outputs a probability for each of these **7 classes**:

| Label (exact string) | Meaning |
|---|---|
| `go_car` | Activation phrase |
| `forward` | Drive forward |
| `left` | 90° left turn |
| `right` | 90° right turn |
| `stop` | Stop |
| `unknown` | Any other speech (so random talking doesn't trigger commands) |
| `noise` | Silence, room noise, motors, buzzer, servo, background chatter |

`unknown` and `noise` matter as much as the commands. Without them the model has to pick one of the five commands for every sound, so motor noise would be read as "forward". **The label strings must be exactly these.** The firmware maps labels by name (`cmd_from_label` in `ai/kws.cpp`), and any other label is treated as "no command".

### 4.2 Audio capture

- The RP2040 ADC free-runs at **16 kHz** (48 MHz ADC clock / 3000). Two DMA channels fill two 512-sample buffers in turn (**ping-pong**), so the CPU does no work per sample.
- When a block is full (every **32 ms**), the DMA interrupt removes the DC bias with a slow running average (`MIC_DC_SHIFT = 10`, about 1024 samples). It then scales the 12-bit value up to 16-bit (`<< MIC_GAIN_SHIFT`, which is 4).
- `MicMax9814::read_block()` returns **only the newest block**. If nobody reads it within 32 ms, the next one replaces it and `blocks_dropped()` increases. **Whatever reads the mic must poll at least every ~20–30 ms.**
- The recorder firmware and the runtime both use this same driver, so training audio and live audio go through **identical processing**. This is required for good accuracy. Never change the DC removal or the scaling in one place and not the other; if you change them, re-record the dataset.

### 4.3 MFCC features

The raw waveform isn't fed to the network. Edge Impulse's **MFCC** (Mel-Frequency Cepstral Coefficients) block turns 1 s of audio into a small 2-D "picture" of how the sound's frequency content changes over time. Mel frequencies roughly follow human hearing. That makes the model small and robust. The MFCC code is part of the exported Edge Impulse library, so we don't write it ourselves.

### 4.4 The neural network

- A small **1-D convolutional network** (Edge Impulse's default audio classifier) trained on our recordings.
- Exported as **int8 quantized**. The RP2040 has no floating-point unit, and int8 is roughly 4× smaller and much faster than float32.
- Runs with **TensorFlow Lite Micro** inside the Edge Impulse SDK. Expected time per run is on the order of 100–300 ms (Edge Impulse shows an estimate for the RP2040 at deployment). The firmware prints the real timing.

### 4.5 Why Edge Impulse

It's the simplest path to a real on-device model: one tool handles data upload, MFCC, training, int8 conversion and a C++ library that builds with the Pico SDK. Edge Impulse publishes an official Pico example (`edgeimpulse/example-standalone-inferencing-pico`), and our CMake follows it. Alternatives we rejected:
- **Raw TFLite Micro + our own MFCC**: much more code, for no benefit here.
- **Template matching (DTW)**: depends on the speaker and breaks with motor noise.
- **Sending audio to a PC over Wi-Fi**: not on-device, so it doesn't meet the spec.

### 4.6 Sliding window + filter

- The model runs every **250 ms** on the **latest 1 s** of audio. Consecutive windows overlap by 75%, so a word is never cut in half for every window.
- Because of the overlap, one spoken word is seen in several windows. The **filter** turns raw scores into clean commands:
  1. Take the class with the highest score (argmax).
  2. `unknown` and `noise` → no command.
  3. The score must be ≥ `KWS_THRESH` (0.80), or ≥ `KWS_THRESH_STOP` (0.65) for `stop`. Stop has a lower bar because a missed "stop" (crash) is worse than an extra one.
  4. **Consecutive windows**: `forward`, `left` and `right` must pass steps 1–3 in `KWS_CONFIRM_WINDOWS` windows in a row (currently **1 = off**: model v1 rarely passes twice in a row, so 2 blocked real commands; retry 2 after retraining). A real word stays in several overlapping windows, while a random syllable in normal talking usually wins only one. `stop` and `go_car` need one window (go_car is only listened for in the 5 s after the button press).
  5. **While the car moves** (`FORWARD`/`TURNING`, set by the game through `kws_set_moving()`), only `stop` is checked: it's accepted when its score is ≥ `KWS_THRESH_STOP_MOVING` (0.40, calibrate), **even if `noise` scores higher**, because motor noise pushes the `noise` score up.
  6. **Refractory time**: the same command seen again within `KWS_REFRACTORY_MS` (1000 ms) of the last sighting is ignored. Each repeat sighting restarts that 1 s, so one long utterance counts once.

### 4.7 Dual-core design

```
Core 0 (main loop, never blocks > 1 ms)          Core 1 (inference only)
┌─────────────────────────────────────┐         ┌──────────────────────────────────┐
│ kws_poll(): mic block → ring buffer  │ ring    │ every 250 ms of new audio:        │
│   (16000 int16, critical section)    │ ──────► │   copy latest 1 s (under lock)    │
│ game.tick():                         │         │   run_classifier()  (MFCC + NN)   │
│   button, limit switch, timers       │ queue_t │   filter → KwsEvent               │
│   reads accepted commands            │ ◄────── │   queue_try_add()                 │
│   drives motors/LED/buzzer/servo     │         │   (debug: print all scores)       │
└─────────────────────────────────────┘         └──────────────────────────────────┘
Limit switch ISR → motors.emergency_stop() immediately (doesn't wait for the loop)
```

Why two cores: one inference takes about 100–300 ms. On one core, the mic would drop about 6 blocks during each run (the driver only keeps 2), which leaves holes in the audio. "Stop" would also wait for inference to finish. Splitting the work keeps the audio continuous and the controls instant.

- Core 0 owns the mic (its DMA interrupt is registered on core 0 by `mic.init()`).
- The ring buffer is shared through a `critical_section_t`. The copy takes well under 1 ms.
- Results travel in a `queue_t` (`pico/util/queue.h`, safe between cores), 8 entries deep.
- **Core 1 gets its own 16 KB stack** (`multicore_launch_core1_with_stack`). The default 2 KB stack is too small for inference.

This also prepares for **MS3 (FreeRTOS)**: core 0's loop becomes a control task, core 1's loop becomes an inference task, and the `queue_t` becomes a FreeRTOS queue.

### 4.8 Memory

Our code uses about **90 KB of RAM**: ring buffer 32 KB, inference copy 32 KB, core 1 stack 16 KB, recorder/mic buffers and the SDK. That leaves about 170 KB for the Edge Impulse model's working memory, which is plenty for a small KWS model. Check the RAM estimate on Edge Impulse's deployment page.

---

## 5. Code map

```
MS_02_Team_25_Code/
├── CMakeLists.txt            two targets: MS_02_Team_25_Code (driver tests) and voice_car (AI)
├── include/pins.h, config.h  pins and tunable values (motors, T_TURN_MS, mic, servo...)
├── drivers/                  one .h/.cpp per sensor/actuator. Don't rewrite; call their APIs
├── tests/main_test.cpp       driver tests, chosen by TEST_MODE 1–8 (8 = recorder)
├── tools/record.py           PC script for recording the dataset
├── data/<label>/*.wav        the dataset (committed to git)
├── ai/
│   ├── kws.h / kws.cpp       ring buffer, core 1 inference, filter, command queue
│   └── kws_config.h          thresholds, stride, refractory, debug, "go car" timeout
├── app/
│   ├── car_state_machine.h / .cpp   game state machine
│   └── main.cpp              voice_car firmware (game, or LED demo with KWS_DEMO)
└── third_party/edge-impulse/ Edge Impulse C++ export (added after training, committed)
```

### 5.1 `ai/kws.h` API

```cpp
enum class VoiceCmd : uint8_t { NONE, GO_CAR, FORWARD, LEFT, RIGHT, STOP };
struct KwsEvent { VoiceCmd cmd; uint8_t score_pct; uint32_t time_ms; };

bool kws_init(MicMax9814 &mic);   // starts mic, launches core 1. Call on core 0
void kws_poll();                  // call at least every ~20 ms on core 0
bool kws_get(KwsEvent &out);      // next accepted command (non-blocking)
void kws_flush();                 // drop unread commands
const char *voice_cmd_name(VoiceCmd c);
```

### 5.2 Game state machine (`app/car_state_machine.cpp`)

| State | LED | Event → action |
|---|---|---|
| `INERT` | off | button → `LISTEN` (clear old commands, start 5 s timer) |
| `LISTEN` | yellow | `go_car` → green, `IDLE` · any other command or 5 s timeout → 3 error beeps, `INERT` |
| `IDLE` | green | `forward` → motors forward, `FORWARD` · `left`/`right` → `TURNING` · `stop` → stays |
| `FORWARD` | green | `stop` → motors 0, `IDLE` · `left`/`right` → `TURNING` · `forward` → keeps going |
| `TURNING` | green | after `T_TURN_MS` → motors 0, `IDLE` · `stop` → motors 0 now, `IDLE` · other commands ignored |
| `WON` | blue | voice ignored. The servo releases the reward and returns by itself (timer) |
| any but `INERT` | | button → reset (motors off, LED off, release the emergency stop, `INERT`) |

- Limit switch: the ISR callback calls `motors.emergency_stop()` (stops the motors and locks them). In the main loop, if the car was driving (`IDLE`/`FORWARD`/`TURNING`) → `WON`. If not, the press is ignored and the lock released.
- Turns use `MOTOR_TURN_FAST_PCT` (100) on the outside and `MOTOR_TURN_SLOW_PCT` (30) on the inside for `T_TURN_MS` (600 ms, **calibrate**). Forward uses `MOTOR_FORWARD_PCT` (70).
- Nothing blocks: timers use `absolute_time_t` / `time_reached()`, while the buzzer and servo run on hardware alarms.

### 5.3 Recorder protocol (`TEST_MODE 8` ↔ `tools/record.py`)

- PC sends `c` (or someone presses the button) → Pico records **1.5 s** (24 000 samples) into RAM. The LED is red while recording, yellow while sending, green when ready.
- Pico replies over USB serial:
  ```
  REC <n_samples> <dropped_blocks>
  <64 samples per line, each 4 hex digits = int16 two's complement>
  ...
  END
  ```
- PC sends `m` → toggles the motors forward at `MOTOR_FORWARD_PCT`, so their noise can be recorded.
- `record.py` keeps the **1 s centred on the sound**: it finds the 10 ms frames louder than 10% of the loudest and centres on their span. It then warns if:
  - the clip is **clipped** (peak ≥ 32000),
  - it's **too quiet** (peak < `QUIET_PEAK` = 2000, a guess to calibrate),
  - the word **touches an edge** of the 1 s window (spoken too early or late, or too long).
- It saves `data/<label>/<label>.<speaker>.<NNNN>.wav` (16 kHz, mono, 16-bit). Edge Impulse takes the **label from the text before the first dot**. Numbering continues from the highest existing number.

---

## 6. Step 1: Record the dataset

### 6.1 Connecting the Pico to the computer

The Pico talks to `record.py` over its **USB cable** as a virtual serial port (USB CDC; `pico_enable_stdio_usb` is on in CMake). No extra adapter or wiring is needed.

**Cable and power**
- Use a **data** micro-USB cable. Many cheap cables only charge: if no drive or port appears, try another cable.
- USB alone powers the Pico, mic, LED and buzzer, which is enough to record words.
- For `--motors` noise, the **battery switch must also be on**, because USB can't power the motors. Having USB and the battery on together is safe: the Schottky diode on VSYS (see `WIRING.md`) stops the battery's 5 V rail from back-feeding the PC.

**Flash the recorder firmware**
1. In VS Code, set `TEST_MODE` to **8**: in `CMakeLists.txt` (`set(TEST_MODE 8 ...)`), or in the CMake cache / `-DTEST_MODE=8`. Build target `MS_02_Team_25_Code`.
2. Hold the **BOOTSEL** button on the Pico while plugging in USB, then release. A drive called **RPI-RP2** appears.
3. Copy `build/MS_02_Team_25_Code.uf2` onto that drive (or use the Pico extension's **Run** button). The Pico reboots by itself, and the drive disappears; that's normal.
4. The RGB LED turns **green**, meaning the recorder is ready.

**Find the serial port**
| OS | How | Typical name |
|---|---|---|
| Linux | `ls /dev/ttyACM*` (unplug/replug to see which one appears) | `/dev/ttyACM0` |
| Windows | Device Manager → Ports (COM & LPT) → "USB Serial Device" | `COM3`, `COM4`... |
| macOS | `ls /dev/tty.usbmodem*` | `/dev/tty.usbmodem1101` |

**Linux only, once per computer:** give your user access to serial ports, then **log out and back in** (or reboot):
```
sudo usermod -aG dialout $USER
```
Without this you get `Permission denied: '/dev/ttyACM0'`.

**Check the connection before recording**
1. Open the VS Code **Serial Monitor** on that port (baud rate doesn't matter for USB CDC). Unplug and replug the Pico, and within 2 s you should see `test 8: kws recorder`.
2. Press the car's push button: the LED goes red → yellow → green, and lines of hex digits scroll past ending with `END`. Capture works.
3. **Close the Serial Monitor**: only one program can use the port, and `record.py` will fail if it's open.
4. Install the Python dependency once: `pip install pyserial`. Use `pip3`, or `python -m pip` on Windows, if `pip` isn't found.

### 6.2 Setup (once)
1. Fit the mic in its **final position on the car**. If the mic is moved later, accuracy will drop.
2. Connect and flash the Pico as in **6.1**. The LED is green and the Serial Monitor is closed.
3. Open a terminal in `MS_02/MS_02_Team_25_Code/` and **`git pull`** first, so your clip numbers continue from everyone else's.
4. Replace `/dev/ttyACM0` in the commands below with your port from 6.1.

### Commands (each teammate, with their own `--speaker` name)
```
python3 tools/record.py --port /dev/ttyACM0 --label go_car  --speaker <name> --count 30
python3 tools/record.py --port /dev/ttyACM0 --label forward --speaker <name> --count 30
python3 tools/record.py --port /dev/ttyACM0 --label left    --speaker <name> --count 30
python3 tools/record.py --port /dev/ttyACM0 --label right   --speaker <name> --count 30
python3 tools/record.py --port /dev/ttyACM0 --label stop    --speaker <name> --count 30
```
(On Windows the port is `COM3` or similar; on macOS it's `/dev/tty.usbmodem...`.)

- Press Enter, then say the word right after **SPEAK NOW**. Type `q` to quit. Re-running the command continues the numbering.
- **Vary** distance, loudness, speed and tone. Variety is what makes the model reliable.
- On a warning, answer `n` and say it again.

### Shared classes
```
# unknown: other words, ~100 in total. Include sound-alikes: go, car, four, light, write, top, names, numbers
python3 tools/record.py --port /dev/ttyACM0 --label unknown --speaker <name> --count 25

# noise: ~150 in total
python3 tools/record.py --port /dev/ttyACM0 --label noise --speaker room   --count 50 --auto
python3 tools/record.py --port /dev/ttyACM0 --label noise --speaker motors --count 50 --auto --motors   # wheels off the ground!
python3 tools/record.py --port /dev/ttyACM0 --label noise --speaker chat   --count 50 --auto            # people talking nearby
```

### Targets
About **25–40 clips per command per person**, ~100 `unknown`, ~150 `noise`. A 1 s clip is 32 KB, so the whole set is about 30 MB.

### Commit
- `data/` **is committed to git**: `git pull` before recording, then `git add data/` and push afterwards.
- Delete bad clips **before** committing. Once pushed, they stay in the history.

---

## 7. Step 2: Train the model (Edge Impulse, in the browser)

1. Create a free project on **studio.edgeimpulse.com**.
2. **Data acquisition → Upload data**: select all `.wav` files under `data/`. Choose **"Automatically split between training and testing"** (≈80/20) and **"Infer from filename"** for the label. Check that 7 labels appear with sensible counts.
3. **Create impulse**:
   - Time series data: **window size 1000 ms**, **frequency 16000 Hz**, zero-pad data **on**.
   - Processing block: **Audio (MFCC)**.
   - Learning block: **Classification**.
   - Save the impulse.
4. **MFCC**: keep the defaults → **Save parameters** → **Generate features**. In the feature explorer, the classes should form separate clusters.
5. **Classifier**: keep the default network and settings, turn **data augmentation on** (add noise, mask time/frequency bands) → **Start training**.
   - Target: **≥ 90% accuracy**, with very few `stop` clips misclassified.
   - Look at the **confusion matrix**, especially `left`↔`right` and `stop`↔`unknown`. If a word is weak, record more of it (step 1), upload the new clips and retrain.
6. **Model testing → Classify all**: accuracy on the 20% of clips the model never trained on. This is the honest number for the report.
7. **Deployment**:
   - Choose **C++ library**.
   - Select **Raspberry Pi RP2040** as the target to see RAM, flash and latency estimates.
   - Choose **Quantized (int8)** and turn on the **EON Compiler**.
   - **Build**, then download the zip.
8. Unzip into `MS_02_Team_25_Code/third_party/edge-impulse/`, so that it contains `edge-impulse-sdk/`, `model-parameters/` and `tflite-model/` directly. **Commit it** (everyone needs it to build `voice_car`).
9. Retraining later: re-export and **replace the whole folder**; don't mix files from two exports.

### 7.1 Model v1 (19 Nov 2026), what we actually trained

The model was trained through the Edge Impulse **REST API** (same steps as above, scripted), not by clicking in the browser.

- **Project:** "Embedded-keyword-recognition", ID **1169060** (owner Kerdany7). The latency device is set to Raspberry Pi RP2040.
- **Split:** every 5th clip of each label+speaker → test set (deterministic, not random): **704 training / 176 test**. Edge Impulse then holds out 20% of the training set for validation.
- **Impulse:** time series 1000 ms @ 16 kHz, zero-pad on → **MFCC v4 with defaults** (13 coefficients, 20 ms frames, 32 filters, FFT 256) = 650 features → **Classification (Keras)** with the default audio network.
- **Training:** 100 epochs, learning rate 0.005, spectrogram augmentation on (gaussian noise, time masking and frequency masking all "low", warping off), int8 profiling on.
- **Export:** C++ library (`zip`), **int8**, engine **tflite-eon** (EON compiler).

**Results**

| | |
|---|---|
| Validation accuracy (float32 and int8) | 83% |
| Test set accuracy (int8, 176 held-out clips) | 78% (137/176; Edge Impulse counts a top score below 0.6 as "uncertain" = wrong) |
| RP2040 network time (Edge Impulse estimate) | ~8 ms per window (int8), plus MFCC time |
| Flash / RAM of `voice_car` | 166 KB / 94 KB static |

With the **firmware's own filter** (accept ≥ 0.80, `stop` ≥ 0.65), simulated on the test set:

| Class | Result per single 1 s clip |
|---|---|
| go_car / forward / left / right / stop | accepted correctly 19, 20, 17, 20, 17 of 24 (the rest were ignored, never turned into another command) |
| noise (room + motors) | 32/32 correctly ignored |
| unknown | 18/24 ignored; 6 fired a command (sound-alike words such as "for", "top", "lift") |

What this means:
- **No command was ever mistaken for a different command.** That's the most important property.
- A missed word only means saying it again. On the car each word is seen in about 3 overlapping windows, so the live hit rate should be higher than the single-clip numbers.
- The weak spot is other words triggering commands. The fix is **more `unknown` data**, plus **words recorded over the motors** (MS3).

**Compute budget (free plan):** 25 min per month. This model used about 22 min: features 1.3 min, training ~7 min, test + build + background profiling ~13 min. **The allowance resets on 19 Dec 2026.** Plan any retraining for after that, and do it in one go (upload → features → train → export). Skip optional jobs (feature explorer, extra test runs, EON Tuner).

---

## 8. Step 3: Test the model on the car (LED demo)

1. Configure CMake with **`KWS_DEMO=ON`** (`-DKWS_DEMO=ON`, or the CMake cache) and build target **`voice_car`**. If CMake prints `voice_car skipped: no Edge Impulse export`, step 2.8 isn't done.
2. Flash `voice_car.uf2` and open the serial monitor. Every 250 ms there's a line like:
   ```
   kws forward 0.02 go_car 0.01 left 0.00 noise 0.91 right 0.01 stop 0.03 unknown 0.02 | dsp 45 ms, nn 120 ms
   kws: >>> stop (87%)
   ```
3. Say words. The LED flashes for 1 s: **go_car green, forward white, left yellow, right cyan, stop red**.
4. Check `dsp + nn`. If it's over about **250 ms**, set `KWS_STRIDE_MS` to 500.

---

## 9. Step 4: Run the game

1. Build `voice_car` with **`KWS_DEMO=OFF`** and flash it.
2. Button → LED yellow → say "Go Car" within 5 s → green (wrong word or timeout → 3 beeps).
3. Drive with forward / left / right / stop. **Calibrate `T_TURN_MS`** in `include/config.h` until a turn is 90° on the maze floor. Also adjust `MOTOR_TURN_SLOW_PCT` and `MOTOR_FORWARD_PCT` if needed.
4. Hit the limit switch → motors off, LED blue, servo releases the reward. Press the button to reset.
5. For the video, set `KWS_DEBUG = false` if the score lines are too noisy (the game still prints state changes).

---

## 10. Tuning and troubleshooting

All in `ai/kws_config.h` unless noted.

| Symptom | What to do |
|---|---|
| Word recognised (high score in the log) but not accepted | Lower `KWS_THRESH` (e.g. 0.70) |
| Commands triggered by motors or talking | Raise `KWS_THRESH`, and record more `noise` (with motors) and `unknown`, then retrain |
| One word accepted twice | Raise `KWS_REFRACTORY_MS` |
| Saying the same command twice quickly only counts once | Lower `KWS_REFRACTORY_MS` (e.g. 700) |
| `left`/`right` confused | More varied recordings of both, retrain. Check the confusion matrix |
| Inference too slow (dsp+nn > stride) | `KWS_STRIDE_MS = 500`, or a smaller MFCC/network in Edge Impulse |
| "Go Car" often times out | Raise `GAME_ACTIVATION_TIMEOUT_MS`. Check that `go_car` fits in 1 s (say it at normal speed) |
| `record.py`: "too quiet" on every clip | Lower `QUIET_PEAK` in `tools/record.py`, or speak closer |
| `record.py`: "clipped" | Speak further away or more softly |
| `record.py`: "no answer from the pico" | Wrong port, the serial monitor is still open, or `TEST_MODE` isn't 8 |
| `Permission denied: '/dev/ttyACM0'` (Linux) | `sudo usermod -aG dialout $USER`, then log out and back in |
| No RPI-RP2 drive / no serial port appears | Charge-only USB cable, so try another. For the drive, BOOTSEL must be held while plugging in |
| `could not open port` / port busy | Close the VS Code Serial Monitor (or any other program using the port) |
| `blocks dropped` warning while recording | USB or host too slow, so the clip has gaps. Re-record it |
| Build fails with `internal compiler error: Segmentation fault` on random files | See "Compiler / PC" below. Retry the build, since it keeps the files that already compiled. Use Arm's official toolchain, not Ubuntu's `gcc-arm-none-eabi` package |
| `voice_car` link errors from the Edge Impulse SDK | Make sure the export is the **C++ library** (not Arduino), unzipped with `edge-impulse-sdk/` directly inside `third_party/edge-impulse/` |
| Car turns too much or too little | `T_TURN_MS` in `include/config.h` |

---

## 11. Course rules that affect this work

- **Prompts:** every LLM prompt used goes into `MS_02/MS_02_Prompts.txt`, the prompts only, not whole chats.
- **Plagiarism:** the course flags more than 50% similarity with online code, so write original code. Using libraries (Pico SDK, Edge Impulse SDK) is allowed.
- **MS2 submission (in `MS_02/`):** `MS_02_Team_25_Code/` (code + `CMakeLists.txt`), `MS_02_Team_25_Diagram.slx` (Stateflow with concurrency, orthogonality, broadcasting, hierarchy), `MS_02_Team_25_Video.mp4` (2 min, narrated), `MS_02_Prompts.txt`.
- **No Arduino IDE / Arduino core.** Only the Pico SDK + CMake.
- **MS3** will use an RTOS (likely FreeRTOS). Keep modules non-blocking with short ISRs, and communicate through queues, so the two loops can become tasks.

---

## 12. Notes for AI assistants

- Don't rewrite the drivers. Extend them only if really needed, and keep their APIs.
- Keep it **simple**: the team explicitly doesn't want an over-engineered solution. Prefer small, direct changes.
- Mic preprocessing must stay identical between recording (`TEST_MODE 8`) and runtime (`voice_car`), because both use `MicMax9814`.
- `kws_poll()` must keep being called at least every ~20 ms on core 0. Never add long `sleep_ms` or blocking calls to the main loop or `CarStateMachine::tick()`.
- The class label strings in Edge Impulse must match `cmd_from_label()` in `ai/kws.cpp`.
- The `voice_car` CMake follows Edge Impulse's official Pico example: it globs all `.c/.cc/.cpp` in `edge-impulse-sdk/` and `tflite-model/`, with the defines `EIDSP_QUANTIZE_FILTERBANK=0`, `EI_CLASSIFIER_TFLITE_ENABLE_CMSIS_NN=0` and `ARM_MATH_LOOPUNROLL`. It builds cleanly with the real export (0 warnings in our code).
- The Edge Impulse SDK (v1.97.x) **no longer defines a plain `ei_classifier_inferencing_categories[]`**. `kws.cpp` reads label names from `result.classification[i].label` instead; keep it that way.
- Edge Impulse API access: the user keeps an **Admin** API key in `~/.ei_api_key` (never commit it). An "ingestion/deployment" key can only upload data and download builds; impulse setup and training need Admin. The `edgeimpulse-api` Python package documents every endpoint. Watch the 25 min/month compute budget (7.1).

### Compiler / PC (found 19 Nov 2026)
- On the PC used for training (i5-13400F), builds crash at random with `internal compiler error` with **both** Ubuntu's `gcc-arm-none-eabi` 13.2.1 and Arm GNU Toolchain 14.3. The same file crashes 5 times in 10 with an identical command, and the kernel log shows other programs (dpkg, VS Code) segfaulting too. So it's **hardware instability** (likely an unstable memory XMP profile, or BIOS/microcode), not our code.
- Workarounds: re-run `make`, which keeps finished files; build with fewer jobs; or build on a teammate's PC.
- Recommended toolchain for everyone: let the VS Code Raspberry Pi Pico extension install **SDK 2.3.1 + toolchain 15_2_Rel1**, which is what `CMakeLists.txt` names. Avoid Ubuntu's `gcc-arm-none-eabi` package.
- picotool can fail to build with parallel `make -j` (a race in its `enc_bootloader` sub-build). Building it once with `make -j1 picotoolBuild` fixes that.
- Don't run git commands without the user's permission.
