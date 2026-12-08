// net_task: Pico W WiFi access point + UDP link to the laptop's voice recogniser.
// Runs on core 1. Protocol and reliability rules: docs/LAPTOP_AI.md section 3.
#ifndef NET_TASK_H
#define NET_TASK_H

#include <cstdint>

void net_task(void *arg);

// queue a line for the laptop, e.g. net_post("STATE %s", name). Dropped if the queue is full.
void net_post(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// packet counters for the STATS command
struct NetCounters {
    uint32_t rx;       // packets received from the laptop
    uint32_t tx;       // replies sent
    uint32_t tx_err;   // replies lwIP refused to send
    uint32_t bad;      // malformed / unknown messages
};
NetCounters net_counters();

#endif
