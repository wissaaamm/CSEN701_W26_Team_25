/**
 * @file pins.h
 * @brief Single source of truth for every GPIO used on the car (Pico W).
 *
 * Never hard-code a pin number anywhere else. If you rewire something, change
 * it here and re-check PWM slice/channel conflicts:
 *     slice = (gpio >> 1) & 7, channel = gpio & 1 (A = 0, B = 1)
 *
 * Reserved on the Pico W (do NOT use): GPIO23, 24, 25, 29 (CYW43 wireless chip).
 */
#ifndef PINS_H
#define PINS_H

// ---- L298N motor driver --------------------------------------------------
constexpr unsigned PIN_MOTOR_ENA = 2;   // left motors speed  (PWM slice 1A)
constexpr unsigned PIN_MOTOR_ENB = 3;   // right motors speed (PWM slice 1B)
constexpr unsigned PIN_MOTOR_IN1 = 4;   // left direction
constexpr unsigned PIN_MOTOR_IN2 = 5;   // left direction
constexpr unsigned PIN_MOTOR_IN3 = 6;   // right direction
constexpr unsigned PIN_MOTOR_IN4 = 7;   // right direction

// ---- Optional 16x2 I2C LCD (i2c0) ----------------------------------------
constexpr unsigned PIN_LCD_SDA = 8;
constexpr unsigned PIN_LCD_SCL = 9;

// ---- RGB LED ---------------------------------------------------------------
constexpr unsigned PIN_RGB_R = 10;      // PWM slice 5A
constexpr unsigned PIN_RGB_G = 11;      // PWM slice 5B
constexpr unsigned PIN_RGB_B = 12;      // PWM slice 6A

// ---- Inputs ----------------------------------------------------------------
constexpr unsigned PIN_BUTTON       = 14;  // start button, pull-up, active LOW
constexpr unsigned PIN_LIMIT_SWITCH = 15;  // win switch, pull-up, active LOW

// ---- Servo -----------------------------------------------------------------
constexpr unsigned PIN_SERVO = 16;      // PWM slice 0A, 50 Hz

// ---- Buzzer ----------------------------------------------------------------
constexpr unsigned PIN_BUZZER = 22;     // PWM slice 3A (used only if passive)

// ---- Microphone (MAX9814) --------------------------------------------------
constexpr unsigned PIN_MIC_ADC     = 26; // GP26
constexpr unsigned MIC_ADC_CHANNEL = 0;  // ADC0

#endif // PINS_H
