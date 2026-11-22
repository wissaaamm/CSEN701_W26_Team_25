// voice car main
// KWS_DEMO=1: only flashes the led for each word heard (for testing the model)
// KWS_DEMO=0: full game
#include <cstdio>

#include "pico/stdlib.h"

#include "button.h"
#include "buzzer.h"
#include "car_state_machine.h"
#include "kws.h"
#include "limit_switch.h"
#include "mic_max9814.h"
#include "motor_l298n.h"
#include "rgb_led.h"
#include "servo.h"

#ifndef KWS_DEMO
#define KWS_DEMO 0
#endif

static RgbLed      led;
static Buzzer      buzzer;
static Button      button;
static LimitSwitch limit_switch;
static Servo       servo;
static MotorL298N  motors;
static MicMax9814  mic;

#if KWS_DEMO
static RgbColor color_for(VoiceCmd c) {
    switch (c) {
        case VoiceCmd::GO_CAR:  return rgb::GREEN;
        case VoiceCmd::FORWARD: return rgb::WHITE;
        case VoiceCmd::LEFT:    return rgb::YELLOW;
        case VoiceCmd::RIGHT:   return rgb::CYAN;
        case VoiceCmd::STOP:    return rgb::RED;
        default:                return rgb::OFF;
    }
}

[[noreturn]] static void run_demo() {
    printf("kws demo: say a command, the led shows what was heard\n");
    absolute_time_t led_off_at = nil_time;
    while (true) {
        kws_poll();
        KwsEvent ev;
        if (kws_get(ev)) {
            printf("heard %s (%u%%)\n", voice_cmd_name(ev.cmd), ev.score_pct);
            led.set(color_for(ev.cmd));
            led_off_at = make_timeout_time_ms(1000);
        }
        if (!is_nil_time(led_off_at) && time_reached(led_off_at)) {
            led.off();
            led_off_at = nil_time;
        }
        sleep_ms(1);
    }
}
#endif

int main() {
    stdio_init_all();
    sleep_ms(2000);   // time to open the serial monitor

    motors.init();    // first so motors don't move on boot
    led.init();
    buzzer.init();
    button.init();
    servo.init();
    limit_switch.init();
    limit_switch.set_callback([](void *) { motors.emergency_stop(); });

    printf("\nteam 25 voice car%s\n", KWS_DEMO ? " (kws demo)" : "");
    if (!kws_init(mic)) {
        printf("no free dma channels for the mic\n");
        led.set(rgb::RED);
        while (true) tight_loop_contents();
    }

#if KWS_DEMO
    run_demo();
#else
    CarStateMachine state_machine(motors, led, buzzer, servo, button, limit_switch);
    state_machine.begin();
    while (true) {
        kws_poll();   // keep this fast or we lose mic samples
        state_machine.tick();
        sleep_ms(1);
    }
#endif
}
