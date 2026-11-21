# Retraining the voice model (v2): step-by-step

Why: model v1 almost never hears **"stop" while the motors run**, and it **turns normal talking into commands**. The cause is missing training data. v1 never heard a command spoken over the motors, and never heard conversation labelled as "ignore this". This guide adds that data, trains a new model in a **new Edge Impulse project**, and puts it on the car.

**Time needed:** about 1.5–2 hours in total.

| Part | What | Time |
|---|---|---|
| A | Prepare the car and the PC | 10 min |
| B | Record the new data (one speaker) | 35–45 min |
| C | Train in Edge Impulse | 30–40 min (mostly waiting) |
| D | Put the new model in the firmware | 10 min |
| E | Test on the car and tune | 15–30 min |

**You need:** the car with a **fully charged battery**, a USB **data** cable, a quiet room, something to lift the car on (a box or a stack of books), and a phone or laptop that can play a podcast or YouTube video.

---

## Part A: Prepare

### A1. The car
1. **Charge the battery fully.** Motor noise changes with battery voltage, and the recordings should sound like the real game.
2. Put the **mic in its final position** on the car, and fix it so it can't move. If you move the mic after recording, accuracy drops.
3. Don't change `MOTOR_FORWARD_PCT` in `include/config.h` (currently **55**) after recording. The recorder runs the motors at that speed, and the game drives at the same speed. If you want a different driving speed, change it **before** recording and rebuild the recorder.

### A2. Get the latest code
In a terminal (VS Code: **Terminal → New Terminal**) inside `MS_02/MS_02_Team_25_Code`:
```
git pull
```

### A3. Flash the recorder firmware (TEST_MODE 8)
The recorder is already built at `build/MS_02_Team_25_Code.uf2` with `TEST_MODE 8`. If you're not sure, rebuild it: in VS Code, set the CMake cache `TEST_MODE` to 8 and build target `MS_02_Team_25_Code`.

1. Unplug the Pico from USB.
2. **Hold the white BOOTSEL button** on the Pico, plug USB back in, then release the button.
3. A drive called **RPI-RP2** appears in File Explorer.
4. Drag `build/MS_02_Team_25_Code.uf2` onto that drive. The drive disappears and the Pico restarts. That's normal.
5. The RGB LED turns **green** = the recorder is ready.

### A4. Quick mic check (1 minute)
**Close the VS Code Serial Monitor first.** Only one program can use the Pico's port at a time.
```
python tools/listen.py
```
Press Enter, say something, and it plays back on the PC. You should hear your voice clearly, without crackling and without the volume maxed out. Press `q` (or Ctrl+C) to exit.

- `Pico not found` → wrong cable (charge-only), or the recorder isn't flashed. Redo A3.
- `could not open port` → the Serial Monitor (or another script) is still open. Close it.

---

## Part B: Record

### B0. Before you start
- Your **speaker name** = one lowercase word, no dots or dashes (e.g. `sara`). Use it in both commands below. It's written into every file name.
- You'll stand where you'll stand while playing (next to or behind the car). Vary your distance between about **20 cm and 1.5 m** during the session.
- You can **quit at any time with `q`**. Running the **same command** again continues where you stopped. Nothing is lost.

### B1. Run 1: your voice + "stop" over the motors (~25–30 min)
```
python tools/collect.py --speakers <yourname> --motor-words stop --motor-speech 40 --chat-noise 0
```
What happens, screen by screen:

**1. Noise floor:** `Measuring the noise floor (quiet room). Stay quiet for ~5 s...`
Stay silent. This sets how loud a word must be to count as "not too quiet".

**2. Room noise:** skipped automatically (we already have 80 clips).

**3. Speech, quiet room: about 240 takes (~18 min)**
```
=== SPEECH: <yourname> (240 takes, ~18 min) ===
[1/240]  say  >>> FORWARD <<<   (softer)
```
- Press **Enter**. When you see **`SPEAK NOW`**, say the word **straight away**. Each take records only **1.5 s**. The car's LED is **red** while it's recording.
- The text in brackets is a **style hint**: *softer, a bit louder, faster, slower, lean back (~1 m away), closer (~20 cm), casual*. Follow it. Variety is what makes the model reliable.
- **GO CAR:** say it as one phrase at normal speed ("go-car"). Don't pause between the words, or it won't fit in 1 s.
- **`(unknown word)` prompts** (e.g. `LIFT (unknown word)`, `TOP`, `FOUR`, `YALLA`): say **exactly that word**. These teach the model which words to ignore, especially the ones that sound like our commands.
- After each take you see `saved ... (level 12x background)`. If there's a problem you get a warning:

