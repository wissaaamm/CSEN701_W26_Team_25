<p align="center">
  <img src="assets/hero.svg" alt="Voice Controlled Car: a small car drives through a taped maze as commands are spoken" width="100%">
</p>

<p align="center">
  <img src="https://img.shields.io/badge/C%2B%2B17-firmware-00599C?logo=cplusplus&logoColor=white" alt="C++17 firmware">
  <img src="https://img.shields.io/badge/FreeRTOS-dual--core-2E7D32" alt="FreeRTOS on both cores">
  <img src="https://img.shields.io/badge/Raspberry%20Pi-Pico%20W-C51A4A?logo=raspberrypi&logoColor=white" alt="Raspberry Pi Pico W">
  <img src="https://img.shields.io/badge/Python-speech%20%2B%20vision-3776AB?logo=python&logoColor=white" alt="Python speech and vision">
</p>

<p align="center">
  <a href="https://drive.google.com/file/d/1VJDe3DR6SN0L03UVa55Hw_7IckWGcLkf/view?usp=sharing"><b>Watch the demo (5 min)</b></a> ·
  <a href="#how-it-works">How it works</a> ·
  <a href="#engineering-highlights">Engineering highlights</a> ·
  <a href="#run-it-yourself">Run it yourself</a> ·
  <a href="MS_03/Final_Project_Poster.png">Poster</a>
</p>

A four-wheel robot car that you steer through a maze by talking to it. A laptop recognises the words offline and sends them over WiFi to a Raspberry Pi Pico W, where FreeRTOS firmware runs the game: motors, lights, buzzer, and a servo that drops a reward when you reach the end.

<table>
<tr>
<td width="300">
  <img src="assets/maze-run.gif" alt="The car driving the maze on spoken commands, then hitting the end switch and turning its LED blue" width="300">
</td>
<td valign="top">

### How to play

1. **Press the button.** The LED turns yellow and the car listens for 5 seconds.
2. **Say "Go car".** The LED turns green and you're in control. Anything else gets three beeps.
3. **Steer.** "Forward" drives until you say "Stop". "Left" and "Right" turn 90° and stop by themselves.
4. **Hit the switch at the end.** The motors cut out, the LED turns blue and the reward drops.

The laptop times every run and keeps a leaderboard. The fastest run on ours is **33.1 seconds with 8 commands**.

<sub>Real footage at 1.5× speed, with cuts. The captions were added afterwards.</sub>

</td>
</tr>
</table>

## By the numbers

| Result | What it is |
|---|---|
| **20 ms** | average WiFi round trip in the recorded demo, with no lost pings in the 20 seconds shown |
| **18 of 18** | commands acknowledged by the car in that session, with no resends |
| **about 2 %** | CPU used by the firmware's tasks, measured on the car |
| **228** | checks in the game-logic test, which runs on a PC in 19 scenarios without any hardware |

## How it works

```mermaid
flowchart TB
    MIC(["Your voice"])

    subgraph LAPTOP["Laptop · Python"]
        direction LR
        A["Recogniser 1<br/>only our phrases"] --> C{"Both<br/>agree?"}
        B["Recogniser 2<br/>all of English"] --> C
    end

    subgraph CORE1["Pico W core 1 · network"]
        NET["net task"]
    end

    subgraph CORE0["Pico W core 0 · control"]
        SUP["supervisor task<br/>(the game's state machine)"]
        IN["input task<br/>(button)"]
        ISR["limit switch<br/>interrupt"]
        DRV["drive task"]
        FB["feedback task"]
    end

    MIC --> LAPTOP
    LAPTOP -->|"UDP over WiFi"| NET
    NET --> SUP
    IN --> SUP
    ISR --> SUP
    SUP --> DRV
    SUP --> FB
    DRV --> M(["4 motors"])
    ISR -->|"stops at once"| M
    FB --> L(["LED, buzzer, servo"])
```

Each task has one job and owns its hardware. Tasks talk through queues, so nothing but the drive task (and the emergency stop) ever touches the motors. The task table, with the reason for every priority and stack size, is at the top of [`main.cpp`](MS_03/MS_03_Team_25_Code/app/main.cpp).

<details>
<summary><b>The game as a state machine</b></summary>

