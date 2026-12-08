// Tunable values. Anything marked "calibrate" needs to be checked on the real car.
#ifndef CONFIG_H
#define CONFIG_H

#include <cstdint>

// RGB LED
constexpr bool     RGB_LED_COMMON_ANODE = false;
constexpr uint32_t RGB_PWM_FREQ_HZ = 5000;

// Buzzer (active, + on GP22)
constexpr uint32_t BUZZER_ERROR_BEEPS  = 3;
constexpr uint32_t BUZZER_ERROR_ON_MS  = 300;
constexpr uint32_t BUZZER_ERROR_OFF_MS = 100;

// Button
constexpr uint32_t BUTTON_DEBOUNCE_MS = 30;

// Limit switch
constexpr uint32_t LIMIT_SWITCH_DEBOUNCE_MS = 50;

// Servo (pulse range needs calibrating on our SG90)
constexpr uint32_t SERVO_PWM_FREQ_HZ = 50;
constexpr uint32_t SERVO_MIN_PULSE_US = 500;
constexpr uint32_t SERVO_MAX_PULSE_US = 2500;
constexpr float    SERVO_REST_ANGLE      = 0.0f;
constexpr float    SERVO_RELEASE_ANGLE   = 90.0f;
constexpr uint32_t SERVO_RELEASE_HOLD_MS = 2000;

// Motors
constexpr uint32_t MOTOR_PWM_FREQ_HZ = 1000;
constexpr int      MOTOR_MIN_DUTY_PCT = 45;     // TT motors stall below this (calibrate)
constexpr bool     MOTOR_LEFT_INVERT  = false;
constexpr bool     MOTOR_RIGHT_INVERT = false;
constexpr int      MOTOR_FORWARD_PCT   = 55;     // lower = quieter motors = better voice recognition
constexpr int      MOTOR_TURN_FAST_PCT = 100;
constexpr int      MOTOR_TURN_SLOW_PCT = 0;
constexpr uint32_t T_TURN_MS = 900;             // 90 deg turn time

// Game
constexpr uint32_t GAME_ACTIVATION_TIMEOUT_MS = 5000;   // time to say "go car" after the button

// WiFi access point + UDP link to the laptop (protocol: docs/LAPTOP_AI.md)
#define WIFI_AP_SSID      "TEAM25-CAR"
#define WIFI_AP_PASSWORD  "voicecar25"                  // WPA2, at least 8 chars
constexpr uint16_t NET_UDP_PORT          = 4210;
constexpr uint32_t NET_RX_TIMEOUT_MS     = 50;          // recvfrom() wakes up at least this often
constexpr uint32_t NET_LINK_TIMEOUT_MS   = 1000;        // no packet for this long = link lost (laptop pings every 200 ms)
constexpr uint32_t NET_STATUS_PERIOD_MS  = 500;
constexpr bool     LINK_LOSS_STOPS_CAR   = true;        // stop if the link drops while moving (team to confirm)

// RTOS tasks: priority (higher = more urgent), stack in words, core.
// Reasons in docs/RTOS_DESIGN.md section 3.
constexpr unsigned CORE_CONTROL = 0;
constexpr unsigned CORE_NET     = 1;

constexpr unsigned PRIO_NET     = 5;   // commands incl. "stop" come in here
constexpr unsigned PRIO_GAME    = 4;   // state machine + drivers (split into drive/feedback/input in phase 3)
constexpr unsigned PRIO_CONSOLE = 1;   // USB debug console

constexpr uint32_t STACK_NET     = 1024;
constexpr uint32_t STACK_GAME    = 768;
constexpr uint32_t STACK_CONSOLE = 768;

constexpr uint32_t GAME_TICK_MS = 5;   // game task wakes at least this often (button, turn timer)

#endif
