// Task entry points and the few calls other modules need. Task priorities,
// stacks and cores are in config.h; the reasons are at the top of main.cpp.
#ifndef TASKS_H
#define TASKS_H

#include <cstdint>

// drive_task: owns the L298N motors
void drive_init();                 // in main(), first, so the motors are off at boot
void drive_task(void *arg);
void drive_emergency_stop();       // interrupt-safe: limit switch and fault hooks
// calibration until reboot: what = speed (1..100 %) | left / right / turn (100..3000 ms) | show.
// Returns nullptr when queued for drive_task, else what is wrong.
const char *drive_tune(const char *what, const char *value);

// feedback_task: owns the RGB LED, buzzer and reward servo
void feedback_init();
void feedback_task(void *arg);
void feedback_fault_led();         // red, from the fault hooks

// input_task: polls the start button; the limit switch is an interrupt
void input_init();
void input_task(void *arg);

// supervisor_task: runs CarStateMachine on the events in q_events
void supervisor_task(void *arg);

// net_task: joins the phone hotspot, UDP link to the laptop
void net_task(void *arg);
void net_post(const char *fmt, ...) __attribute__((format(printf, 1, 2)));   // line for the laptop

struct NetCounters {
    uint32_t rx;       // packets received from the laptop
    uint32_t tx;       // replies sent
    uint32_t tx_err;   // replies lwIP refused to send
    uint32_t bad;      // malformed / unknown messages
};
NetCounters net_counters();

// console_task: USB serial debug console
void console_task(void *arg);

#endif
