// MS2 driver tests. Pick one with TEST_MODE (in CMakeLists or cmake -DTEST_MODE=n)
//   1 mic -> led brightness
//   2 button -> led
//   3 limit switch -> led + buzzer
//   4 motors (lift the car first!)
//   5 servo
//   6 rgb led
//   7 buzzer
//   8 kws recorder (use with tools/record.py to collect training clips)
#include <cstdio>

#include "pico/stdlib.h"

#include "button.h"
#include "buzzer.h"
#include "config.h"
#include "limit_switch.h"
#include "mic_max9814.h"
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
static MicMax9814  mic;

[[noreturn]] static void test_mic() {
    printf("test 1: mic -> led\n");
    if (!mic.init()) {
        printf("no free dma channels for the mic\n");
        led.set(rgb::RED);
        while (true) tight_loop_contents();
    }
    mic.start();
    led.set(rgb::GREEN);
    led.set_brightness(0);

    static int16_t block[MicMax9814::BLOCK_SAMPLES];
    uint32_t shown = 0;
    uint32_t blocks = 0;
    while (true) {
        if (!mic.read_block(block)) {
            tight_loop_contents();
            continue;
        }
        const uint32_t rms = mic.level_rms();

        uint32_t target = 0;
        if (rms > MIC_LED_NOISE_FLOOR) {
            target = (rms - MIC_LED_NOISE_FLOOR) * 255u /
                     (MIC_LED_FULL_SCALE - MIC_LED_NOISE_FLOOR);
            if (target > 255) target = 255;
        }
        // jump up fast, fade down slowly so it doesn't flicker
        shown = target > shown ? target : (shown * 7u) / 8u;
        led.set_brightness(static_cast<uint8_t>(shown));

        if (++blocks % 4 == 0) {
            printf("rms %5lu  peak %5u  dc %4u  led %3lu  dropped %lu\n",
                   static_cast<unsigned long>(rms), mic.level_peak(), mic.dc_offset(),
                   static_cast<unsigned long>(shown),
                   static_cast<unsigned long>(mic.blocks_dropped()));
        }
    }
}

