#define TINYLOG_MODULE "ADC"
#define TINYLOG_MODULE_MIN_LEVEL TINYLOG_FILTER_WARN
#include "tinylog.h"

void adc_demo(void)
{
    LOG_DEBUG("Raw sample: %d", 2048);
    LOG_ERROR("Conversion timeout");
}
