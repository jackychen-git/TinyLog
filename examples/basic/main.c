#include "tinylog.h"

/* Simulate a board's millisecond tick for reproducible PC output. */
static uint32_t tick_ms;

static uint32_t demo_clock(void)
{
    return tick_ms;
}

int main(void)
{
    int adc_value = 2048;

    (void)adc_value; /* May be unused when DEBUG is compiled out. */
    tinylog_set_clock(demo_clock);

    tick_ms = 1234;
    LOG_DEBUG("ADC value: %d", adc_value);
    tick_ms = 1250;
    LOG_INFO("System started");
    tick_ms = 1560;
    LOG_WARN("Temperature too high");
    tick_ms = 2000;
    LOG_ERROR("Sensor read failed");

#if TINYLOG_ENABLE_ASYNC
    /* In firmware, call tinylog_process once per main-loop iteration. */
    while (tinylog_pending() != 0) {
        tinylog_process(2);
    }
    if (tinylog_dropped() != 0 || tinylog_output_errors() != 0) {
        return 1;
    }
#endif
    return 0;
}
