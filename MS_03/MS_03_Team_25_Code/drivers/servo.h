#ifndef SERVO_H
#define SERVO_H

#include <cstdint>
#include "pico/time.h"
#include "pins.h"

// SG90 servo, 50 Hz pwm (1 tick = 1 us)
class Servo {
public:
    explicit Servo(unsigned pin = PIN_SERVO);

    void init();                     // goes to SERVO_REST_ANGLE
    void set_angle(float deg);       // 0..180
    void set_pulse_us(uint32_t us);  // for calibration
    void disable();                  // servo goes limp

    float    angle() const { return angle_; }
    uint32_t pulse_us() const { return pulse_us_; }

    // go to 90, wait 2 s, go back
    void release_reward_blocking();
    bool release_reward();           // same but non-blocking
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
