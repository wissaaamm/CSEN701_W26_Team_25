// Tunable values. Anything marked "calibrate" needs to be checked on the real car.
#ifndef CONFIG_H
#define CONFIG_H

#include <cstdint>

// RGB LED
constexpr bool     RGB_LED_COMMON_ANODE = false;
constexpr uint32_t RGB_PWM_FREQ_HZ = 5000;

// Buzzer (active, + on GP15): wrong phrase / no "go car" = 3 short beeps
constexpr uint32_t BUZZER_ERROR_BEEPS  = 3;
constexpr uint32_t BUZZER_ERROR_ON_MS  = 300;
constexpr uint32_t BUZZER_ERROR_OFF_MS = 100;

// Button / limit switch
constexpr uint32_t BUTTON_DEBOUNCE_MS = 30;
constexpr uint32_t LIMIT_SWITCH_DEBOUNCE_MS = 50;

// Servo (pulse range needs calibrating on our SG90)
constexpr uint32_t SERVO_PWM_FREQ_HZ = 50;
constexpr uint32_t SERVO_MIN_PULSE_US = 500;
constexpr uint32_t SERVO_MAX_PULSE_US = 2500;
constexpr float    SERVO_REST_ANGLE      = 48.0f;    // calibrated on the car 2026-12-16
constexpr float    SERVO_RELEASE_ANGLE   = 150.0f;   // pushes the reward into the bin (was 135, changed 2026-12-20)
constexpr uint32_t SERVO_RELEASE_HOLD_MS = 10000;   // team choice 2026-12-16 (spec says 2 s)

// Motors
constexpr uint32_t MOTOR_PWM_FREQ_HZ = 1000;
constexpr int      MOTOR_MIN_DUTY_PCT = 0;      // 0 = speed % is the real PWM duty (was 45; low duty may only hum)
constexpr bool     MOTOR_LEFT_INVERT  = true;   // the car drove backwards on "forward" (2026-12-16)
constexpr bool     MOTOR_RIGHT_INVERT = true;
constexpr int      MOTOR_FORWARD_PCT   = 33;    // slow, so "stop" lands in time (calibrated on the car 2026-12-17)
constexpr int      MOTOR_TURN_FAST_PCT = 100;   // outer wheels
constexpr int      MOTOR_TURN_SLOW_PCT = 0;     // inner wheels ("reduced speed")
constexpr uint32_t T_TURN_LEFT_MS  = 398;       // 90 deg turn times, calibrated on the car 2026-12-17.
constexpr uint32_t T_TURN_RIGHT_MS = 375;       // Tune live: type "left <ms>" / "right <ms>" in voice_bridge or the console

// Camera autopilot (voice_recognition/autopilot.py): longest motor run one MOVE message may ask for.
// The laptop sends a new MOVE every ~100 ms while it drives, so the car stops by itself
// within this time if the laptop, the camera or the WiFi goes quiet.
constexpr uint32_t MOVE_MAX_MS = 500;

// Game
constexpr uint32_t GAME_ACTIVATION_TIMEOUT_MS = 5000;   // time to say "go car" after the button

// WiFi: the car and the laptop both join the phone's hotspot (2.4 GHz, WPA2).
// The real name/password go in include/wifi_credentials.h, which is not in git.
#if __has_include("wifi_credentials.h")
#include "wifi_credentials.h"
#endif
#ifndef WIFI_SSID
#define WIFI_SSID     "TEAM25-HOTSPOT"
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD "change-me"
#endif

// UDP link to the laptop (protocol: voice_recognition/README.md)
constexpr uint16_t NET_UDP_PORT          = 4210;
constexpr uint32_t NET_RX_TIMEOUT_MS     = 50;          // recvfrom() wakes up at least this often
constexpr uint32_t NET_LINK_TIMEOUT_MS   = 1000;        // no packet for this long = link lost (laptop pings every 200 ms)
constexpr uint32_t NET_STATUS_PERIOD_MS  = 500;
constexpr uint32_t WIFI_JOIN_TIMEOUT_MS  = 15000;       // one join attempt; retried forever
constexpr bool     LINK_LOSS_STOPS_CAR   = true;        // "stop" can't reach the car, so stop it

// RTOS tasks: priority (higher = more urgent), stack in words (4 bytes), core.
// Reasons in the comment at the top of app/main.cpp.
constexpr unsigned CORE_CONTROL = 0;
constexpr unsigned CORE_NET     = 1;

constexpr unsigned PRIO_DRIVE      = 5;
constexpr unsigned PRIO_NET        = 5;
constexpr unsigned PRIO_SUPERVISOR = 4;
constexpr unsigned PRIO_INPUT      = 3;
constexpr unsigned PRIO_FEEDBACK   = 2;
constexpr unsigned PRIO_CONSOLE    = 1;

constexpr uint32_t STACK_DRIVE      = 384;
constexpr uint32_t STACK_NET        = 1024;
constexpr uint32_t STACK_SUPERVISOR = 768;
constexpr uint32_t STACK_INPUT      = 256;
constexpr uint32_t STACK_FEEDBACK   = 384;
constexpr uint32_t STACK_CONSOLE    = 768;

constexpr uint32_t INPUT_PERIOD_MS   = 10;   // button poll
constexpr uint32_t CONSOLE_PERIOD_MS = 20;   // USB serial poll

#endif
