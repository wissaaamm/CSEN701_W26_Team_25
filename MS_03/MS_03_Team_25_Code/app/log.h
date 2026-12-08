// printf for tasks: USB serial is shared by every task, so it's behind a mutex.
// Never call from an interrupt.
#ifndef LOG_H
#define LOG_H

void log_init();   // create the mutex, before the scheduler starts
void log_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#endif
