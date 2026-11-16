/**
 * @file servo.h
 * @brief SG90 / MG90S hobby servo on a 50 Hz PWM signal.
 *
 * The PWM counter ticks at 1 MHz, so the compare level is the pulse width in
 * microseconds (period = 20000 us). The angle maps linearly from 0..180 deg
 * onto SERVO_MIN_PULSE_US..SERVO_MAX_PULSE_US (config.h, calibrate on the real servo).
 *
 * Power the servo from the 5 V rail, NOT the Pico 3V3 pin. Only the signal
 * wire goes to the Pico, and the grounds must be shared.
 */
#ifndef SERVO_H
#define SERVO_H

#include <cstdint>
#include "pico/time.h"
#include "pins.h"

class Servo {
public:
    explicit Servo(unsigned pin = PIN_SERVO);

    /// Start the 50 Hz PWM and move to SERVO_REST_ANGLE.
    void init();

    /// Move to @p deg (clamped to 0..180).
    void set_angle(float deg);

    /// Set the raw pulse width in us (clamped to the configured min..max).
    /// Use this while calibrating the end points.
    void set_pulse_us(uint32_t us);

    /// Stop sending pulses: the servo goes limp (saves power, stops jitter).
    /// Any set_angle()/set_pulse_us() call turns the pulses back on.
    void disable();

    float    angle() const { return angle_; }
    uint32_t pulse_us() const { return pulse_us_; }

    /// Spec reward move: go to SERVO_RELEASE_ANGLE, hold SERVO_RELEASE_HOLD_MS,
    /// return to SERVO_REST_ANGLE. Blocks for the whole move.
    void release_reward_blocking();

    /// Same move but non-blocking: returns at once, a timer brings the servo back.
    /// @return false if the timer could not be scheduled (servo stays at release).
    bool release_reward();

    /// true while a non-blocking release_reward() is still holding.
    bool is_busy() const { return busy_; }

private:
    static int64_t return_callback(alarm_id_t id, void *user_data);

    unsigned pin_;
    float    angle_ = 0.0f;
    uint32_t pulse_us_ = 0;
    volatile bool       busy_ = false;
    volatile alarm_id_t alarm_id_ = 0;
};

#endif // SERVO_H
