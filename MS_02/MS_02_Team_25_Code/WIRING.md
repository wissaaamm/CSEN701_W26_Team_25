# Wiring Guide: Car Voice Commands (Team 25, MS2)

How to connect every component to the Raspberry Pi **Pico W**. The pin numbers
here match [`include/pins.h`](include/pins.h). If you move a wire, change `pins.h`
**and** this file.

> **Golden rules**
> 1. **One common ground.** Battery −, L298N GND, buck converter GND, servo GND
>    and Pico GND must all be connected. A missing ground is the #1 cause of
>    "nothing works" and random resets.
> 2. **Never put more than 3.3 V on any Pico GPIO.**
> 3. **Never power the motors or the servo from the Pico's 3V3 pin.**
> 4. Do **not** use GP23, GP24, GP25 or GP29. The Pico W's Wi-Fi chip uses them.
> 5. Wire with the battery **switched off and USB unplugged**.

---

## 1. Power

```
 2x 18650 (7.4 V nominal, 8.4 V full)
   (+) ──► ON/OFF switch ──┬──────────────► L298N  "+12V" (VS) terminal
                           │
                           └──────────────► LM2596 buck  IN+
   (−) ──────────────┬─────────────────────► L298N  GND
                     └─────────────────────► LM2596 buck  IN−

 LM2596 OUT+ (set to 5.0 V BEFORE connecting anything!)
   ├──► Schottky diode (1N5817, stripe towards Pico) ──► Pico VSYS (pin 39)
   └──► Servo red wire (+5 V)
 LM2596 OUT− ──► common GND  (Pico GND pin 38, servo brown wire, L298N GND)
```

| From | To | Notes |
|---|---|---|
| Battery + (through switch) | L298N **+12V / VS** | Motor supply. The L298N drops ~2 V, so the motors see ~5–6 V. |
| Battery + (through switch) | LM2596 **IN+** | |
| Battery − | L298N **GND** and LM2596 **IN−** | |
| LM2596 **OUT+ (5.0 V)** | Schottky diode → Pico **VSYS (pin 39)** | The diode stops the 5 V rail from back-feeding the PC's USB port when both are connected. |
| LM2596 **OUT+ (5.0 V)** | Servo **red** | Servo current spikes are too large for the Pico. |
| LM2596 **OUT−** | Pico **GND (pin 38)** | This is the common ground. |

**L298N 5 V jumper and terminal:** leave the onboard "5V-EN" regulator jumper **on**
(the battery is below 12 V, so the module powers its own logic). **Do not connect
the L298N "+5V" terminal to the LM2596 output.** Two regulators fighting on one rail
can damage both. Leave that terminal unconnected.

**Set the LM2596 first:** power it from the battery with nothing on the output,
turn its trim pot until a multimeter reads **5.0 V**, and only then connect the Pico and servo.

---

## 2. Pico W pin overview

```
                 ┌──────USB──────┐
         GP0  1 ─┤               ├─ 40 VBUS
         GP1  2 ─┤               ├─ 39 VSYS  ◄── 5 V rail (via diode)
         GND  3 ─┤               ├─ 38 GND   ◄── common ground
  ENA    GP2  4 ─┤               ├─ 37 3V3_EN
  ENB    GP3  5 ─┤               ├─ 36 3V3(OUT) ──► MAX9814 VDD
  IN1    GP4  6 ─┤               ├─ 35 ADC_VREF
  IN2    GP5  7 ─┤               ├─ 34 GP28
         GND  8 ─┤               ├─ 33 AGND  ──► MAX9814 GND
  IN3    GP6  9 ─┤               ├─ 32 GP27
  IN4    GP7 10 ─┤               ├─ 31 GP26  ◄── MAX9814 OUT
  (SDA)  GP8 11 ─┤               ├─ 30 RUN
  (SCL)  GP9 12 ─┤               ├─ 29 GP22  ──► Buzzer
         GND 13 ─┤               ├─ 28 GND
  RGB R GP10 14 ─┤               ├─ 27 GP21
  RGB G GP11 15 ─┤               ├─ 26 GP20
  RGB B GP12 16 ─┤               ├─ 25 GP19
        GP13 17 ─┤               ├─ 24 GP18
         GND 18 ─┤               ├─ 23 GND
 Button GP14 19 ─┤               ├─ 22 GP17
 Limit  GP15 20 ─┤               ├─ 21 GP16  ──► Servo signal
                 └───────────────┘
```
(GP0 is not used. "(SDA)/(SCL)" are reserved for the optional LCD.)

