#ifndef SERVO_H
#define SERVO_H

#include <cstdint>
#include "pico/time.h"
#include "pins.h"

// SG90 on 50 Hz pwm. Counter runs at 1 MHz so the level is the pulse in us.
class Servo {
public:
    explicit Servo(unsigned pin = PIN_SERVO);

    void init();                     // goes to SERVO_REST_ANGLE
    void set_angle(float deg);       // 0..180
    void set_pulse_us(uint32_t us);  // for calibrating the end points
    void disable();                  // no pulses, servo goes limp

    float    angle() const { return angle_; }
    uint32_t pulse_us() const { return pulse_us_; }

    // reward: go to 90, wait 2 s, come back
    void release_reward_blocking();
    bool release_reward();           // same thing but uses a timer
    bool is_busy() const { return busy_; }

private:
    static int64_t return_callback(alarm_id_t id, void *user_data);

    unsigned pin_;
    float    angle_ = 0.0f;
    uint32_t pulse_us_ = 0;
    volatile bool       busy_ = false;
    volatile alarm_id_t alarm_id_ = 0;
};

#endif
