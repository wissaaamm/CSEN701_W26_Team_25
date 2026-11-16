/**
 * @file main_test.cpp
 * @brief MS2 test harness: exercises each driver on the real hardware.
 *
 * Select the test with TEST_MODE. Either edit the default below or pass it
 * from CMake:  cmake -DTEST_MODE=2 ..
 *
 *   1  MIC -> RGB brightness          (TODO: mic driver)
 *   2  Button -> LED                  pressed = green, released = off
 *   3  Limit switch -> LED + buzzer   held = blue, each press = one beep
 *   4  Motors (LIFT THE CAR!)         press button to run: ramps, reverse, turns, brake;
 *                                     limit switch aborts and stops instantly
 *   5  Servo                          calibration points, sweep, reward move
 *   6  RGB LED                        R, G, B, white, then brightness fades
 *   7  Buzzer                         single beep, blocking + non-blocking error pattern
 *   8  All-in-one demo                (TODO: after all drivers exist)
 *
 * Output goes to USB serial (open the COM port at any baud rate).
 */
#include <cstdio>

#include "pico/stdlib.h"

#include "button.h"
#include "buzzer.h"
#include "config.h"
#include "limit_switch.h"
#include "motor_l298n.h"
#include "rgb_led.h"
#include "servo.h"

#ifndef TEST_MODE
#define TEST_MODE 6
#endif

static RgbLed      led;
static Buzzer      buzzer;
static Button      button;
static LimitSwitch limit_switch;
static Servo       servo;
static MotorL298N  motors;

// ---------------------------------------------------------------------------
// Test 3: Limit switch -> LED + buzzer
// ---------------------------------------------------------------------------
[[noreturn]] static void test_limit_switch() {
    printf("TEST 3: Limit switch. Held = blue LED, each press = one beep.\n");
    bool was_down = false;
    while (true) {
        if (limit_switch.triggered()) {
            limit_switch.clear();
            buzzer.beep(1, 150, 0);  // non-blocking
            printf("PRESSED (accepted presses = %lu)\n",
                   static_cast<unsigned long>(limit_switch.press_count()));
        }
        const bool down = limit_switch.is_pressed();
        if (down != was_down) {
            led.set(down ? rgb::BLUE : rgb::OFF);
            if (!down) {
                printf("released\n");
            }
            was_down = down;
        }
        sleep_ms(5);
    }
}

// ---------------------------------------------------------------------------
// Test 4: Motors
// ---------------------------------------------------------------------------
/// Sleep that returns false as soon as the limit switch fires.
static bool safe_sleep(uint32_t ms) {
    const absolute_time_t end = make_timeout_time_ms(ms);
    while (!time_reached(end)) {
        if (limit_switch.triggered()) {
            return false;
        }
        sleep_ms(1);
    }
    return true;
}

/// Ramp 0 -> 100 -> 0 %. lsign/rsign: +1 forward, -1 reverse, 0 = side off.
static bool ramp(int lsign, int rsign) {
    for (int p = 0; p <= 100; p += 5) {
        motors.set(lsign * p, rsign * p);
        if (!safe_sleep(80)) return false;
    }
    for (int p = 100; p >= 0; p -= 5) {
        motors.set(lsign * p, rsign * p);
        if (!safe_sleep(80)) return false;
    }
    motors.stop();
    return safe_sleep(500);
}

