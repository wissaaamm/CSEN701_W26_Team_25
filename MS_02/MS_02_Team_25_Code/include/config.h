/**
 * @file config.h
 * @brief All tunable values (timings, frequencies, hardware variants).
 *
 * Drivers read their settings from here; nothing tunable is hard-coded in a
 * driver. Values for drivers that are not written yet will be added as each
 * driver is implemented.
 */
#ifndef CONFIG_H
#define CONFIG_H

#include <cstdint>

// ---- RGB LED ---------------------------------------------------------------
/// Set to true if the LED turns out to be common-ANODE (common pin to 3V3).
/// Default is common-cathode (common pin to GND).
constexpr bool     RGB_LED_COMMON_ANODE = false;
/// PWM frequency for the LED channels (Hz). High enough that no flicker shows
/// on camera.
constexpr uint32_t RGB_PWM_FREQ_HZ = 5000;

// ---- Buzzer ----------------------------------------------------------------
/// true  = ACTIVE buzzer (beeps by itself when given DC; just switch it on/off)
/// false = PASSIVE buzzer (needs a square wave; the driver generates a PWM tone)
constexpr bool     BUZZER_IS_ACTIVE = true;
/// Tone used by on()/beep() when the buzzer is passive (Hz).
constexpr uint32_t BUZZER_DEFAULT_TONE_HZ = 2000;
/// Spec: wrong activation phrase -> 3 short error beeps.
constexpr uint32_t BUZZER_ERROR_BEEPS  = 3;
constexpr uint32_t BUZZER_ERROR_ON_MS  = 100;
constexpr uint32_t BUZZER_ERROR_OFF_MS = 100;

// ---- Start button ----------------------------------------------------------
/// The input must stay stable this long before a press/release is accepted.
constexpr uint32_t BUTTON_DEBOUNCE_MS = 30;

// ---- Limit switch (win) ------------------------------------------------------
/// A press is accepted only if the line was quiet (no edges) for this long
/// before it. Rejects contact bounce and chatter on release.
constexpr uint32_t LIMIT_SWITCH_DEBOUNCE_MS = 50;

// ---- Servo (SG90) ------------------------------------------------------------
constexpr uint32_t SERVO_PWM_FREQ_HZ = 50;
/// Pulse width at 0 deg and 180 deg. 500..2500 us is the usual SG90 range;
/// CALIBRATE on our servo (if it buzzes/strains at an end, narrow the range).
constexpr uint32_t SERVO_MIN_PULSE_US = 500;
constexpr uint32_t SERVO_MAX_PULSE_US = 2500;
/// Reward mechanism: rest position, release position, and hold time (spec: 90 deg for 2 s).
constexpr float    SERVO_REST_ANGLE      = 0.0f;
constexpr float    SERVO_RELEASE_ANGLE   = 90.0f;
constexpr uint32_t SERVO_RELEASE_HOLD_MS = 2000;

// ---- Motors (L298N + 4x TT motors) -------------------------------------------
constexpr uint32_t MOTOR_PWM_FREQ_HZ = 1000;
/// TT motors stall below roughly 40..50 % duty. Any non-zero speed request is
/// mapped onto MOTOR_MIN_DUTY_PCT..100 % so "1 %" still turns the wheels.
/// CALIBRATE: lower it until the wheels just stop turning on the ground, then add ~5.
constexpr int      MOTOR_MIN_DUTY_PCT = 45;
/// Flip these if a side spins backwards on "forward" (instead of rewiring).
constexpr bool     MOTOR_LEFT_INVERT  = false;
constexpr bool     MOTOR_RIGHT_INVERT = false;

/// Drive speeds (percent, before the MIN_DUTY mapping). CALIBRATE on the maze floor.
constexpr int      MOTOR_FORWARD_PCT   = 70;   // spec "Forward"
constexpr int      MOTOR_TURN_FAST_PCT = 100;  // spec: outer side at full speed
constexpr int      MOTOR_TURN_SLOW_PCT = 30;   // spec: inner side at "reduced" speed (> 0)
/// Open-loop time for a 90 deg turn (no encoders). PLACEHOLDER: calibrate on
/// the real car and re-check as the battery drains.
constexpr uint32_t T_TURN_MS = 600;

#endif // CONFIG_H
