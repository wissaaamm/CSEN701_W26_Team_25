// voice car main: FreeRTOS SMP on both cores.
//
//   core 1  net_task (5)      wifi access point "TEAM25-CAR", UDP commands from the laptop
//   core 0  game_task (4)     state machine + drivers
//   core 0  console_task (1)  USB serial: typed commands, STATS
//
// Voice commands are recognised on the laptop (voice_recognition/voice_bridge.py)
// and reach the game through the q_voice queue. Priorities, stacks and cores are
// in config.h, the reasons in docs/RTOS_DESIGN.md.
#include <cstdio>

#include "pico/stdlib.h"

#include "FreeRTOS.h"
#include "task.h"

#include "button.h"
#include "buzzer.h"
#include "car_state_machine.h"
#include "config.h"
#include "console.h"
#include "limit_switch.h"
#include "log.h"
#include "motor_l298n.h"
#include "net_task.h"
#include "rgb_led.h"
#include "rtos_objects.h"
#include "servo.h"

static RgbLed      led;
static Buzzer      buzzer;
static Button      button;
static LimitSwitch limit_switch;
static Servo       servo;
static MotorL298N  motors;

// Phase 1: one task owns the state machine and all drivers. It sleeps on the
// voice queue and wakes at least every GAME_TICK_MS for the button and timers.
// (Phase 3 splits this into supervisor / drive / feedback / input tasks.)
static void game_task(void *) {
    CarStateMachine sm(motors, led, buzzer, servo, button, limit_switch);
    sm.begin();
    CarStateMachine::State shown = sm.state();
    net_post("STATE %s", game_state_name(shown));

    while (true) {
        VoiceEvent ev;
        if (xQueueReceive(q_voice, &ev, pdMS_TO_TICKS(GAME_TICK_MS)) == pdPASS) {
            sm.on_voice(ev);
        }
        sm.tick();
        if (sm.state() != shown) {
            shown = sm.state();
            net_post("STATE %s", game_state_name(shown));
        }
    }
}

static TaskHandle_t start_task(TaskFunction_t fn, const char *name, uint32_t stack_words,
                               unsigned prio, unsigned core) {
    TaskHandle_t h = nullptr;
    if (xTaskCreate(fn, name, stack_words, nullptr, prio, &h) != pdPASS) {
        printf("could not create task %s\n", name);
        led.set(rgb::RED);
        while (true) tight_loop_contents();
    }
    vTaskCoreAffinitySet(h, 1u << core);
    return h;
}

// a broken task must never leave the car driving
[[noreturn]] static void fault_stop() {
    taskDISABLE_INTERRUPTS();
    motors.emergency_stop();
    led.set(rgb::RED);
    while (true) tight_loop_contents();
}

extern "C" void vApplicationStackOverflowHook(TaskHandle_t, char *) {
    fault_stop();
}

extern "C" void vApplicationMallocFailedHook() {
    fault_stop();
}

int main() {
    stdio_init_all();

    motors.init();    // first so motors don't move on boot
    led.init();
    buzzer.init();
    button.init();
    servo.init();
    limit_switch.init();
    // runs in the GPIO interrupt: cut the motors at once, the game task sees triggered()
    limit_switch.set_callback([](void *) { motors.emergency_stop(); });

    sleep_ms(2000);   // time to open the serial monitor
    printf("\nteam 25 voice car (FreeRTOS SMP)\n");
    printf("join wifi \"%s\" and run voice_bridge.py, or type commands here (STATS for task info)\n",
           WIFI_AP_SSID);

    log_init();
    if (!rtos_objects_init()) {
        printf("could not create queues\n");
        led.set(rgb::RED);
        while (true) tight_loop_contents();
    }

    start_task(net_task, "net", STACK_NET, PRIO_NET, CORE_NET);
    start_task(game_task, "game", STACK_GAME, PRIO_GAME, CORE_CONTROL);
    start_task(console_task, "console", STACK_CONSOLE, PRIO_CONSOLE, CORE_CONTROL);

    vTaskStartScheduler();   // never returns
    return 0;
}
