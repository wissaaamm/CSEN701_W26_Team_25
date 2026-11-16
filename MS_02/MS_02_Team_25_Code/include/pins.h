// Pin map for the car (Pico W). Change pins here only.
// Don't use GP23/24/25/29, they belong to the wifi chip.
#ifndef PINS_H
#define PINS_H

// L298N
constexpr unsigned PIN_MOTOR_ENA = 2;   // pwm 1A
constexpr unsigned PIN_MOTOR_ENB = 3;   // pwm 1B
constexpr unsigned PIN_MOTOR_IN1 = 4;
constexpr unsigned PIN_MOTOR_IN2 = 5;
constexpr unsigned PIN_MOTOR_IN3 = 6;
constexpr unsigned PIN_MOTOR_IN4 = 7;

// optional LCD (i2c0)
constexpr unsigned PIN_LCD_SDA = 8;
constexpr unsigned PIN_LCD_SCL = 9;

// RGB LED
constexpr unsigned PIN_RGB_R = 10;      // pwm 5A
constexpr unsigned PIN_RGB_G = 11;      // pwm 5B
constexpr unsigned PIN_RGB_B = 12;      // pwm 6A

constexpr unsigned PIN_BUTTON       = 14;
constexpr unsigned PIN_LIMIT_SWITCH = 15;

constexpr unsigned PIN_SERVO  = 16;     // pwm 0A
constexpr unsigned PIN_BUZZER = 22;     // pwm 3A (only used if passive)

// MAX9814
constexpr unsigned PIN_MIC_ADC     = 26;
constexpr unsigned MIC_ADC_CHANNEL = 0;

#endif
