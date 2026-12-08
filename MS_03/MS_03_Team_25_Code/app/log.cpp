#include "log.h"

#include <cstdarg>
#include <cstdio>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

namespace {
SemaphoreHandle_t mtx_log = nullptr;
}

void log_init() {
    mtx_log = xSemaphoreCreateMutex();
}

void log_printf(const char *fmt, ...) {
    // before the scheduler runs there is only one thread, no lock needed
    const bool locked = mtx_log != nullptr &&
                        xTaskGetSchedulerState() == taskSCHEDULER_RUNNING &&
                        xSemaphoreTake(mtx_log, portMAX_DELAY) == pdTRUE;
    va_list args;
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);
    if (locked) xSemaphoreGive(mtx_log);
}
