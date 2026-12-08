// car state machine, runs on core 0
// INERT -> button -> LISTEN -> go car -> IDLE -> forward/left/right -> limit switch -> WON
// button again resets to INERT
#ifndef CAR_STATE_MACHINE_H
#define CAR_STATE_MACHINE_H

#include <cstdint>

#include "pico/time.h"

#include "button.h"
#include "buzzer.h"
#include "limit_switch.h"
#include "motor_l298n.h"
#include "rgb_led.h"
#include "servo.h"
#include "voice_cmd.h"

class CarStateMachine {
public:
    enum class State : uint8_t { INERT, LISTEN, IDLE, FORWARD, TURNING, WON };

    CarStateMachine(MotorL298N &motors, RgbLed &led, Buzzer &buzzer, Servo &servo,
                    Button &button, LimitSwitch &limit);

    void begin();
    void tick();                       // call every loop: button, limit switch, timers
    void on_voice(const VoiceEvent &ev);   // a command from the laptop
    State state() const { return state_; }

private:
    void enter(State s);
    void reset();
    void start_turn(VoiceCmd dir);

    MotorL298N  &motors_;
    RgbLed      &led_;
    Buzzer      &buzzer_;
    Servo       &servo_;
    Button      &button_;
    LimitSwitch &limit_;

    State          state_ = State::INERT;
    absolute_time_t deadline_ = nil_time;   // for listen timeout and turn time
};

const char *game_state_name(CarStateMachine::State s);

#endif