static bool motor_sequence() {
    printf("left side forward ramp\n");
    if (!ramp(+1, 0)) return false;
    printf("right side forward ramp\n");
    if (!ramp(0, +1)) return false;
    printf("both forward ramp\n");
    if (!ramp(+1, +1)) return false;
    printf("both reverse ramp\n");
    if (!ramp(-1, -1)) return false;

    printf("RIGHT turn split: left %d %%, right %d %% for %lu ms, then stop\n",
           MOTOR_TURN_FAST_PCT, MOTOR_TURN_SLOW_PCT, static_cast<unsigned long>(T_TURN_MS));
    motors.set(MOTOR_TURN_FAST_PCT, MOTOR_TURN_SLOW_PCT);
    if (!safe_sleep(T_TURN_MS)) return false;
    motors.stop();
    if (!safe_sleep(1000)) return false;

    printf("LEFT turn split: left %d %%, right %d %% for %lu ms, then stop\n",
           MOTOR_TURN_SLOW_PCT, MOTOR_TURN_FAST_PCT, static_cast<unsigned long>(T_TURN_MS));
    motors.set(MOTOR_TURN_SLOW_PCT, MOTOR_TURN_FAST_PCT);
    if (!safe_sleep(T_TURN_MS)) return false;
    motors.stop();
    if (!safe_sleep(1000)) return false;

    printf("forward %d %% for 1 s, then stop (coast)\n", MOTOR_FORWARD_PCT);
    motors.set(MOTOR_FORWARD_PCT, MOTOR_FORWARD_PCT);
    if (!safe_sleep(1000)) return false;
    motors.stop();
    if (!safe_sleep(1500)) return false;

    printf("forward %d %% for 1 s, then BRAKE\n", MOTOR_FORWARD_PCT);
    motors.set(MOTOR_FORWARD_PCT, MOTOR_FORWARD_PCT);
    if (!safe_sleep(1000)) return false;
    motors.brake();
    if (!safe_sleep(500)) return false;
    motors.stop();
    return true;
}

[[noreturn]] static void test_motors() {
    printf("TEST 4: Motors. LIFT THE CAR so the wheels spin freely!\n");
    while (true) {
        printf("Press the start button to run the sequence...\n");
        led.set(rgb::YELLOW);
        while (!button.was_pressed()) {
            sleep_ms(5);
        }
        limit_switch.clear();
        led.set(rgb::GREEN);

        if (motor_sequence()) {
            printf("sequence done\n");
            led.off();
        } else {
            motors.stop();  // the ISR already stopped them; this is belt and braces
            printf("LIMIT SWITCH hit -> motors stopped immediately\n");
            led.set(rgb::BLUE);
            buzzer.beep(1, 300, 0);
            sleep_ms(1500);
        }
    }
}

// ---------------------------------------------------------------------------
// Test 5: Servo
// ---------------------------------------------------------------------------
[[noreturn]] static void test_servo() {
    printf("TEST 5: Servo (pulse range %lu..%lu us)\n",
           static_cast<unsigned long>(SERVO_MIN_PULSE_US),
           static_cast<unsigned long>(SERVO_MAX_PULSE_US));
    while (true) {
        // Calibration points: check the horn really sits at 0 / 90 / 180 deg.
        const float points[] = {0.0f, 90.0f, 180.0f, 90.0f, 0.0f};
        for (float a : points) {
            servo.set_angle(a);
            printf("angle %3d deg -> pulse %lu us\n", static_cast<int>(a),
                   static_cast<unsigned long>(servo.pulse_us()));
            sleep_ms(1200);
        }

        printf("sweep 0 -> 180 -> 0\n");
        for (int a = 0; a <= 180; a += 2) {
            servo.set_angle(static_cast<float>(a));
            sleep_ms(20);
        }
        for (int a = 180; a >= 0; a -= 2) {
            servo.set_angle(static_cast<float>(a));
            sleep_ms(20);
        }
        sleep_ms(1000);

        printf("reward move, blocking (%d deg for %lu ms, then back)\n",
               static_cast<int>(SERVO_RELEASE_ANGLE),
               static_cast<unsigned long>(SERVO_RELEASE_HOLD_MS));
        servo.release_reward_blocking();
        sleep_ms(1500);

        printf("reward move, NON-blocking (LED blue while holding)\n");
        led.set(rgb::BLUE);
        servo.release_reward();
        while (servo.is_busy()) {
            sleep_ms(10);
        }
        led.off();
        sleep_ms(2000);
    }
}

// ---------------------------------------------------------------------------
// Test 2: Button -> LED
// ---------------------------------------------------------------------------
[[noreturn]] static void test_button() {
    printf("TEST 2: Button -> LED. Press = green, release = off.\n");
    uint32_t presses = 0;
    while (true) {
        if (button.was_pressed()) {
            ++presses;
            led.set(rgb::GREEN);
            printf("pressed   (count = %lu)\n", static_cast<unsigned long>(presses));
        }
        if (button.was_released()) {
            led.off();
            printf("released\n");
        }
        sleep_ms(1);  // poll at ~1 kHz, well under the debounce time
    }
}

