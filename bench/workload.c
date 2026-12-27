/* Shared by the host timing loop and the Cortex-M object-size probe. */
#include "tinylog.h"

volatile unsigned bench_sample;

void bench_step(unsigned value)
{
    bench_sample = value;
#if !defined(BENCH_BASELINE)
    /* Fix the path and line so checkout location cannot change the record. */
#line 35 "adc.c"
    LOG_DEBUG("ADC value: %u", value);
#endif
}
