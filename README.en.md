# TinyLog 1.0.0

[中文](README.md) · [API reference](docs/API.md) · [Changes](CHANGELOG.md) · [Benchmarks (Chinese)](bench/README.md)

TinyLog is a C99 logger for embedded applications. It prints a timestamp, severity, optional module, and source location. Use synchronous output, a main-loop FIFO, or a dedicated FreeRTOS task. The default build needs only the C library and writes to stdout.

## Run the example

```sh
cc -std=c99 -Wall -Wextra -Iinclude src/tinylog.c examples/basic/main.c -o demo
./demo
```

On Windows, use `clang` or `gcc`, output `demo.exe` and run `.\demo.exe`. The example uses a deterministic clock:

```text
[00001234][DEBUG][main.c:19] ADC value: 2048
[00001250][INFO ][main.c:21] System started
[00001560][WARN ][main.c:23] Temperature too high
[00002000][ERROR][main.c:25] Sensor read failed
```

## Build and test with CMake

Use CMake 3.16 or newer. Examples and tests are opt-in.

```sh
cmake -S . -B build/host -DTINYLOG_BUILD_EXAMPLES=ON -DTINYLOG_BUILD_TESTS=ON
cmake --build build/host --config Release
cd build/host
ctest -C Release --output-on-failure
```

The host examples are `tinylog_basic` and `tinylog_modules`. For an existing target, add the repository as a subdirectory:

```cmake
add_subdirectory(third_party/TinyLog)
target_link_libraries(firmware PRIVATE TinyLog::tinylog)
```

Alternatively compile [src/tinylog.c](src/tinylog.c) and add [include/](include/) to your include path. Keep configuration consistent across the library and its callers. Use `ON/OFF` in CMake and `1/0` with the C preprocessor.

## Use it

```c
#define TINYLOG_MODULE "ADC"
#define TINYLOG_MODULE_MIN_LEVEL TINYLOG_FILTER_WARN
#include "tinylog.h"

void check_adc(int reading)
{
    LOG_DEBUG("raw=%d", reading); /* removed at preprocessing time */
    if (reading > 4000) {
        LOG_WARN("high reading: %d", reading);
    }
}
```

Set the module name and threshold before the first include of `tinylog.h` in a translation unit. The stricter of the module and global thresholds wins. Filtered arguments are **not evaluated**. Pass untrusted strings as data using `LOG_INFO("%s", text)`.

- **Synchronous (default):** register a millisecond clock with `tinylog_set_clock` and a custom sink with `tinylog_set_output` if needed. Without a clock the timestamp is zero. A slow sink can block the caller.
- **Bare-metal FIFO:** enable `TINYLOG_ENABLE_ASYNC` and call `tinylog_process(1)` periodically in the main loop. This limits records, not time. Use one execution context.
- **FreeRTOS:** enable `TINYLOG_ENABLE_FREERTOS` instead, enable static allocation in the kernel, register callbacks and call `tinylog_freertos_start()` before starting the scheduler. With CMake, provide a configured `freertos_kernel` target before adding TinyLog. Producers do not wait for queue space. Only this mode supports multiple tasks.

Both queues drop new records when full. Monitor `tinylog_dropped()` and `tinylog_output_errors()`. No mode supports ISR calls or reentrant callbacks. The default 256-byte buffer includes the newline and terminating NUL. Long records are truncated by byte. The sink must consume the data before returning.

## Examples and limits

[Basic](examples/basic/main.c) · [Modules](examples/modules/main.c) · [STM32F4 UART](examples/stm32f4/tinylog_uart.c) · [FreeRTOS](examples/freertos/main.c)

For STM32F4, enable `TINYLOG_USE_STM32F4_HAL=1` when compiling the adapter, initialize an 8-bit UART, then call `tinylog_uart_init` with a persistent handle. The example uses a blocking HAL transfer, not DMA. The formatting path still requires C99 `snprintf` and `vsnprintf` when stdout is disabled. Validate stack use and serial timing on your board.

See the [1.x source compatibility policy](docs/API.md) and [MIT license](LICENSE).
