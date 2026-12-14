#ifndef SERVO_H
#define SERVO_H

#include "pins.h"

// SG90 servo, 50 Hz pwm (1 tick = 1 us). The 2 s reward hold is timed by feedback_task.
class Servo {
public:
    explicit Servo(unsigned pin = PIN_SERVO);

    void init();                 // goes to SERVO_REST_ANGLE
    void set_angle(float deg);   // 0..180

private:
    unsigned pin_;
};

#endif
