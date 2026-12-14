#ifndef BUZZER_H
#define BUZZER_H

#include "pins.h"

// active buzzer: pin high = sound. Beep patterns are timed by feedback_task.
class Buzzer {
public:
    explicit Buzzer(unsigned pin = PIN_BUZZER);

    void init();
    void on();
    void off();

private:
    unsigned pin_;
};

#endif