| Warning | Meaning | What to do |
|---|---|---|
| `clipped` | too loud or too close | Enter = retry, a bit softer or further away |
| `too quiet` | barely louder than the room | Enter = retry, louder or closer |
| `cut off` | spoke too early or late, or too slowly | Enter = retry, speak right after SPEAK NOW |

  At a warning you can also press `p` to play the take back, or `k` to keep it anyway (only if it sounds fine).
- Made a mistake (wrong word, cough) on a take that was saved? Type **`d`** at the next prompt to delete it and redo it.
- Take a break whenever you want: `q`, then run the same command later.

**4. Motors: 40 × "STOP" (~5 min)**
```
=== MOTORS ===
LIFT THE CAR so the wheels can't touch anything, and switch the battery ON.
```
1. Put the car on a box so **all four wheels spin freely in the air**.
2. Turn the **battery switch on**. USB stays plugged in; that's safe.
3. Press Enter. The motors start by themselves. Stay quiet for the ~5 s noise-floor measurement.
4. The motor-noise clips are skipped (80 already exist).
5. 40 prompts of `say >>> STOP <<<`. Say it **the way you would in the game**: a normal, firm "stop", a bit louder than in a quiet room. Vary loudness and distance like before.
   - Getting `too quiet` a lot? Speak louder or lean closer. If playback (`p`) shows the word is clearly audible, `k` keeps it.
6. When it finishes, the motors stop by themselves. You can switch the battery off.

At the end it prints how many clips there are per label.

### B2. Run 2: the other commands over the motors + background talk (~10 min)
```
python tools/collect.py --speakers <yourname> --motor-speech 10 --chat-noise 80
```
1. The quiet-room speech is already done, so it's skipped.
2. **Motors:** lift the car, battery on, Enter. 10 takes each of GO CAR / FORWARD / LEFT / RIGHT over the motors. "Stop" is skipped (it already has 40).
3. **Chat (80 clips, ~4 min, automatic):**
   ```
   === NOISE: chat (80 clips, ~3 min) ===
   People talk in the background, 1-2 m from the car ... Do NOT say any of the command words.
   ```
   Press Enter, and it records non-stop. During this time:
   - **Talk continuously** about anything (your day, the course), in **English and Arabic**, at different distances, **and/or**
   - **play a podcast, YouTube video or TV** from a phone or laptop 1–2 m from the car. A mix of both is best.
   - **Never say** *go, car, forward, left, right, stop* (including words like "stopped" or "lefty"). These clips are labelled "ignore this", so a command word here would confuse the model.

### B3. Check what you recorded
You should end up with about these totals (the script prints them at the end):

| Label | Before | After |
|---|---|---|
| go_car / forward / left / right | 120 each | **~170 each** |
| stop | 120 | **~200** |
| unknown | 120 | **~160** |
| noise | 160 | **~240** (80 room, 80 motors, 80 chat) |
| **Total** | 880 | **~1280** |

Spot-check: open a few files in `data/stop/` whose names contain **`<yourname>-motors`**, and some in `data/noise/noise.chat.*`. You should hear "stop" clearly over the motors in the first, and no command words in the second. **Delete bad clips now.** Once they're pushed they stay in git history.

### B4. Commit
```
git add data/
git commit -m "Add v2 KWS data: commands over motors, chat noise, new speaker"
git push
```

---

## Part C: Train in Edge Impulse

> **Compute budget:** the free plan has a limited amount of training compute per month (v1 used about 22 min). That's why we use a **new project on your own account**, and why you should **train once**. Don't run the EON Tuner, don't retrain "just to see", and skip optional jobs. If Edge Impulse says you're out of compute, stop and tell me.

### C1. Account and project
1. Go to **https://studio.edgeimpulse.com** → **Sign up**, a free account with your own email. Confirm the email.
2. Click **+ Create new project**. Name it `voice-car-v2` and keep it **private**. Click **Create**.
3. If it asks what kind of data you're using, choose **Audio**, or close the wizard.

### C2. Set the target device
At the **top right** of the project there's a **Target** setting (often "Cortex-M4F 80MHz" by default). Click it → choose **Raspberry Pi RP2040** → **Save**. This only changes the speed, RAM and flash estimates you'll see. It doesn't use compute.

