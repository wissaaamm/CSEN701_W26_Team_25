// PC unit test for the game logic (app/car_state_machine.cpp): every state,
// transition and edge case, with the RTOS side replaced by a recorder.
// It is not part of the Pico build. Run it from the code folder with any C++17 compiler:
//
//   g++ -std=c++17 -Iapp -Iinclude -Idrivers tests/test_state_machine.cpp app/car_state_machine.cpp app/voice_cmd.cpp -o sm_test && ./sm_test
#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>

#include "car_state_machine.h"

void log_printf(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::printf("    | ");
    std::vprintf(fmt, args);
    va_end(args);
}

namespace {

const char *drive_name(DriveOp op) {
    switch (op) {
        case DriveOp::STOP:    return "STOP";
        case DriveOp::FORWARD: return "FORWARD";
        case DriveOp::LEFT:    return "LEFT";
        case DriveOp::RIGHT:   return "RIGHT";
        case DriveOp::RESET:   return "RESET";
        case DriveOp::MOVE:    return "MOVE";
        case DriveOp::TUNE_FORWARD_PCT: return "TUNE_FORWARD_PCT";
        case DriveOp::TUNE_LEFT_MS:     return "TUNE_LEFT_MS";
        case DriveOp::TUNE_RIGHT_MS:    return "TUNE_RIGHT_MS";
        case DriveOp::TUNE_TURN_MS:     return "TUNE_TURN_MS";
        case DriveOp::TUNE_SHOW:        return "TUNE_SHOW";
    }
    return "?";
}

const char *color_name(RgbColor c) {
    if (c.r == 0 && c.g == 0 && c.b == 0) return "off";
    if (c.r == 0 && c.g > 0 && c.b == 0) return "green";
    if (c.r == 0 && c.g == 0 && c.b > 0) return "blue";
    if (c.r > 0 && c.g > 0 && c.b == 0) return "yellow";
    if (c.r > 0 && c.g == 0 && c.b == 0) return "red";
    return "other";
}

// records every output as text, e.g. "drive LEFT 3", "led green", "timer start 2"
struct Recorder : CarOutputs {
    std::vector<std::string> calls;
    uint32_t last_gen = 0;
    uint32_t last_turn = 0;

    void add(const std::string &s) { calls.push_back(s); }
    void drive(DriveOp op, uint32_t id) override {
        if (op == DriveOp::LEFT || op == DriveOp::RIGHT) {
            last_turn = id;
            add(std::string("drive ") + drive_name(op) + " " + std::to_string(id));
        } else if (op == DriveOp::MOVE) {
            add("drive MOVE " + std::to_string(move_left(id)) + " " + std::to_string(move_right(id)) + " " +
                std::to_string(move_ms(id)));
        } else {
            add(std::string("drive ") + drive_name(op));
        }
    }
    void led(RgbColor c) override { add(std::string("led ") + color_name(c)); }
    void error_beeps() override { add("beeps"); }
    void release_reward() override { add("reward"); }
    void all_off() override { add("all_off"); }
    void start_activation_timer(uint32_t g) override {
        last_gen = g;
        add("timer start " + std::to_string(g));
    }
    void stop_activation_timer() override { add("timer stop"); }
    void state_changed(CarState s) override { add(std::string("state ") + car_state_name(s)); }
};

int failures = 0;
int checks = 0;

void expect(bool ok, const char *what, int line) {
    ++checks;
    if (!ok) {
        ++failures;
        std::printf("  FAIL (line %d): %s\n", line, what);
    }
}
#define EXPECT(cond) expect((cond), #cond, __LINE__)

struct Fixture {
    Recorder        out;
    CarStateMachine sm{out};

    Fixture() { sm.begin(); }

    // send one event and return what it caused
    std::vector<std::string> send(EvType t, VoiceCmd c = VoiceCmd::NONE, uint32_t arg = 0) {
        out.calls.clear();
        sm.handle(SysEvent{t, c, 90, arg});
        return out.calls;
    }
    std::vector<std::string> say(VoiceCmd c) { return send(EvType::VOICE, c); }

    void to_idle() {   // button + go car
        send(EvType::BUTTON);
        say(VoiceCmd::GO_CAR);
    }
};

bool has(const std::vector<std::string> &v, const std::string &s) {
    for (const auto &x : v)
        if (x == s) return true;
    return false;
}

bool drives(const std::vector<std::string> &v) {
    for (const auto &x : v)
        if (x.rfind("drive FORWARD", 0) == 0 || x.rfind("drive LEFT", 0) == 0 || x.rfind("drive RIGHT", 0) == 0 ||
            x.rfind("drive MOVE", 0) == 0)
            return true;
    return false;
}

void test(const char *name) { std::printf("\n[%s]\n", name); }

}  // namespace