[[noreturn]] static void test_limit_switch() {
    printf("test 3: limit switch\n");
    bool was_down = false;
    while (true) {
        if (limit_switch.triggered()) {
            limit_switch.clear();
            buzzer.beep(1, 150, 0);
            printf("pressed (%lu)\n", static_cast<unsigned long>(limit_switch.press_count()));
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

// returns false as soon as the limit switch fires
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

// 0 -> 100 -> 0. sign: 1 forward, -1 reverse, 0 off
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
    printf("left forward\n");
    if (!ramp(1, 0)) return false;
    printf("right forward\n");
    if (!ramp(0, 1)) return false;
    printf("both forward\n");
    if (!ramp(1, 1)) return false;
    printf("both reverse\n");
    if (!ramp(-1, -1)) return false;

    printf("right turn: %d / %d for %lu ms\n", MOTOR_TURN_FAST_PCT, MOTOR_TURN_SLOW_PCT,
           static_cast<unsigned long>(T_TURN_MS));
    motors.set(MOTOR_TURN_FAST_PCT, MOTOR_TURN_SLOW_PCT);
    if (!safe_sleep(T_TURN_MS)) return false;
    motors.stop();
    if (!safe_sleep(1000)) return false;

    printf("left turn: %d / %d for %lu ms\n", MOTOR_TURN_SLOW_PCT, MOTOR_TURN_FAST_PCT,
           static_cast<unsigned long>(T_TURN_MS));
    motors.set(MOTOR_TURN_SLOW_PCT, MOTOR_TURN_FAST_PCT);
    if (!safe_sleep(T_TURN_MS)) return false;
    motors.stop();
    if (!safe_sleep(1000)) return false;

    printf("forward then stop\n");
    motors.set(MOTOR_FORWARD_PCT, MOTOR_FORWARD_PCT);
    if (!safe_sleep(1000)) return false;
    motors.stop();
    if (!safe_sleep(1500)) return false;

    printf("forward then brake\n");
    motors.set(MOTOR_FORWARD_PCT, MOTOR_FORWARD_PCT);
    if (!safe_sleep(1000)) return false;
    motors.brake();
    if (!safe_sleep(500)) return false;
    motors.stop();
    return true;
}

[[noreturn]] static void test_motors() {
    printf("test 4: motors, lift the car!\n");
    while (true) {
        printf("press the button to start\n");
        led.set(rgb::YELLOW);
        while (!button.was_pressed()) {
            sleep_ms(5);
        }
        limit_switch.clear();
        motors.release_emergency_stop();
        led.set(rgb::GREEN);

        if (motor_sequence()) {
            printf("done\n");
            led.off();
        } else {
            printf("limit switch -> stopped\n");
            led.set(rgb::BLUE);
            buzzer.beep(1, 300, 0);
            sleep_ms(1500);
        }
    }
}

[[noreturn]] static void test_servo() {
    printf("test 5: servo (%lu..%lu us)\n",
           static_cast<unsigned long>(SERVO_MIN_PULSE_US),
           static_cast<unsigned long>(SERVO_MAX_PULSE_US));
    while (true) {
        const float points[] = {0.0f, 90.0f, 180.0f, 90.0f, 0.0f};
        for (float a : points) {
            servo.set_angle(a);
            printf("%3d deg -> %lu us\n", static_cast<int>(a),
                   static_cast<unsigned long>(servo.pulse_us()));
            sleep_ms(1200);
        }

        printf("sweep\n");
        for (int a = 0; a <= 180; a += 2) {
            servo.set_angle(static_cast<float>(a));
            sleep_ms(20);
        }
        for (int a = 180; a >= 0; a -= 2) {
            servo.set_angle(static_cast<float>(a));
            sleep_ms(20);
        }
        sleep_ms(1000);

        printf("reward (blocking)\n");
        servo.release_reward_blocking();
        sleep_ms(1500);

        printf("reward (timer)\n");
        led.set(rgb::BLUE);
        servo.release_reward();
        while (servo.is_busy()) {
            sleep_ms(10);
        }
        led.off();
        sleep_ms(2000);
    }
}

[[noreturn]] static void test_button() {
    printf("test 2: button -> led\n");
    uint32_t presses = 0;
    while (true) {
        if (button.was_pressed()) {
            ++presses;
            led.set(rgb::GREEN);
            printf("pressed (%lu)\n", static_cast<unsigned long>(presses));
        }
        if (button.was_released()) {
            led.off();
            printf("released\n");
        }
        sleep_ms(1);
    }
}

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
    printf("test 6: rgb\n");
    struct Named { const char *name; RgbColor c; };
    const Named colors[] = {
        {"red", rgb::RED},       {"green", rgb::GREEN},   {"blue", rgb::BLUE},
        {"white", rgb::WHITE},   {"yellow", rgb::YELLOW}, {"cyan", rgb::CYAN},
        {"magenta", rgb::MAGENTA},
    };
    while (true) {
        for (const Named &n : colors) {
            printf("%s\n", n.name);
            led.set(n.c);
            sleep_ms(1000);
        }
        led.off();
        sleep_ms(500);

        printf("fades\n");
        fade(rgb::GREEN);
        fade(rgb::BLUE);
        fade(rgb::WHITE);
        led.off();
        sleep_ms(1000);
    }
}

[[noreturn]] static void test_buzzer() {
    printf("test 7: buzzer (%s)\n", BUZZER_IS_ACTIVE ? "active" : "passive");
    while (true) {
        printf("one beep\n");
        buzzer.beep_blocking(1, 200, 0);
        sleep_ms(1000);

        printf("error pattern\n");
        buzzer.beep_blocking(BUZZER_ERROR_BEEPS, BUZZER_ERROR_ON_MS, BUZZER_ERROR_OFF_MS);
        sleep_ms(1000);

        // led keeps fading while it beeps -> shows beep() doesn't block
        printf("error pattern (non-blocking)\n");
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
            printf("tone sweep\n");
            for (uint32_t f = 500; f <= 3000; f += 250) {
                buzzer.tone(f);
                sleep_ms(150);
            }
            buzzer.off();
            sleep_ms(1000);
        }
    }
}