### C3. Upload the data
1. Left menu → **Data acquisition** → **Upload data** (the upload icon, or the "Add data" button).
2. Settings:
   - **Upload mode:** *Select a folder* → choose `MS_02_Team_25_Code/data` (the whole folder with the 7 subfolders).
   - **Upload into category:** *Automatically split between training and testing*.
   - **Label:** *Infer from filename*.
3. Click **Upload data** and wait. That's about 1280 files (~28 MB), a few minutes. The log on the right shows progress.
   - If the browser stalls on the whole folder, upload **one label folder at a time** with the same settings.
4. Check the **Data acquisition** page:
   - The **train/test split** is about **80% / 20%**.
   - There are **exactly 7 labels**: `forward`, `go_car`, `left`, `noise`, `right`, `stop`, `unknown`. The counts should roughly match the table in B3.
   - If you see a strange label (e.g. `_last_take`), filter on it and delete those samples.
   - Click a few samples to check that they look like 1 s of audio.

### C4. Create the impulse
Left menu → **Impulse design → Create impulse**:
1. **Time series data** block:
   - Window size: **1000 ms**
   - Window increase: leave it (e.g. 500 ms). Our clips are exactly 1 s, so it doesn't matter.
   - Frequency: **16000 Hz** (usually detected automatically)
   - **Zero-pad data: on** ✔
2. **Add a processing block** → **Audio (MFCC)** → Add.
3. **Add a learning block** → **Classification** → Add. The output on the right should list the 7 labels.
4. Click **Save Impulse**.

### C5. MFCC features
Left menu → **MFCC**:
1. **Parameters** tab: keep the defaults. They should be the same as v1: **13 coefficients, frame length 0.02, 32 filters, FFT length 256**. If a value differs, set it to these.
2. Click **Save parameters**. It switches to **Generate features**.
3. Click **Generate features** and wait for "Job completed".
4. The **feature explorer** shows a dot cloud. Classes in separate clusters are good. Some overlap between `stop` over motors and motor `noise` is normal; that's the hard case the model has to learn.

### C6. Train the classifier
Left menu → **Classifier**:
1. **Training settings:**
   - Number of training cycles: **100**
   - Learning rate: **0.005**
   - Training processor: CPU
2. **Advanced training settings** (expand it):
   - Validation set size: **20%**
   - **Data augmentation: on.** Add noise **Low**, mask time bands **Low**, mask frequency bands **Low**, warp time axis **off**.
   - **Profile int8 model: on.** This gives the accuracy of the int8 model we actually run. If your compute is nearly used up, turn it off.
3. **Neural network architecture:** keep the default. Don't change it.
4. Click **Save & train** and wait about 5–10 min. Don't click it again.

### C7. Read the results (write these down for the report)
At the bottom of the page, select **Model: Quantized (int8)**.
- **Accuracy:** v1 had 83% (validation). Aim for **≥ 85%**.
- **Confusion matrix:** rows = true label, columns = predicted label. Check:
  - **Row `stop`, column `noise`**: should be **low**. This is exactly the bug we're fixing.
  - Command ↔ command (e.g. `left` predicted as `right`): close to **0**.
  - Rows `unknown` and `noise`, command columns: **low**. That means talking and noise don't fire commands.
- **On-device performance (RP2040):** inferencing time, peak RAM, flash. RAM must be well under ~150 KB.

Screenshot this page. It's useful for the report and for me.

If the results look bad (e.g. stop over motors mostly predicted as noise), **don't retrain blindly**. Send me the confusion matrix first.

### C8. (Optional) Test set accuracy
Left menu → **Model testing** → **Classify all**. This gives the honest accuracy on clips the model never trained on, which is good for the report. **It uses compute**, so skip it if you're short.

### C9. Export the model
Left menu → **Deployment**:
1. Search for and select **C++ library**.
2. **Model optimizations:** choose **Quantized (int8)**.
3. **Enable EON Compiler: on.**
4. Check that the target is **Raspberry Pi RP2040**.
5. Click **Build**. A zip downloads (something like `voice-car-v2-v1.zip`).

---

## Part D: Put the new model in the firmware

### D1. Replace the export
1. Open `MS_02_Team_25_Code/third_party/edge-impulse/`.
2. **Delete everything inside it** (`CMakeLists.txt`, `README.txt`, `edge-impulse-sdk/`, `model-parameters/`, `tflite-model/`). Never mix old and new files.
3. Unzip the new zip **into that folder**. Afterwards, these must sit **directly** inside `third_party/edge-impulse/`:
   ```
   third_party/edge-impulse/edge-impulse-sdk/
   third_party/edge-impulse/model-parameters/
   third_party/edge-impulse/tflite-model/
   ```
   If the zip created an extra folder level (e.g. `third_party/edge-impulse/voice-car-v2-v1/edge-impulse-sdk`), move the contents up one level.

