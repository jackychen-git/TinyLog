#include "tinylog.h"

/* Build this adapter only in an STM32CubeF4 project with HAL UART enabled. */
#if defined(TINYLOG_USE_STM32F4_HAL) && TINYLOG_USE_STM32F4_HAL
#include "stm32f4xx_hal.h"

static size_t uart_output(const char *data, size_t length, void *context)
{
    UART_HandleTypeDef *uart = context;

    if (uart == NULL || length > UINT16_MAX) {
        return 0;
    }
    /* Blocking transfer. Adjust the timeout for the baud rate and line size. */
    return HAL_UART_Transmit(uart, (const uint8_t *)data, (uint16_t)length, 100U)
           == HAL_OK ? length : 0;
}

void tinylog_uart_init(UART_HandleTypeDef *uart)
{
    tinylog_set_clock(HAL_GetTick);
    tinylog_set_output(uart_output, uart);
}
#endif