// Records REC_SAMPLES of audio into ram, then dumps it over usb serial as hex:
//   REC <n>\n  <64 samples per line, 4 hex digits each>\n ...  END\n
// Triggered by the button or by 'c' from the pc. 'm' toggles the motors
// (forward) so motor noise can be recorded with the same mic.
static constexpr uint32_t REC_SAMPLES = MIC_SAMPLE_RATE_HZ * 3 / 2;   // 1.5 s
static constexpr uint32_t REC_BLOCKS =
    (REC_SAMPLES + MicMax9814::BLOCK_SAMPLES - 1) / MicMax9814::BLOCK_SAMPLES;
static int16_t rec_buf[REC_BLOCKS * MicMax9814::BLOCK_SAMPLES];

static void record_clip() {
    led.set(rgb::RED);
    int16_t *dst = rec_buf;
    mic.read_block(dst);   // throw away a half-old block
    const uint32_t dropped_before = mic.blocks_dropped();
    for (uint32_t b = 0; b < REC_BLOCKS; ++b) {
        while (!mic.read_block(dst)) {
            tight_loop_contents();
        }
        dst += MicMax9814::BLOCK_SAMPLES;
    }
    const uint32_t dropped = mic.blocks_dropped() - dropped_before;
    led.set(rgb::YELLOW);

    printf("REC %lu %lu\n", static_cast<unsigned long>(REC_SAMPLES),
           static_cast<unsigned long>(dropped));
    for (uint32_t i = 0; i < REC_SAMPLES; ++i) {
        printf("%04x", static_cast<uint16_t>(rec_buf[i]));
        if (i % 64 == 63) putchar('\n');
    }
    printf("\nEND\n");
    led.set(rgb::GREEN);
}

[[noreturn]] static void test_recorder() {
    printf("test 8: kws recorder\n");
    if (!mic.init()) {
        printf("no free dma channels for the mic\n");
        led.set(rgb::RED);
        while (true) tight_loop_contents();
    }
    mic.start();
    led.set(rgb::GREEN);
    bool motors_on = false;
    static int16_t scratch[MicMax9814::BLOCK_SAMPLES];
    while (true) {
        mic.read_block(scratch);   // keep the driver's unread flag clear
        const int ch = getchar_timeout_us(0);
        if (ch == 'c' || button.was_pressed()) {
            record_clip();
        } else if (ch == 'm') {
            motors_on = !motors_on;
            if (motors_on) {
                motors.release_emergency_stop();
                motors.set(MOTOR_FORWARD_PCT, MOTOR_FORWARD_PCT);
            } else {
                motors.stop();
            }
            printf("motors %s\n", motors_on ? "on" : "off");
        }
        sleep_ms(1);
    }
}

int main() {
    stdio_init_all();
    sleep_ms(2000);   // time to open the serial monitor

    motors.init();    // first, so the motor pins are low asap
    led.init();
    buzzer.init();
    button.init();
    servo.init();
    limit_switch.init();

    limit_switch.set_callback([](void *) { motors.emergency_stop(); });

    printf("\nteam 25 ms2 tests, mode %d\n", TEST_MODE);

#if TEST_MODE == 1
    test_mic();
#elif TEST_MODE == 2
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
#elif TEST_MODE == 8
    test_recorder();
#else
#error "unknown TEST_MODE (1-8)"
#endif
}