```mermaid
stateDiagram-v2
    [*] --> INERT
    INERT --> LISTEN: button
    LISTEN --> LISTEN: wrong phrase (3 beeps)
    LISTEN --> INERT: 5 s of silence (3 beeps)
    LISTEN --> DRIVING: "go car"
    state DRIVING {
        [*] --> IDLE
        IDLE --> FORWARD: forward
        FORWARD --> IDLE: stop
        IDLE --> TURNING: left / right
        TURNING --> IDLE: 90° done
    }
    DRIVING --> WON: limit switch
    WON --> INERT: button
```

"Stop" also ends a turn early, losing the WiFi link stops a moving car, and the button resets the game from any state.

</details>

## Engineering highlights

### Two recognisers, because one is too eager

A recogniser that only knows five commands will turn almost anything into one of them. So a second one, with a full English vocabulary, listens to the same audio and has to agree before the car moves. This is real output from the program, fed with test audio:

```text
heard "go car" -> go_car 1.00
  rejected go_car: full transcript heard "go far"
heard "right" -> right 1.00
  rejected right: full transcript heard "light"
```

The first recogniser was 100 % confident both times, so a confidence threshold alone would have let both through.

"Stop" is the exception. It skips the second check and is sent before the phrase has even finished, because a false stop is harmless and a missed one is a crash.

### "Stop" can interrupt anything

A turn takes about 0.4 seconds, and the obvious way to time it is to sleep. A sleeping task can't hear "stop", though. Here the drive task waits on its command queue instead, and uses the remaining turn time as the timeout:

```cpp
// condensed from app/drive_task.cpp
if (xQueueReceive(q_drive, &cmd, time_left_in_turn) != pdPASS) {
    motors.stop();                             // time is up: the turn is complete
    post_event(EvType::TURN_DONE, turn_id);
    continue;
}
// otherwise a command arrived mid-turn, and it is handled right now
```

Three more layers back this up. Stop commands jump to the front of the queue. The limit switch cuts the motors inside its interrupt. And if the car hears nothing from the laptop for a second while it's moving, it stops itself.

### Reliable commands over an unreliable protocol

UDP is quick but drops packets, so the link adds only what the car needs. Each command has a sequence number and is resent every 100 ms, up to five times, until the car acknowledges it. The car acts on each number once, so a retry never turns it twice. The laptop also finds the car on the network by itself, with no IP address to configure.

Saying **"dashboard"** opens this page, which shows the link, the car's state and why each word was accepted or refused:

<p align="center">
  <img src="assets/dashboard.png" alt="Live dashboard: 20 ms round trip, 18 commands sent and acknowledged, a confidence chart and a log of accepted and refused words" width="850">
  <br><sub>Captured from the demo video, with the real car. The 12 words "inside a sentence" were heard in normal talk, so they were ignored.</sub>
</p>

### We built the AI twice

The first version ran entirely on the Pico: a small neural network for spotting keywords, trained on 880 clips we recorded ourselves, running every 250 ms on its own core. The first model reached 78 % on held-out clips, and the microphone on the car struggled over the noise of its own motors.

