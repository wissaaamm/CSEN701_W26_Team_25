#include "car_state_machine.h"

#include <cstdio>

#include "pico/stdlib.h"

#include "config.h"
#include "kws_config.h"

const char *game_state_name(CarStateMachine::State s) {
    switch (s) {
        case CarStateMachine::State::INERT:   return "INERT";
        case CarStateMachine::State::LISTEN:  return "LISTEN";
        case CarStateMachine::State::IDLE:    return "IDLE";
        case CarStateMachine::State::FORWARD: return "FORWARD";
        case CarStateMachine::State::TURNING: return "TURNING";
        case CarStateMachine::State::WON:     return "WON";
    }
    return "?";
}

CarStateMachine::CarStateMachine(MotorL298N &motors, RgbLed &led, Buzzer &buzzer,
                                 Servo &servo, Button &button, LimitSwitch &limit)
    : motors_(motors), led_(led), buzzer_(buzzer), servo_(servo),
      button_(button), limit_(limit) {}

void CarStateMachine::begin() {
    reset();
}

void CarStateMachine::enter(State s) {
    printf("game: %s -> %s\n", game_state_name(state_), game_state_name(s));
    state_ = s;
    kws_set_moving(s == State::FORWARD || s == State::TURNING);
}

void CarStateMachine::reset() {
    motors_.stop();
    motors_.release_emergency_stop();
    limit_.clear();
    buzzer_.cancel();
    servo_.set_angle(SERVO_REST_ANGLE);
    led_.off();
    kws_flush();
    enter(State::INERT);
}

void CarStateMachine::start_turn(VoiceCmd dir) {
    // inside wheels slow, outside fast
    if (dir == VoiceCmd::LEFT) {
        motors_.set(MOTOR_TURN_SLOW_PCT, MOTOR_TURN_FAST_PCT);
    } else {
        motors_.set(MOTOR_TURN_FAST_PCT, MOTOR_TURN_SLOW_PCT);
    }
    deadline_ = make_timeout_time_ms(T_TURN_MS);
    enter(State::TURNING);
}

void CarStateMachine::on_voice(VoiceCmd cmd) {
    switch (state_) {
        case State::INERT:
        case State::WON:
            break;

        case State::LISTEN:
            // only go car counts here, timeout is in tick()
            if (cmd == VoiceCmd::GO_CAR) {
                led_.set(rgb::GREEN);
                enter(State::IDLE);
            } else {
                printf("game: ignored %s while waiting for go car\n", voice_cmd_name(cmd));
            }
            break;

        case State::IDLE:
        case State::FORWARD:
        case State::TURNING:
            if (cmd == VoiceCmd::STOP) {
                motors_.stop();
                if (state_ != State::IDLE) enter(State::IDLE);
            } else if (state_ != State::IDLE) {
                // only stop works while moving
                printf("game: ignored %s while moving\n", voice_cmd_name(cmd));
            } else if (cmd == VoiceCmd::FORWARD) {
                motors_.set(MOTOR_FORWARD_PCT, MOTOR_FORWARD_PCT);
                if (state_ != State::FORWARD) enter(State::FORWARD);
            } else if (cmd == VoiceCmd::LEFT || cmd == VoiceCmd::RIGHT) {
                start_turn(cmd);
            }
            break;
    }
}

void CarStateMachine::tick() {
    // button starts listening, or resets
    if (button_.was_pressed()) {
        if (state_ == State::INERT) {
            kws_flush();
            led_.set(rgb::YELLOW);
            deadline_ = make_timeout_time_ms(GAME_ACTIVATION_TIMEOUT_MS);
            enter(State::LISTEN);
        } else {
            reset();
        }
    }

    // limit switch (motors already stopped in the interrupt)
    if (limit_.triggered()) {
        limit_.clear();
        if (state_ == State::IDLE || state_ == State::FORWARD || state_ == State::TURNING) {
            motors_.stop();
            led_.set(rgb::BLUE);
            servo_.set_angle(SERVO_RELEASE_ANGLE);
            enter(State::WON);
        } else if (state_ != State::WON) {
            motors_.release_emergency_stop();   // not driving, ignore
        }
    }

    KwsEvent ev;
    while (kws_get(ev)) {
        printf("game: heard %s (%u%%)\n", voice_cmd_name(ev.cmd), ev.score_pct);
        on_voice(ev.cmd);
    }

    // timers
    if (state_ == State::LISTEN && time_reached(deadline_)) {
        printf("game: no \"go car\" in time\n");
        buzzer_.error_pattern();
        led_.off();
        enter(State::INERT);
    } else if (state_ == State::TURNING && time_reached(deadline_)) {
        motors_.stop();
        enter(State::IDLE);
    }
}
