// voice car main
// Voice commands are recognised on the laptop (voice_recognition/voice_bridge.py).
// For now they arrive as lines over USB serial ("forward", "CMD stop 90 7", ...);
// in MS3 phase 1 this becomes the wifi/UDP net task under FreeRTOS.
#include <cstdio>

#include "pico/stdlib.h"

#include "button.h"
#include "buzzer.h"
#include "car_state_machine.h"
#include "limit_switch.h"
#include "motor_l298n.h"
#include "rgb_led.h"
#include "serial_cmd.h"
#include "servo.h"

static RgbLed      led;
static Buzzer      buzzer;
static Button      button;
static LimitSwitch limit_switch;
static Servo       servo;
static MotorL298N  motors;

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

    printf("\nteam 25 voice car\n");
    printf("type a command (go_car, forward, left, right, stop) and press enter\n");

    CarStateMachine state_machine(motors, led, buzzer, servo, button, limit_switch);
    state_machine.begin();
    while (true) {
        VoiceEvent ev;
        if (serial_cmd_poll(ev)) state_machine.on_voice(ev);
        state_machine.tick();
        sleep_ms(1);
    }
}
