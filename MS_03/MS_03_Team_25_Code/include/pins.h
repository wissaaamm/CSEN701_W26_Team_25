// Pin map for the car (Pico W). Change pins here only.
// Don't use GP23/24/25/29, they belong to the wifi chip.
#ifndef PINS_H
#define PINS_H

// L298N
constexpr unsigned PIN_MOTOR_ENA = 3;   // pwm 1B, left motors
constexpr unsigned PIN_MOTOR_ENB = 2;   // pwm 1A, right motors
constexpr unsigned PIN_MOTOR_IN1 = 6;
constexpr unsigned PIN_MOTOR_IN2 = 7;
constexpr unsigned PIN_MOTOR_IN3 = 4;
constexpr unsigned PIN_MOTOR_IN4 = 5;

// RGB LED
constexpr unsigned PIN_RGB_R = 11;      // pwm 5B
constexpr unsigned PIN_RGB_G = 12;      // pwm 6A
constexpr unsigned PIN_RGB_B = 13;      // pwm 6B

constexpr unsigned PIN_BUTTON       = 14;
constexpr unsigned PIN_LIMIT_SWITCH = 27;   // ADC pin, used as plain digital input

constexpr unsigned PIN_SERVO  = 21;     // pwm 2B (2A = GP20 must stay off pwm: 50 Hz slice)
constexpr unsigned PIN_BUZZER = 15;     // active buzzer, digital

#endif
