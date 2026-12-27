#define TINYLOG_MODULE "ADC"
#include "tinylog.h"
#include <stdio.h>
#include <string.h>

static unsigned ticks, calls;
static uint32_t tick(void) { return ++ticks; }

static size_t capture(const char *data, size_t n, void *ctx)
{
    (void)ctx;
    if (strstr(data, "[ADC][test_filter.c:") != NULL) ++calls;
    return n;
}

int main(void)
{
    unsigned mask = 0;
    tinylog_set_clock(tick);
    tinylog_set_output(capture, NULL);
    LOG_DEBUG("%u", mask |= 1u);
    LOG_INFO("%u", mask |= 2u);
    LOG_WARN("%u", mask |= 4u);
    LOG_ERROR("%u", mask |= 8u);
#if TINYLOG_MODULE_MIN_LEVEL == TINYLOG_FILTER_OFF
    const unsigned expected = 0, count = 0;
#elif TINYLOG_MODULE_MIN_LEVEL == TINYLOG_FILTER_WARN
    const unsigned expected = 12, count = 2;
#else
    const unsigned expected = 14, count = 3;
#endif
    if (mask != expected || ticks != count || calls != count) {
        fprintf(stderr, "mask=%u ticks=%u calls=%u\n", mask, ticks, calls);
        return 1;
    }
    return 0;
}
