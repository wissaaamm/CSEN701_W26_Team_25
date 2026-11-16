/**
 * @file motor_l298n.h
 * @brief 4 TT gear motors driven as two sides through an L298N dual H-bridge.
 *
 *   Channel A (ENA, IN1, IN2) -> OUT1/OUT2 -> both LEFT motors in parallel
 *   Channel B (ENB, IN3, IN4) -> OUT3/OUT4 -> both RIGHT motors in parallel
 *
 * Speed is a signed percentage, -100..100. The sign gives the direction
 * (+ = forward) and the magnitude is the PWM duty on ENA/ENB. Any non-zero
 * request is mapped onto MOTOR_MIN_DUTY_PCT..100 % so the motors never sit
 * stalled and humming. Remove the ENA/ENB jumpers on the module!
 *
 * stop() is ISR-safe, so it can be called from the limit-switch callback.
 */
#ifndef MOTOR_L298N_H
#define MOTOR_L298N_H

#include <cstdint>
#include "pins.h"

class MotorL298N {
public:
    MotorL298N(unsigned ena = PIN_MOTOR_ENA, unsigned in1 = PIN_MOTOR_IN1, unsigned in2 = PIN_MOTOR_IN2,
               unsigned enb = PIN_MOTOR_ENB, unsigned in3 = PIN_MOTOR_IN3, unsigned in4 = PIN_MOTOR_IN4);

    /// Configure the direction pins and the PWM (MOTOR_PWM_FREQ_HZ). Motors start stopped.
    void init();

    /// Set both sides at once. -100..100 %, + = forward, 0 = off.
    void set(int left_pct, int right_pct);
    void set_left(int pct);
    void set_right(int pct);

    /// Spec "Stop": 0 PWM on both sides (motors coast to a stop). ISR-safe.
    void stop();

    /// Active brake: both terminals of each motor tied together at full enable.
    /// Stops faster than stop(). Leave it with stop() or a new set().
    void brake();

    /// Last requested speeds (before the MIN_DUTY mapping).
    int left() const { return left_pct_; }
    int right() const { return right_pct_; }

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
    volatile int left_pct_ = 0;
    volatile int right_pct_ = 0;
};

#endif // MOTOR_L298N_H