int main() {
    {
        test("boot: everything off, INERT published");
        Recorder out;
        CarStateMachine sm(out);
        sm.begin();
        EXPECT(sm.state() == CarState::INERT);
        EXPECT(has(out.calls, "drive RESET"));
        EXPECT(has(out.calls, "all_off"));
        EXPECT(has(out.calls, "state INERT"));
    }
    {
        test("INERT: voice is ignored until the button is pressed");
        Fixture f;
        for (VoiceCmd c : {VoiceCmd::GO_CAR, VoiceCmd::FORWARD, VoiceCmd::LEFT, VoiceCmd::STOP}) {
            auto r = f.say(c);
            EXPECT(f.sm.state() == CarState::INERT);
            EXPECT(!drives(r));
        }
    }
    {
        test("activation: button -> LISTEN (yellow, 5 s timer), go car -> IDLE (green)");
        Fixture f;
        auto r = f.send(EvType::BUTTON);
        EXPECT(f.sm.state() == CarState::LISTEN);
        EXPECT(has(r, "led yellow"));
        EXPECT(has(r, "timer start 1"));
        r = f.say(VoiceCmd::GO_CAR);
        EXPECT(f.sm.state() == CarState::IDLE);
        EXPECT(has(r, "led green"));
        EXPECT(has(r, "timer stop"));
        EXPECT(!has(r, "beeps"));
    }
    {
        test("activation: wrong phrase -> 3 beeps, keep listening with a fresh window");
        Fixture f;
        f.send(EvType::BUTTON);
        for (VoiceCmd c : {VoiceCmd::FORWARD, VoiceCmd::LEFT, VoiceCmd::RIGHT, VoiceCmd::STOP, VoiceCmd::UNKNOWN}) {
            const uint32_t before = f.out.last_gen;
            auto r = f.say(c);
            EXPECT(has(r, "beeps"));
            EXPECT(f.sm.state() == CarState::LISTEN);
            EXPECT(f.out.last_gen == before + 1);
            EXPECT(!drives(r));
        }
        f.say(VoiceCmd::GO_CAR);
        EXPECT(f.sm.state() == CarState::IDLE);
    }
    {
        test("activation: timeout -> 3 beeps, LED off, INERT; a stale timeout is ignored");
        Fixture f;
        f.send(EvType::BUTTON);                       // window 1
        const uint32_t old_gen = f.out.last_gen;
        f.say(VoiceCmd::UNKNOWN);                     // window 2
        auto r = f.send(EvType::ACTIVATION_TIMEOUT, VoiceCmd::NONE, old_gen);
        EXPECT(f.sm.state() == CarState::LISTEN);     // window 1's timeout is stale
        EXPECT(r.empty());
        r = f.send(EvType::ACTIVATION_TIMEOUT, VoiceCmd::NONE, f.out.last_gen);
        EXPECT(f.sm.state() == CarState::INERT);
        EXPECT(has(r, "beeps"));
        EXPECT(has(r, "led off"));
        r = f.send(EvType::ACTIVATION_TIMEOUT, VoiceCmd::NONE, f.out.last_gen);   // duplicate
        EXPECT(r.empty());
    }
    {
        test("activation: timeout that arrives after go car is ignored");
        Fixture f;
        f.send(EvType::BUTTON);
        f.say(VoiceCmd::GO_CAR);
        auto r = f.send(EvType::ACTIVATION_TIMEOUT, VoiceCmd::NONE, f.out.last_gen);
        EXPECT(f.sm.state() == CarState::IDLE);
        EXPECT(!has(r, "beeps"));
    }
    {
        test("forward runs until stop; other words are ignored while moving");
        Fixture f;
        f.to_idle();
        auto r = f.say(VoiceCmd::FORWARD);
        EXPECT(f.sm.state() == CarState::FORWARD);
        EXPECT(has(r, "drive FORWARD"));
        for (VoiceCmd c : {VoiceCmd::LEFT, VoiceCmd::RIGHT, VoiceCmd::FORWARD, VoiceCmd::GO_CAR, VoiceCmd::UNKNOWN}) {
            r = f.say(c);
            EXPECT(f.sm.state() == CarState::FORWARD);
            EXPECT(r.empty());
        }
        r = f.say(VoiceCmd::STOP);
        EXPECT(f.sm.state() == CarState::IDLE);
        EXPECT(has(r, "drive STOP"));
    }
    {
        test("left/right: 90 deg turn, back to IDLE when drive_task reports it done");
        Fixture f;
        f.to_idle();
        auto r = f.say(VoiceCmd::LEFT);
        EXPECT(f.sm.state() == CarState::TURNING);
        const uint32_t id = f.out.last_turn;
        EXPECT(has(r, "drive LEFT " + std::to_string(id)));
        r = f.send(EvType::TURN_DONE, VoiceCmd::NONE, id + 7);   // not this turn
        EXPECT(f.sm.state() == CarState::TURNING);
        r = f.send(EvType::TURN_DONE, VoiceCmd::NONE, id);
        EXPECT(f.sm.state() == CarState::IDLE);
        r = f.say(VoiceCmd::RIGHT);
        EXPECT(f.sm.state() == CarState::TURNING);
        EXPECT(f.out.last_turn == id + 1);
        EXPECT(has(r, "drive RIGHT " + std::to_string(id + 1)));
        r = f.say(VoiceCmd::FORWARD);                            // ignored mid-turn
        EXPECT(r.empty());
        f.send(EvType::TURN_DONE, VoiceCmd::NONE, f.out.last_turn);
        EXPECT(f.sm.state() == CarState::IDLE);
    }
    {
        test("stop in the middle of a turn; the late TURN_DONE is ignored");
        Fixture f;
        f.to_idle();
        f.say(VoiceCmd::RIGHT);
        const uint32_t id = f.out.last_turn;
        auto r = f.say(VoiceCmd::STOP);
        EXPECT(f.sm.state() == CarState::IDLE);
        EXPECT(has(r, "drive STOP"));
        f.say(VoiceCmd::FORWARD);
        r = f.send(EvType::TURN_DONE, VoiceCmd::NONE, id);       // the old turn
        EXPECT(f.sm.state() == CarState::FORWARD);
        EXPECT(r.empty());
    }
    {
        test("IDLE: stop / go car / unknown do not move the car");
        Fixture f;
        f.to_idle();
        for (VoiceCmd c : {VoiceCmd::STOP, VoiceCmd::GO_CAR, VoiceCmd::UNKNOWN}) {
            auto r = f.say(c);
            EXPECT(f.sm.state() == CarState::IDLE);
            EXPECT(!drives(r));
        }
    }
    {
        test("link lost while moving -> stop; while stopped -> nothing");
        Fixture f;
        f.to_idle();
        f.say(VoiceCmd::FORWARD);
        auto r = f.send(EvType::LINK_LOST);
        EXPECT(f.sm.state() == CarState::IDLE);
        EXPECT(has(r, "drive STOP"));
        r = f.send(EvType::LINK_LOST);
        EXPECT(r.empty());
        f.say(VoiceCmd::LEFT);
        r = f.send(EvType::LINK_LOST);
        EXPECT(f.sm.state() == CarState::IDLE);
        r = f.send(EvType::LINK_OK);
        EXPECT(r.empty());
    }
    {
        test("win: limit switch while driving -> motors stop, LED blue, reward, WON");
        for (VoiceCmd how : {VoiceCmd::FORWARD, VoiceCmd::LEFT, VoiceCmd::STOP}) {
            Fixture f;
            f.to_idle();
            f.say(how);
            auto r = f.send(EvType::LIMIT);
            EXPECT(f.sm.state() == CarState::WON);
            EXPECT(has(r, "drive STOP"));
            EXPECT(has(r, "led blue"));
            EXPECT(has(r, "reward"));
        }
    }
    {
        test("WON: voice, a second limit hit and a late TURN_DONE change nothing");
        Fixture f;
        f.to_idle();
        f.say(VoiceCmd::LEFT);
        const uint32_t id = f.out.last_turn;
        f.send(EvType::LIMIT);
        for (VoiceCmd c : {VoiceCmd::FORWARD, VoiceCmd::GO_CAR, VoiceCmd::STOP}) {
            EXPECT(f.say(c).empty());
        }
        EXPECT(f.send(EvType::LIMIT).empty());
        EXPECT(f.send(EvType::TURN_DONE, VoiceCmd::NONE, id).empty());
        EXPECT(f.sm.state() == CarState::WON);
    }
    {
        test("limit switch when not driving: ignored, motor lock released");
        Fixture f;
        auto r = f.send(EvType::LIMIT);
        EXPECT(f.sm.state() == CarState::INERT);
        EXPECT(has(r, "drive RESET"));
        f.send(EvType::BUTTON);
        r = f.send(EvType::LIMIT);
        EXPECT(f.sm.state() == CarState::LISTEN);
        EXPECT(has(r, "drive RESET"));
    }
    {
        test("button in any active state resets to INERT");
        for (int s = 0; s < 5; ++s) {
            Fixture f;
            f.send(EvType::BUTTON);
            if (s >= 1) f.say(VoiceCmd::GO_CAR);
            if (s == 2) f.say(VoiceCmd::FORWARD);
            if (s == 3) f.say(VoiceCmd::RIGHT);
            if (s == 4) f.send(EvType::LIMIT);
            auto r = f.send(EvType::BUTTON);
            EXPECT(f.sm.state() == CarState::INERT);
            EXPECT(has(r, "drive RESET"));
            EXPECT(has(r, "all_off"));
            EXPECT(has(r, "timer stop"));
            f.send(EvType::BUTTON);   // and a new game can start
            EXPECT(f.sm.state() == CarState::LISTEN);
        }
    }
    {
        test("full game: maze run");
        Fixture f;
        f.send(EvType::BUTTON);
        f.say(VoiceCmd::UNKNOWN);
        f.say(VoiceCmd::GO_CAR);
        f.say(VoiceCmd::FORWARD);
        f.say(VoiceCmd::STOP);
        f.say(VoiceCmd::RIGHT);
        f.send(EvType::TURN_DONE, VoiceCmd::NONE, f.out.last_turn);
        f.say(VoiceCmd::FORWARD);
        f.say(VoiceCmd::STOP);
        f.say(VoiceCmd::LEFT);
        f.send(EvType::TURN_DONE, VoiceCmd::NONE, f.out.last_turn);
        f.say(VoiceCmd::FORWARD);
        f.send(EvType::LIMIT);
        EXPECT(f.sm.state() == CarState::WON);
    }

    {
        test("move_pack: speeds -100..100 and time survive the round trip");
        for (int l : {-100, -37, 0, 55, 100}) {
            for (int r : {-100, 0, 100}) {
                for (uint32_t ms : {0u, 1u, 300u, 500u, 65535u}) {
                    const uint32_t m = move_pack(l, r, ms);
                    EXPECT(move_left(m) == l && move_right(m) == r && move_ms(m) == ms);
                }
            }
        }
    }
    {
        test("autopilot MOVE: runs only from IDLE and keeps the car IDLE");
        Fixture f;
        auto r = f.send(EvType::MOVE, VoiceCmd::NONE, move_pack(40, 30, 300));
        EXPECT(r.empty());                                   // INERT: ignored
        f.send(EvType::BUTTON);
        r = f.send(EvType::MOVE, VoiceCmd::NONE, move_pack(40, 30, 300));
        EXPECT(r.empty());                                   // LISTEN: ignored, no beeps
        EXPECT(f.sm.state() == CarState::LISTEN);
        f.say(VoiceCmd::GO_CAR);
        r = f.send(EvType::MOVE, VoiceCmd::NONE, move_pack(40, 30, 300));
        EXPECT(has(r, "drive MOVE 40 30 300"));
        EXPECT(f.sm.state() == CarState::IDLE);
        r = f.send(EvType::MOVE, VoiceCmd::NONE, move_pack(-60, 60, 120));   // pivot
        EXPECT(has(r, "drive MOVE -60 60 120"));
        r = f.say(VoiceCmd::STOP);                           // a voice stop still stops it
        EXPECT(has(r, "drive STOP"));
        f.say(VoiceCmd::FORWARD);
        r = f.send(EvType::MOVE, VoiceCmd::NONE, move_pack(40, 30, 300));
        EXPECT(r.empty());                                   // FORWARD: the voice command wins
        EXPECT(f.sm.state() == CarState::FORWARD);
        f.say(VoiceCmd::STOP);
        f.say(VoiceCmd::LEFT);
        r = f.send(EvType::MOVE, VoiceCmd::NONE, move_pack(40, 30, 300));
        EXPECT(r.empty());                                   // TURNING: ignored
        f.send(EvType::TURN_DONE, VoiceCmd::NONE, f.out.last_turn);
        f.send(EvType::MOVE, VoiceCmd::NONE, move_pack(35, 35, 300));
        r = f.send(EvType::LIMIT);                           // autopilot reaches the switch
        EXPECT(f.sm.state() == CarState::WON);
        EXPECT(has(r, "reward"));
        r = f.send(EvType::MOVE, VoiceCmd::NONE, move_pack(35, 35, 300));
        EXPECT(r.empty());                                   // WON: ignored
    }
    {
        test("voice_cmd_parse: protocol lines");
        char a[] = "CMD forward 87 42";
        VoiceCmd c;
        uint8_t score = 0;
        uint32_t seq = 0;
        EXPECT(voice_cmd_parse(a, c, score, &seq) && c == VoiceCmd::FORWARD && score == 87 && seq == 42);
        char b[] = "stop";
        EXPECT(voice_cmd_parse(b, c, score, &seq) && c == VoiceCmd::STOP && score == 100 && seq == 0);
        char d[] = "CMD go_car 250 7";
        EXPECT(voice_cmd_parse(d, c, score, &seq) && c == VoiceCmd::GO_CAR && score == 100);
        char e[] = "CMD banana 90 3";
        EXPECT(!voice_cmd_parse(e, c, score, &seq));
        char g[] = "CMD";
        EXPECT(!voice_cmd_parse(g, c, score, &seq));
        char h[] = "";
        EXPECT(!voice_cmd_parse(h, c, score, &seq));
    }

    std::printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