For the final version we moved recognition to the laptop with [Vosk](https://alphacephei.com/vosk/), which needed no training data and still works offline. The price is that the car now depends on a WiFi link, which is why the link gets so much attention above. The on-device version is still in [`MS_02`](MS_02/MS_02_Team_25_Code).

### Experimental: the car drives itself

Say **"camera"**, scan a QR code with any phone, and hold it over the board. OpenCV finds the printed markers, corrects for the angle, and traces the black tape into a route. Say **"autopilot"** and the laptop steers along it, correcting about 12 times a second.

<p align="center">
  <img src="assets/autopilot-vision.png" alt="Left: a tilted view of the maze with the route overlaid. Right: the flattened top-down view with four numbered corners" width="720">
  <br><sub>Output of the vision code on a photo of our board, tilted in software to mimic a hand-held phone. The markers and car are drawn in.</sub>
</p>

It finished 5 out of 5 simulated runs in 24 to 30 seconds. It has not yet been proven on the real car.

## The hardware

<img align="right" src="assets/components.png" alt="Labelled photo of the car: battery, Pico W, buzzer, RGB LED, start button, servo, limit switch, motors and chassis" width="430">

| Part | Pico W pins |
|---|---|
| L298N driver, left motors | GP3, GP6, GP7 |
| L298N driver, right motors | GP2, GP4, GP5 |
| RGB LED | GP11, GP12, GP13 |
| Start button | GP14 |
| Buzzer | GP15 |
| Servo (reward) | GP21 |
| Limit switch | GP28 |

The full wiring diagram is on the [poster](MS_03/Final_Project_Poster.png), and every pin is set in [`pins.h`](MS_03/MS_03_Team_25_Code/include/pins.h).

<br clear="right">

## Run it yourself

**No car?** You can still try the speech recognition with just a laptop and a microphone (step 2, with `--offline`).

**1. Flash the car.** Install the *Raspberry Pi Pico* extension for VS Code, then open `MS_03/MS_03_Team_25_Code`. Copy `include/wifi_credentials.example.h` to `include/wifi_credentials.h` and fill in a 2.4 GHz hotspot. Click **Compile**, hold **BOOTSEL** while plugging in the Pico, and drag `build/voice_car.uf2` onto the drive that appears.

**2. Start the laptop program** (Python 3.10 or newer, Windows commands shown):

```powershell
cd MS_03/MS_03_Team_25_Code/voice_recognition
python -m venv .venv
.venv\Scripts\python -m pip install -r requirements.txt
```

Download `vosk-model-small-en-us-0.15` from the [Vosk models page](https://alphacephei.com/vosk/models) and unzip it into `models/`. Then:

```powershell
.venv\Scripts\python voice_bridge.py --offline   # try the recogniser, no car needed
.venv\Scripts\python voice_bridge.py             # find the car on the hotspot and drive
```

Say **"tutorial"** for a guide that follows the game live, with the run clock and leaderboard.

<details>
<summary><b>See the tutorial page</b></summary>
<br>
<img src="assets/tutorial.png" alt="Tutorial page with the current step highlighted, a run clock and a leaderboard of nine runs">
<br><sub>Leaderboard times are from real runs, with names removed. The run in progress uses a simulated car.</sub>
</details>

**3. Test the game logic** on a PC, from `MS_03/MS_03_Team_25_Code`:

```bash
g++ -std=c++17 -Iapp -Iinclude -Idrivers -o sm_test \
    tests/test_state_machine.cpp app/car_state_machine.cpp app/voice_cmd.cpp
./sm_test    # 228 checks, 0 failed
```

More detail: [firmware guide](MS_03/MS_03_Team_25_Code/README.md) · [laptop program, network protocol and autopilot](MS_03/MS_03_Team_25_Code/voice_recognition/README.md)

## Known limits

- **Turns are timed, not measured.** The car has no wheel or rotation sensors, so battery level and floor grip change the angle. In the demo we straighten it by hand a few times. An IMU or wheel encoders would be the first upgrade.
- **"Write" still counts as "right".** They sound identical, so no second opinion helps.
- **The autopilot needs real-world tuning.** Motor power and timing have only been checked in simulation.

## Repository map

| Folder | Milestone | What's inside |
|---|---|---|
| [`MS_03`](MS_03) | Final car | FreeRTOS firmware, laptop program, tests, state chart, poster |
| [`MS_02`](MS_02) | Drivers and on-device AI | First working firmware, with the neural network on the Pico |
| [`MS_01`](MS_01) | Warm-up | Buttons and an LED on the Pico |

Milestones 2 and 3 also include a log of the prompts we gave AI coding assistants along the way.

## Team

Built by Team 25 for *CSEN 701 Embedded Systems* at the German University in Cairo, Winter 2026:

**Mohamed Alaa Elewainy** · **Mohamed Wissam Ibrahim** · **Yahia Ahmed Elkerdany** · **Mohamed Tamer Mohamed** · **Osama Yousef Nassar** · **Mahmoud Ashraf Abohady**

Thanks to our instructors: Dr. Catherine Elias, Eng. Bassant Elnaggar, Eng. Yaseen Abdulmajeed, Eng. Farah Khaled and Eng. Omar Riad.

Built with the [Pico SDK](https://github.com/raspberrypi/pico-sdk), [FreeRTOS](https://github.com/FreeRTOS/FreeRTOS-Kernel), [lwIP](https://savannah.nongnu.org/projects/lwip/), [Vosk](https://github.com/alphacep/vosk-api), [OpenCV](https://opencv.org/) and [Edge Impulse](https://edgeimpulse.com/). Each keeps its own licence.
