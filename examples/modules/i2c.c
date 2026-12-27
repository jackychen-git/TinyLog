#define TINYLOG_MODULE "I2C"
#define TINYLOG_MODULE_MIN_LEVEL TINYLOG_FILTER_DEBUG
#include "tinylog.h"

void i2c_demo(void)
{
    LOG_DEBUG("Probe address 0x%02X", 0x48u);
    LOG_WARN("Retrying transfer");
}
