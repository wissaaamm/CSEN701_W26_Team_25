#include "car_state_machine.h"

#include "config.h"
#include "log.h"

const char *car_state_name(CarState s) {
    switch (s) {
        case CarState::INERT:   return "INERT";
        case CarState::LISTEN:  return "LISTEN";
        case CarState::IDLE:    return "IDLE";
        case CarState::FORWARD: return "FORWARD";
        case CarState::TURNING: return "TURNING";
        case CarState::WON:     return "WON";
    }
    return "?";
}

void CarStateMachine::begin() {
    reset();
    out_.state_changed(state_);   // tell the laptop even though we were already INERT
}

void CarStateMachine::enter(CarState s) {
    if (s == state_) return;
    log_printf("game: %s -> %s\n", car_state_name(state_), car_state_name(s));
    state_ = s;
    out_.state_changed(s);
}

void CarStateMachine::reset() {
    out_.stop_activation_timer();
    out_.drive(DriveOp::RESET);   // motors 0 and clear a limit-switch lock
    out_.all_off();
    enter(CarState::INERT);
}

void CarStateMachine::start_listening() {
    ++listen_gen_;
    out_.drive(DriveOp::RESET);
    out_.led(rgb::YELLOW);
    out_.start_activation_timer(listen_gen_);
    enter(CarState::LISTEN);
}

void CarStateMachine::start_turn(VoiceCmd dir) {
    ++turn_id_;
    out_.drive(dir == VoiceCmd::LEFT ? DriveOp::LEFT : DriveOp::RIGHT, turn_id_);
    enter(CarState::TURNING);
}

void CarStateMachine::handle(const SysEvent &ev) {
    switch (ev.type) {
        case EvType::BUTTON:
            on_button();
            break;

        case EvType::VOICE:
            on_voice(ev.cmd, ev.score);
            break;

        case EvType::LIMIT:
            on_limit();
            break;

        case EvType::TURN_DONE:
            if (state_ == CarState::TURNING && ev.arg == turn_id_) enter(CarState::IDLE);
            break;

        case EvType::ACTIVATION_TIMEOUT:
            if (state_ == CarState::LISTEN && ev.arg == listen_gen_) {
                log_printf("game: no \"go car\" in time\n");
                out_.error_beeps();
                out_.led(rgb::OFF);
                enter(CarState::INERT);
            }
            break;

        case EvType::LINK_LOST:
            log_printf("game: laptop link lost\n");
            if (LINK_LOSS_STOPS_CAR && moving()) {
                out_.drive(DriveOp::STOP);   // "stop" could not reach us any more
                enter(CarState::IDLE);
            }
            break;

        case EvType::LINK_OK:
            log_printf("game: laptop link ok\n");
            break;

        case EvType::MOVE:
            // camera autopilot steering. Only from a stopped car (IDLE), so it never
            // fights a voice command; each run stops by itself after MOVE_MAX_MS at most.
            // The state stays IDLE: "stop", the button and the limit switch work as usual.
            if (state_ == CarState::IDLE) out_.drive(DriveOp::MOVE, ev.arg);
            break;
    }
}

void CarStateMachine::on_button() {
    if (state_ == CarState::INERT) {
        start_listening();
    } else {
        log_printf("game: button -> reset\n");
        reset();
    }
}

void CarStateMachine::on_voice(VoiceCmd cmd, uint8_t score) {
    log_printf("game: heard %s (%u%%) in %s\n", voice_cmd_name(cmd), score, car_state_name(state_));
    switch (state_) {
        case CarState::INERT:
        case CarState::WON:
            break;   // press the button first / game over

        case CarState::LISTEN:
            if (cmd == VoiceCmd::GO_CAR) {
                out_.stop_activation_timer();
                out_.led(rgb::GREEN);
                enter(CarState::IDLE);
            } else {
                // wrong phrase: 3 beeps, and a fresh window to try again
                log_printf("game: wrong phrase, waiting for \"go car\"\n");
                out_.error_beeps();
                ++listen_gen_;
                out_.start_activation_timer(listen_gen_);
            }
            break;

        case CarState::IDLE:
            if (cmd == VoiceCmd::FORWARD) {
                out_.drive(DriveOp::FORWARD);
                enter(CarState::FORWARD);
            } else if (cmd == VoiceCmd::LEFT || cmd == VoiceCmd::RIGHT) {
                start_turn(cmd);
            } else if (cmd == VoiceCmd::STOP) {
                out_.drive(DriveOp::STOP);   // already stopped; harmless
            }
            break;

        case CarState::FORWARD:
        case CarState::TURNING:
            if (cmd == VoiceCmd::STOP) {
                out_.drive(DriveOp::STOP);
                enter(CarState::IDLE);
            } else {
                // spec: a command runs until "stop", then the next command
                log_printf("game: ignored %s, say stop first\n", voice_cmd_name(cmd));
            }
            break;
    }
}

void CarStateMachine::on_limit() {
    if (driving()) {
        // motors were already cut in the interrupt; make drive_task agree
        out_.drive(DriveOp::STOP);
        out_.led(rgb::BLUE);
        out_.release_reward();
        enter(CarState::WON);
    } else if (state_ != CarState::WON) {
        log_printf("game: limit switch ignored (not driving)\n");
        out_.drive(DriveOp::RESET);   // undo the interrupt's motor lock
    }
}
