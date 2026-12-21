// The game logic (the Stateflow chart, MS_03_Team_25_Diagram.slx), event-driven.
// Runs inside supervisor_task: it gets one SysEvent at a time and answers through
// CarOutputs (queues to the drive/feedback tasks, the activation timer, the laptop).
// It never blocks and never touches hardware, so it can also be tested on a PC.
//
//   INERT  --button-->  LISTEN  --"go car"-->  IDLE  --forward-->  FORWARD --stop--> IDLE
//                         |  wrong word: 3 beeps, keep listening    --left/right--> TURNING --90 deg done / stop--> IDLE
//                         |  5 s timeout: 3 beeps --> INERT         limit switch while driving --> WON (LED blue, reward)
//   button in any other state --> reset --> INERT
//   IDLE + MOVE (camera autopilot) --> short timed motor run, stays IDLE
#ifndef CAR_STATE_MACHINE_H
#define CAR_STATE_MACHINE_H

#include <cstdint>

#include "events.h"
#include "rgb_led.h"

enum class CarState : uint8_t { INERT, LISTEN, IDLE, FORWARD, TURNING, WON };

const char *car_state_name(CarState s);

// what the state machine can make happen
class CarOutputs {
public:
    virtual ~CarOutputs() = default;
    virtual void drive(DriveOp op, uint32_t turn_id = 0) = 0;
    virtual void led(RgbColor c) = 0;
    virtual void error_beeps() = 0;          // 3 short beeps
    virtual void release_reward() = 0;       // servo rest -> release angle (~90 deg turn) for SERVO_RELEASE_HOLD_MS, then back
    virtual void all_off() = 0;              // LED off, buzzer off, servo to rest
    virtual void start_activation_timer(uint32_t generation) = 0;
    virtual void stop_activation_timer() = 0;
    virtual void state_changed(CarState s) = 0;
};

class CarStateMachine {
public:
    explicit CarStateMachine(CarOutputs &out) : out_(out) {}

    void begin();                      // everything off, INERT
    void handle(const SysEvent &ev);
    CarState state() const { return state_; }

private:
    void on_button();
    void on_voice(VoiceCmd cmd, uint8_t score);
    void on_limit();
    void start_listening();
    void start_turn(VoiceCmd dir);
    void reset();
    void enter(CarState s);
    bool moving() const { return state_ == CarState::FORWARD || state_ == CarState::TURNING; }
    bool driving() const { return state_ == CarState::IDLE || moving(); }

    CarOutputs &out_;
    CarState    state_ = CarState::INERT;
    uint32_t    listen_gen_ = 0;   // drops a timeout that belongs to an older listen window
    uint32_t    turn_id_ = 0;      // drops a TURN_DONE that belongs to an older turn
};

#endif
