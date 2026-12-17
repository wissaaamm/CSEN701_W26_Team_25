// Voice car (CSEN701 MS3, Team 25): FreeRTOS SMP on both RP2040 cores.
//
// Voice commands are recognised on the laptop (voice_recognition/voice_bridge.py)
// and arrive over the phone hotspot as UDP packets. Every task has one job and
// owns its hardware; tasks talk only through queues, an event group and a timer
// (app/rtos_objects.h), never through shared variables.
//
//  task        core prio  wakes on                          stack  peak  why this priority
//  drive         0   5    q_drive (turn: timeout T_TURN_*_MS) 384    42  owns the motors; must react to "stop"/win first
//  supervisor    0   4    q_events, no timeout                768   163  state machine; above everything but the motors
//  input         0   3    every 10 ms (xTaskDelayUntil)       256    42  button: 30 ms debounce, 10 ms jitter is unnoticeable
//  feedback      0   2    q_feedback (timeout = next step)    384   168  LED/buzzer/servo: tens of ms late is fine for a human
//  console       0   1    every 20 ms (xTaskDelayUntil)       768   123  USB debug only
//  net           1   5    recvfrom, 50 ms timeout            1024   284  "stop" arrives here; lwIP sockets
//  (SDK) timer service (core 0, prio 3): 512, peak 55. lwIP tcpip_thread (core 1, prio 6): 512, peak 56.
//        cyw43 async context (core 1, prio 4): set by the SDK.
//
// Stacks are in words (4 bytes). "peak" is the most each task ever used, measured
// on the car with the "stats" console command after playing the game. Sizing rule: at least 2x the peak, and at least 256 words for
// any task that can print: one log_printf call alone takes roughly 120 words, and
// drive/input only print on rare error paths that the game run didn't hit.
// RAM is not tight (36 KB of the 64 KB FreeRTOS heap still free), so the extra
// margin costs nothing, and an overflow would stop the car (red LED) mid-demo.
// CPU load: both idle tasks got 49% each, so on average the tasks use about 2% of the CPU.
//
// Networking is pinned to core 1 and all game hardware to core 0, so WiFi
// bursts never delay a motor stop, and listening for commands runs truly in
// parallel with driving.
// The limit switch is an interrupt: it cuts the motors itself, then posts an event.
#include <cstdio>

#include "pico/stdlib.h"

#include "FreeRTOS.h"
#include "task.h"

#include "config.h"
#include "log.h"
#include "rtos_objects.h"
#include "tasks.h"

// a fault before or outside the scheduler: never leave the car driving
[[noreturn]] static void fault_stop() {
    taskDISABLE_INTERRUPTS();
    drive_emergency_stop();
    feedback_fault_led();
    while (true) tight_loop_contents();
}

extern "C" void vApplicationStackOverflowHook(TaskHandle_t, char *) {
    fault_stop();
}

extern "C" void vApplicationMallocFailedHook() {
    fault_stop();
}

static void start_task(TaskFunction_t fn, const char *name, uint32_t stack_words,
                       unsigned prio, unsigned core) {
    TaskHandle_t h = nullptr;
    if (xTaskCreate(fn, name, stack_words, nullptr, prio, &h) != pdPASS) {
        printf("could not create task %s\n", name);
        fault_stop();
    }
    vTaskCoreAffinitySet(h, 1u << core);
}

int main() {
    drive_init();     // first, so the motors are off from the start
    stdio_init_all();
    feedback_init();
    input_init();

    sleep_ms(2000);   // time to open the serial monitor (before the scheduler, so no task waits)
    printf("\nteam 25 voice car (FreeRTOS SMP)\n");
    printf("joining hotspot \"%s\"; type 'stats', 'button' or a command here\n", WIFI_SSID);

    log_init();
    if (!rtos_objects_init()) {
        printf("could not create queues\n");
        fault_stop();
    }

    start_task(drive_task, "drive", STACK_DRIVE, PRIO_DRIVE, CORE_CONTROL);
    start_task(supervisor_task, "supervisor", STACK_SUPERVISOR, PRIO_SUPERVISOR, CORE_CONTROL);
    start_task(input_task, "input", STACK_INPUT, PRIO_INPUT, CORE_CONTROL);
    start_task(feedback_task, "feedback", STACK_FEEDBACK, PRIO_FEEDBACK, CORE_CONTROL);
    start_task(console_task, "console", STACK_CONSOLE, PRIO_CONSOLE, CORE_CONTROL);
    start_task(net_task, "net", STACK_NET, PRIO_NET, CORE_NET);

    vTaskStartScheduler();   // never returns
    return 0;
}
