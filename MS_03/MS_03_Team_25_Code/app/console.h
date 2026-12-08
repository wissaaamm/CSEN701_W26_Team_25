// console_task: USB serial debug console (core 0, lowest priority).
//   forward / CMD stop 90 ...   -> same voice commands the laptop sends over wifi
//   STATS                        -> per-task priority, core, stack high-water mark, CPU %, heap
#ifndef CONSOLE_H
#define CONSOLE_H

void console_task(void *arg);

#endif
