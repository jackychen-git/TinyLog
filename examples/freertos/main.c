/* Add this file instead of examples/basic/main.c to a FreeRTOS application. */
#include "tinylog.h"

#if TINYLOG_ENABLE_FREERTOS
#include "FreeRTOS.h"
#include "task.h"

static StaticTask_t producers[2];
static StackType_t stacks[2][512];
static char names[][4] = { "ADC", "I2C" };

static void producer(void *context)
{
    (void)context; /* INFO may be filtered out. */
    for (;;) {
        LOG_INFO("%s sampling", (const char *)context);
        vTaskDelay(100);
    }
}

int main(void)
{
    /* Initialize the board and register the output and clock here. */
    if (!tinylog_freertos_start()) {
        return 1;
    }
    for (size_t i = 0; i < 2; ++i) {
        if (xTaskCreateStatic(producer, names[i], 512, names[i], 2,
                              stacks[i], &producers[i]) == NULL) {
            return 1;
        }
    }
    vTaskStartScheduler();
    return 1; /* The scheduler should not return. */
}
#endif