---

## 3. Component by component

### 3.1 L298N motor driver + 4 TT motors

**Remove the ENA and ENB jumpers** on the L298N (the two little caps next to the
screw terminals). Without that, speed control does nothing and the motors always run at full speed.

| L298N pin | Pico | Phys. pin | Purpose |
|---|---|---|---|
| ENA | GP2 | 4 | Left side speed (PWM) |
| IN1 | GP4 | 6 | Left direction |
| IN2 | GP5 | 7 | Left direction |
| IN3 | GP6 | 9 | Right direction |
| IN4 | GP7 | 10 | Right direction |
| ENB | GP3 | 5 | Right side speed (PWM) |
| GND | GND | 3 / 8 / 38 | **Must** be shared with the Pico |

| L298N output | Motors |
|---|---|
| OUT1 / OUT2 | Both **left** motors, in parallel (front-left + rear-left) |
| OUT3 / OUT4 | Both **right** motors, in parallel (front-right + rear-right) |

- When wiring two motors in parallel, connect them so both wheels on that side spin the
  **same way**. Check with test mode 4 (car lifted).
- If a whole side turns backwards on "forward", don't rewire it. Set
  `MOTOR_LEFT_INVERT` or `MOTOR_RIGHT_INVERT = true` in `include/config.h`.
- Solder a **0.1 µF ceramic capacitor across each motor's two terminals**. This
  cuts the electrical noise that otherwise ends up in the microphone signal.

### 3.2 Servo (SG90 / MG90S): reward release

| Servo wire | Connect to |
|---|---|
| Brown / black | Common GND |
| Red | **5 V rail** (LM2596 OUT+), **not** the Pico |
| Orange / yellow (signal) | **GP16** (phys. pin 21) |

Recommended: a 100–470 µF electrolytic capacitor across the servo's 5 V and GND,
close to the servo, to absorb current spikes that can reset the Pico.

### 3.3 Microphone (MAX9814 module)

| MAX9814 pin | Connect to | Phys. pin | Notes |
|---|---|---|---|
| VDD | **3V3(OUT)** | 36 | 3.3 V keeps the output inside the ADC range |
| GND | **AGND** | 33 | The analog ground, not a motor ground point |
| OUT | **GP26 / ADC0** | 31 | Audio, ~2 Vpp around a ~1.25 V bias |
| GAIN | **GND** | | 50 dB gain (floating = 60 dB, VDD = 40 dB) |
| A/R | leave unconnected | | Default attack/release ratio |

- Keep the mic wires **short** and route them **away** from the motor and battery wires.
- Mount the mic away from the motors and pointing up or forward towards the player.

### 3.4 RGB LED (5 mm, common cathode)

| LED leg | Connect to |
|---|---|
| Longest leg (common **cathode**) | GND |
| Red | 220 Ω resistor → **GP10** (phys. 14) |
| Green | 220 Ω resistor → **GP11** (phys. 15) |
| Blue | 220 Ω resistor → **GP12** (phys. 16) |

If the LED is **common anode** instead (it lights when the long leg goes to 3.3 V):
connect the long leg to **3V3(OUT)** and set `RGB_LED_COMMON_ANODE = true` in `config.h`.

### 3.5 Buzzer

| Buzzer module pin | Connect to |
|---|---|
| VCC | 3V3(OUT) (pin 36), or 5 V for a louder module |
| GND | GND |
| I/O / S / signal | **GP22** (phys. 29) |

