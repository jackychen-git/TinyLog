#include "tinylog.h"

void adc_demo(void);
void i2c_demo(void);

int main(void)
{
    LOG_INFO("System started");
    adc_demo();
    i2c_demo();

#if TINYLOG_ENABLE_ASYNC
    tinylog_process(TINYLOG_QUEUE_DEPTH);
    if (tinylog_dropped() != 0 || tinylog_output_errors() != 0) {
        return 1;
    }
#endif
    return 0;
}
