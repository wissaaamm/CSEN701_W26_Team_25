#ifndef MOTOR_L298N_H
#define MOTOR_L298N_H

#include <cstdint>
#include "pins.h"

// L298N: left motors on A, right motors on B. Speed -100..100, negative = backwards.
// Owned by drive_task; emergency_stop() may also be called from the limit-switch interrupt.
class MotorL298N {
public:
    MotorL298N(unsigned ena = PIN_MOTOR_ENA, unsigned in1 = PIN_MOTOR_IN1, unsigned in2 = PIN_MOTOR_IN2,
               unsigned enb = PIN_MOTOR_ENB, unsigned in3 = PIN_MOTOR_IN3, unsigned in4 = PIN_MOTOR_IN4);

    void init();

    void set(int left_pct, int right_pct);   // ignored while emergency-stopped
    void stop();                             // 0 pwm

    // limit switch: stop and ignore set() until released. Interrupt-safe (register writes only).
    void emergency_stop();
    void release_emergency_stop() { locked_ = false; }
    bool is_emergency_stopped() const { return locked_; }

private:
    struct Side {
        unsigned en;
        unsigned in_a;
        unsigned in_b;
        bool     invert;
    };
    void drive(const Side &s, int pct);
    static uint16_t pct_to_level(int magnitude_pct);

    Side left_;
    Side right_;
    // the only flag shared with an interrupt: the ISR only sets it,
    // drive_task only clears it (on a reset from the supervisor)
    volatile bool locked_ = false;
};

#endif