- Use a buzzer **module** (it has its own transistor). A bare buzzer can draw ~30 mA,
  which is more than a GPIO pin can safely supply. If you only have a bare buzzer,
  drive it through an NPN transistor (e.g. 2N2222 + 1 kΩ base resistor).
- Active buzzer (beeps when given DC): `BUZZER_IS_ACTIVE = true`.
  Passive buzzer (silent on DC): set it to `false`.

### 3.6 Start push button (6×6 mm)

| Button | Connect to |
|---|---|
| One leg | **GP14** (phys. 19) |
| Diagonally opposite leg | GND |

No resistor needed: the Pico's internal pull-up is enabled in software.

### 3.7 Limit switch (KW11-3Z, win detection)

| Switch terminal | Connect to |
|---|---|
| **COM** | GND |
| **NO** (normally open) | **GP15** (phys. 20) |
| NC | leave unconnected |

- Mount it at the **front** of the car with the lever sticking out, so it gets
  pressed when the car touches the end of the maze.
- Recommended for noise immunity (long wire next to the motors): add a **100 nF**
  capacitor between GP15 and GND at the switch, and optionally an external
  **10 kΩ pull-up** from GP15 to 3V3. The internal pull-up is weak.

---

## 4. Before the first power-on (checklist)

- [ ] LM2596 output measured at **5.0 V** with nothing connected
- [ ] Common ground: battery −, L298N GND, LM2596 OUT−, servo brown, Pico GND
- [ ] Nothing powered from Pico 3V3 except the mic, the RGB LED (common anode only) and the buzzer module
- [ ] ENA/ENB jumpers **removed** from the L298N
- [ ] L298N "+5V" terminal **not** connected to the LM2596
- [ ] Schottky diode on VSYS, stripe towards the Pico
- [ ] No wire on GP23/24/25/29
- [ ] 0.1 µF capacitor across every motor
- [ ] Car **lifted** off the table before running the motor test

## 5. Bring-up order (one test at a time)

Set `TEST_MODE` in `CMakeLists.txt` (or `cmake -DTEST_MODE=n ..`), build, flash
the `.uf2`, and open the Pico's USB serial port to read the messages.

| Step | TEST_MODE | Expect |
|---|---|---|
| 1 | 6 (RGB) | Red, green, blue, white… then fades. Inverted? → common-anode flag |
| 2 | 7 (Buzzer) | 1 beep, 3 beeps, 3 beeps while the LED fades |
| 3 | 2 (Button) | Green while pressed |
| 4 | 3 (Limit switch) | Blue while pressed, one beep per press |
| 5 | 5 (Servo) | 0° / 90° / 180°, sweep, 90° hold 2 s |
| 6 | 4 (Motors, **car lifted**) | Press the button: ramps, reverse, turns, brake. Limit switch = instant stop |
| 7 | 1 (Mic) | LED brighter when you talk. The printed `dc` should be ~1500–1600 |

## 6. Troubleshooting

| Symptom | Likely cause |
|---|---|
| Pico resets when the motors or servo start | Missing common ground, LM2596 too weak/low, or no capacitor on the servo |
| Motors always at full speed | ENA/ENB jumpers still on |
| One side spins backwards | Flip `MOTOR_*_INVERT` in `config.h` |
| Motors hum but don't turn | Duty too low: raise `MOTOR_MIN_DUTY_PCT`; battery low |
| Servo jitters or buzzes at the ends | Narrow `SERVO_MIN/MAX_PULSE_US`; check its 5 V supply |
| Mic `dc` reads ~0 or ~4095 | OUT not on GP26, or VDD/GND not connected |
| Mic level jumps when the motors run | Motor caps missing; mic wires too close to the motor wires |
| Limit switch triggers by itself | Add the 100 nF capacitor and the external 10 kΩ pull-up |
| No serial output | Wrong COM port; wait ~2 s after plugging in |
