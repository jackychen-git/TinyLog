#include "tinylog.h"

int main(void)
{
    int adc_value = 2048;

    LOG_DEBUG("ADC value: %d", adc_value);
    LOG_INFO("System started");
    LOG_WARN("Temperature too high");
    LOG_ERROR("Sensor read failed");

    return 0;
}