// ---------------------------------------------------------------------------
// Test 6: RGB LED
// ---------------------------------------------------------------------------
static void fade(RgbColor c) {
    led.set(c);
    for (int b = 0; b <= 255; b += 3) {
        led.set_brightness(static_cast<uint8_t>(b));
        sleep_ms(8);
    }
    for (int b = 255; b >= 0; b -= 3) {
        led.set_brightness(static_cast<uint8_t>(b));
        sleep_ms(8);
    }
    led.set_brightness(255);
}

[[noreturn]] static void test_rgb() {
    printf("TEST 6: RGB LED\n");
    struct Named { const char *name; RgbColor c; };
    const Named colors[] = {
        {"RED", rgb::RED},       {"GREEN", rgb::GREEN},   {"BLUE", rgb::BLUE},
        {"WHITE", rgb::WHITE},   {"YELLOW", rgb::YELLOW}, {"CYAN", rgb::CYAN},
        {"MAGENTA", rgb::MAGENTA},
    };
    while (true) {
        for (const Named &n : colors) {
            printf("colour: %s\n", n.name);
            led.set(n.c);
            sleep_ms(1000);
        }
        led.off();
        sleep_ms(500);

        printf("brightness fade: green, blue, white\n");
        fade(rgb::GREEN);
        fade(rgb::BLUE);
        fade(rgb::WHITE);
        led.off();
        sleep_ms(1000);
    }
}

// ---------------------------------------------------------------------------
// Test 7: Buzzer
// ---------------------------------------------------------------------------
[[noreturn]] static void test_buzzer() {
    printf("TEST 7: Buzzer (%s)\n", BUZZER_IS_ACTIVE ? "active" : "passive");
    while (true) {
        printf("single beep (200 ms)\n");
        buzzer.beep_blocking(1, 200, 0);
        sleep_ms(1000);

        printf("error pattern, blocking (3 x 100 ms)\n");
        buzzer.beep_blocking(BUZZER_ERROR_BEEPS, BUZZER_ERROR_ON_MS, BUZZER_ERROR_OFF_MS);
        sleep_ms(1000);

        // Non-blocking: the LED keeps fading while the buzzer beeps in the
        // background, which shows the main loop is not blocked.
        printf("error pattern, NON-blocking while the LED fades\n");
        buzzer.error_pattern();
        led.set(rgb::RED);
        int b = 0, step = 5;
        while (buzzer.is_busy()) {
            led.set_brightness(static_cast<uint8_t>(b));
            b += step;
            if (b >= 255 || b <= 0) {
                step = -step;
                b = b >= 255 ? 255 : 0;
            }
            sleep_ms(5);
        }
        led.off();
        led.set_brightness(255);
        sleep_ms(1000);

        if (!BUZZER_IS_ACTIVE) {
            printf("tone sweep 500 -> 3000 Hz\n");
            for (uint32_t f = 500; f <= 3000; f += 250) {
                buzzer.tone(f);
                sleep_ms(150);
            }
            buzzer.off();
            sleep_ms(1000);
        }
    }
}

// ---------------------------------------------------------------------------

int main() {
    stdio_init_all();
    sleep_ms(2000);  // give the USB serial port time to enumerate

    // Motors first, so the outputs are driven LOW (stopped) as early as possible.
    motors.init();
    led.init();
    buzzer.init();
    button.init();
    servo.init();
    limit_switch.init();

    // Safety in every mode: the limit switch cuts the motors from the ISR.
    limit_switch.set_callback([](void *) { motors.stop(); });

    printf("\nCSEN701 Team 25 - MS2 driver tests, TEST_MODE = %d\n", TEST_MODE);

#if TEST_MODE == 2
    test_button();
#elif TEST_MODE == 3
    test_limit_switch();
#elif TEST_MODE == 4
    test_motors();
#elif TEST_MODE == 5
    test_servo();
#elif TEST_MODE == 6
    test_rgb();
#elif TEST_MODE == 7
    test_buzzer();
#else
#error "TEST_MODE not implemented yet (available: 2-7)"
#endif
}
