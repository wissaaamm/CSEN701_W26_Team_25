// Voice car game logic (core 0). Never blocks: call tick() from the main loop.
//
//  INERT --button--> LISTEN --"go car"--> IDLE <--> FORWARD
//    ^                  |  wrong word / 5 s: 3 beeps    |  left/right -> TURNING -> IDLE
//    |                  v                               |  stop (any time) -> IDLE
//    +---------------- INERT                            +-- limit switch -> WON (blue + servo)
//  button while running or in WON -> reset to INERT
#ifndef GAME_H
#define GAME_H

#include <cstdint>

#include "pico/time.h"

#include "button.h"
#include "buzzer.h"
#include "kws.h"
#include "limit_switch.h"
#include "motor_l298n.h"
#include "rgb_led.h"
#include "servo.h"

class Game {
public:
    enum class State : uint8_t { INERT, LISTEN, IDLE, FORWARD, TURNING, WON };

    Game(MotorL298N &motors, RgbLed &led, Buzzer &buzzer, Servo &servo,
         Button &button, LimitSwitch &limit);

    void begin();
    void tick();   // reads button, limit switch and voice commands
    State state() const { return state_; }

private:
    void on_voice(VoiceCmd cmd);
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
    absolute_time_t deadline_ = nil_time;   // listen timeout / turn end
};

const char *game_state_name(Game::State s);

#endif