### D2. Check the labels
Open `third_party/edge-impulse/model-parameters/model_variables.h` and search for `categories`. The line must list exactly:
```
"forward", "go_car", "left", "noise", "right", "stop", "unknown"
```
The order doesn't matter, but the **spelling must be exact**. The firmware maps commands by name.

### D3. Reconfigure and rebuild (important)
CMake builds its list of Edge Impulse source files **only when it configures**, so you **must reconfigure** after swapping the export.
- **VS Code:** Command Palette (Ctrl+Shift+P) → **CMake: Delete Cache and Reconfigure**, then build target **`voice_car`**.
- **Or in PowerShell**, from `MS_02_Team_25_Code`:
  ```
  & "$env:USERPROFILE\.pico-sdk\cmake\v4.3.4\bin\cmake.exe" -S . -B build
  & "$env:USERPROFILE\.pico-sdk\ninja\v1.13.2\ninja.exe" -C build voice_car
  ```
If you get strange compile or link errors, delete the whole `build/` folder and configure + build again.

### D4. Flash
BOOTSEL + plug in → drag **`build/voice_car.uf2`** onto RPI-RP2.

### D5. Commit the new model
```
git add third_party/edge-impulse
git commit -m "KWS model v2 (new Edge Impulse project)"
git push
```

---

## Part E: Test on the car

Open the Serial Monitor. At startup you should see `kws: 7 labels, window 16000 samples, stride 250 ms`. Every 250 ms a line like this appears:
```
kws forward 0.02 go_car 0.01 left 0.00 noise 0.91 right 0.01 stop 0.03 unknown 0.02 | dsp 45 ms, nn 120 ms
```
Accepted commands show as `kws: >>> stop (87%)` and `game: heard stop`.

### E1. Test plan: fill in this table

| Test | How | Result |
|---|---|---|
| Activation | button → "Go Car", 10 times | __ / 10 green |
| Commands, car stopped | "forward", "left", "right", 10 each | __ / 30 |
| **Stop while driving (car lifted)** | "forward" → "stop", 10 times | __ / 10 |
| **Stop while driving (on the floor)** | same, car really driving | __ / 10 |
| False triggers, talking | car stopped, talk normally for 1 min | __ `>>>` lines |
| False stops, motors only | car driving, nobody talks, 30 s | __ stops |

### E2. Tuning (in `ai/kws_config.h`, then rebuild + flash)
| Problem | Change |
|---|---|
| Words show a high score in the log but aren't accepted | lower `KWS_THRESH` (e.g. 0.70) |
| "Stop" while driving: score in the log is lower than the threshold | lower `KWS_THRESH_STOP_MOVING` |
| The car stops by itself while nobody talks | raise `KWS_THRESH_STOP_MOVING` |
| Talking still fires forward/left/right | try `KWS_CONFIRM_WINDOWS = 2` (check that real commands still work!) |
| `dsp + nn` is over ~250 ms | `KWS_STRIDE_MS = 500` |

**Easiest:** paste me ~20 `kws ...` lines for each problem case, and I'll pick the values from the real scores.

---

## Troubleshooting

| Problem | Fix |
|---|---|
| `Pico not found` | Use a data USB cable (not charge-only), check the recorder is flashed (green LED) |
| `Can't open COMx` | Close the Serial Monitor / listen.py / any other script |
| `too quiet` on almost every take | Speak closer or louder. If it happens in the motor phase too, check the mic wiring with `listen.py` |
| Motors don't start in the motor phase | Battery switch off or battery empty. The PC sends `m` to toggle them |
| Motors keep running after quitting | Press Ctrl+C or run the script again and quit. Worst case, switch the battery off |
| Edge Impulse shows the wrong labels | The label must come from the file name: re-upload with **Infer from filename** |
| Edge Impulse: out of compute | Stop, don't start another job. Tell me; we'll decide what to drop |
| CMake says `voice_car skipped: no Edge Impulse export` | `edge-impulse-sdk/` isn't directly inside `third_party/edge-impulse/` (see D1) |
| Link errors from `edge-impulse-sdk` | Wrong export type (must be **C++ library**), or CMake wasn't reconfigured (D3) |
| `static_assert` about 16 kHz | The impulse frequency isn't 16000 Hz: fix it in C4 and re-export |
| The car doesn't react to anything | Check the startup line says **7 labels** and the scores are printing. If they're not, the export or flash failed |
