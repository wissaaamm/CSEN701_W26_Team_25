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

#endif
