# TinyLog 1.0.0

[English](README.en.md) · [API 手册与兼容策略](docs/API.md) · [版本记录](CHANGELOG.md) · [性能报告](bench/README.md)

TinyLog 是一个面向嵌入式开发的轻量级 C99 日志库。用统一的日志宏替代散落的 `printf` 调用，可按模块和等级在编译时过滤日志。日志默认写入标准输出（`stdout`），也可以通过回调发送到串口等设备。每条日志带毫秒时间戳、等级、调用处的文件名和行号，自动追加换行。默认同步模式和裸机异步模式不依赖第三方库；可选的多任务模式使用 FreeRTOS。

## 快速开始

在项目根目录编译并运行示例。使用支持 C99 的编译器，例如 GCC 或 Clang（使用 Clang 时将命令中的 `gcc` 改为 `clang`）。

### Windows（PowerShell）

```powershell
gcc -std=c99 -Wall -Wextra -Werror -pedantic -Iinclude src/tinylog.c examples/basic/main.c -o demo.exe
if ($LASTEXITCODE -eq 0) { .\demo.exe }
```

### Linux / macOS

```sh
cc -std=c99 -Wall -Wextra -Werror -pedantic -Iinclude src/tinylog.c examples/basic/main.c -o demo && ./demo
```

示例用固定的毫秒数模拟板载时钟，方便核对每次运行的输出：

```text
[00001234][DEBUG][main.c:19] ADC value: 2048
[00001250][INFO ][main.c:21] System started
[00001560][WARN ][main.c:23] Temperature too high
[00002000][ERROR][main.c:25] Sensor read failed
```

`main.c:19` 是调用 `LOG_DEBUG` 的位置。四个宏通过 `__FILE__` 和 `__LINE__` 自动获取调用点，输出时去掉目录，兼容 `/` 和 `\` 两种路径分隔符。修改源码后，行号会随调用位置变化。

## 使用 CMake

需要 CMake 3.16+ 和 C99 编译器。默认只构建静态库，不下载依赖。下例同时构建 PC 示例和八项单元测试：

```sh
cmake -S . -B build/host -DTINYLOG_BUILD_EXAMPLES=ON -DTINYLOG_BUILD_TESTS=ON
cmake --build build/host --config Release
cd build/host
ctest -C Release --output-on-failure
```

在构建目录运行 `tinylog_basic` 或 `tinylog_modules`。使用 Visual Studio 等多配置生成器时，在 `Release/` 下查找可执行文件。若使用 Windows 的 LLVM MinGW，可在配置时增加 `-G Ninja -DCMAKE_C_COMPILER=clang`。测试目标各自编译固定配置，包含同步、颜色、边界、等级与模块过滤、单槽和多槽队列，不需要 FreeRTOS。

把仓库放在项目的 `third_party/TinyLog`，在已有目标 `firmware` 的工程中使用：

```cmake
set(TINYLOG_ENABLE_ASYNC ON)
set(TINYLOG_QUEUE_DEPTH 8)
add_subdirectory(third_party/TinyLog)
target_link_libraries(firmware PRIVATE TinyLog::tinylog)
```

CMake 会向使用者传递头文件路径和公共配置。开关在 CMake 用 `ON/OFF`，直接编译 C 时用 `1/0`。启用 FreeRTOS 时，先提供已配置好头文件、移植层和内核的 `freertos_kernel` 目标，再启用 `TINYLOG_ENABLE_FREERTOS`，不要同时启用裸机异步。此时示例目标为 `tinylog_freertos`。

## 集成到现有项目

1. 把 `src/tinylog.c` 加入工程源码。
2. 把 `include/` 加入头文件搜索路径。
3. 包含 `tinylog.h`，调用日志宏：

```c
#include "tinylog.h"

void report_adc(int adc_value)
{
    LOG_DEBUG("ADC value: %d", adc_value);
    LOG_INFO("ADC ready");
}
```

四个宏分别是 `LOG_DEBUG`、`LOG_INFO`、`LOG_WARN` 和 `LOG_ERROR`。格式串遵循 `printf` 规则，参数类型要和格式说明符匹配。日志会自动追加换行；通常不用在格式串末尾再写 `\n`。外部文本请用 `LOG_INFO("%s", text)` 输出，不要直接把它作为格式串。

## 选择输出模式

| 模式 | 工程预处理器定义 | 谁调用输出函数 |
| --- | --- | --- |
| 同步（默认） | 无 | 记录日志的调用者 |
| 裸机异步 | `TINYLOG_ENABLE_ASYNC=1` | 主循环调用 `tinylog_process` |
| FreeRTOS 多任务 | `TINYLOG_ENABLE_FREERTOS=1` | 专用的 TinyLog 任务 |

两个开关互斥。切换模式时请统一修改库和应用的编译选项并重新构建。裸机环形队列不能直接用于多个任务。

## FreeRTOS 多任务输出

适用于多个业务任务共享一个输出设备的场景。业务任务在自己的栈上格式化日志，通过 `xQueueSend(..., 0)` 把完整记录复制到 FreeRTOS 队列。专用任务按入队顺序逐条调用输出函数。业务任务不等待队列空间或串口发送，但仍承担格式化和队列复制开销。

### 接入步骤

1. 使用已配置好内核和移植层的 FreeRTOS 工程，在 `FreeRTOSConfig.h` 中启用 `configSUPPORT_STATIC_ALLOCATION=1`。按所用内核配置提供空闲任务、定时器任务所需的静态内存。
2. 加入 `src/tinylog.c` 和 `include/`，设置 `TINYLOG_ENABLE_FREERTOS=1`。从裸机异步模式迁移时移除 `TINYLOG_ENABLE_ASYNC=1` 和 `tinylog_process` 调用。
3. 初始化设备、注册输出和时钟，在启动调度器前调用 `tinylog_freertos_start()`。返回 `1` 表示成功，重复调用不会新建任务；返回 `0` 表示启动失败。启动后不要并发修改时钟、输出回调或上下文。

```c
/* 在 main 中，硬件和输出回调已配置。 */
if (!tinylog_freertos_start()) {
    return 1;
}
/* 创建业务任务，任务内仍使用 LOG_INFO 等宏。 */
vTaskStartScheduler();
```

[双任务示例](examples/freertos/main.c) 提供完整的 `main`，请勿与其他入口同时编译。示例需要 `INCLUDE_vTaskDelay=1`、`configMAX_PRIORITIES >= 3`，ADC 和 I2C 两个任务每隔 100 个 tick 记录一次日志。默认发往 `stdout`，也可以在启动前注册 [STM32F4 HAL 串口](examples/stm32f4/tinylog_uart.c)。

### 资源和并发约束

| 配置 | 默认值 | 含义 |
| --- | ---: | --- |
| `TINYLOG_QUEUE_DEPTH` | 8 | 静态队列容量，单位为完整记录 |
| `TINYLOG_BUFFER_SIZE` | 256 | 每条记录的数据区字节数，另有长度和对齐开销 |
| `TINYLOG_TASK_STACK_DEPTH` | 512 | 输出任务栈深度，单位为 `StackType_t`，不是字节 |
| `TINYLOG_TASK_PRIORITY` | 1 | 输出任务优先级，须低于 `configMAX_PRIORITIES` |

- 每个生产者的栈需容纳一条记录及格式化开销；输出任务的栈需容纳一条记录和驱动调用。按目标板实测调整栈深度与优先级，确保输出任务能得到调度。时钟函数及所用 C 库的格式化函数必须允许多个任务同时调用。
- 队满时丢弃新日志并累计 `tinylog_dropped()`。短写等发送失败累计到 `tinylog_output_errors()`，不重试。`tinylog_pending()` 只统计仍在队列中的记录，返回 0 不表示设备已经发完。
- `tinylog_last_status()` 是任务间共享的最近一次写入状态，不是当前任务专属的返回值。统计和状态访问使用短临界区，格式化和设备输出不在这些临界区内。
- 仅支持任务上下文。禁止从中断或日志回调中调用日志宏。请让日志任务独占输出设备，避免其他任务直接写同一串口造成交错。

## 裸机异步输出：环形队列与主循环

默认仍为同步模式（`TINYLOG_ENABLE_ASYNC=0`），不分配队列。开启后，`LOG_*`、`tinylog_write` 和 `tinylog_write_at` 在调用时格式化并入队，不等待串口发送。**必须定期调用 `tinylog_process`**，否则日志会一直留在队列里。

对库和应用的所有源文件使用相同的编译选项。例如在 PowerShell 中运行[基础示例](examples/basic/main.c)：

```powershell
gcc -std=c99 -Wall -Wextra -Werror -pedantic -Iinclude -DTINYLOG_ENABLE_ASYNC=1 -DTINYLOG_QUEUE_DEPTH=8 src/tinylog.c examples/basic/main.c -o demo.exe
if ($LASTEXITCODE -eq 0) { .\demo.exe }
```

示例先记录四条日志，再每次发送两条，最终输出与同步模式相同。裸机项目中，可在主循环每轮业务处理后发送至多一条：

```c
for (;;) {
    /* 在这里处理业务，按需调用 LOG_*。 */
    tinylog_process(1);
}
```

以下接口中，`tinylog_process` 仅供裸机异步模式使用，三个查询接口也适用于 FreeRTOS 模式：

| 接口 | 行为 |
| --- | --- |
| `tinylog_process(budget)` | 按先进先出顺序处理最多 `budget` 条，返回实际移出条数（含发送失败）。预算为 0 或队列为空时返回 0。 |
| `tinylog_pending()` | 当前待发送条数。退出程序或休眠前，如需发完，应先处理完队列。 |
| `tinylog_dropped()` | 队满时丢弃的新日志累计条数；已有记录不会被覆盖。 |
| `tinylog_output_errors()` | 发送失败累计条数。短写或无输出设备时移除该条，不重试，继续处理后续记录。 |

- `TINYLOG_QUEUE_DEPTH` 默认 8，最小 1，所有槽位都可用。每个槽位存放 `TINYLOG_BUFFER_SIZE` 字节和一个 `size_t` 长度，另有对齐和管理开销。默认配置仅数据区就占用 2048 字节静态 RAM，不使用堆。两个计数器为 `uint32_t`，溢出后回绕。
- 时间戳和正文在入队时确定，不保留参数指针。队满时跳过读时钟和格式化，但函数参数已经求值。发送时使用**当前**输出回调；若要将已有日志发往旧设备，先处理完队列再切换。
- 这是单一执行上下文中的延迟输出，不会创建后台线程。预算限制条数，不限制耗时。若回调使用阻塞串口，`tinylog_process` 仍可能等待发送。不要从 ISR、多任务或回调内并发、重入调用。

## 自定义输出回调

原有 `LOG_*` 调用不变。下面的 PC 示例使用默认同步模式，把一条日志发到 `stderr`，然后切回默认的 `stdout`：

```c
#include "tinylog.h"
#include <stdio.h>

static size_t stream_output(const char *data, size_t length, void *context)
{
    FILE *stream = context;
    return fwrite(data, 1, length, stream);
}

int main(void)
{
    tinylog_set_output(stream_output, stderr);
    LOG_WARN("Sent to stderr");
    tinylog_set_output(NULL, NULL);
    LOG_INFO("Back to stdout");
    return 0;
}
```

每条需要发送的日志只调用一次输出函数（同步模式在日志调用中，裸机异步模式在 `tinylog_process` 中，FreeRTOS 模式在日志任务中）。`length` 是字节数，包含末尾的 `\n`，不包含结尾的 `\0`。回调应按长度写入，返回实际写入的字节数。库不会重试短写，也不会在失败后转发到其他设备。

`context` 由调用方管理，注册期间必须有效。`data` 只在回调期间有效。不要直接把该指针交给异步 DMA，也不要在回调中调用日志宏或 `tinylog_process`。

### STM32F4 HAL 串口

1. 在 STM32CubeF4 工程中启用 HAL UART，配置 8 位数据串口。把 [tinylog_uart.c](examples/stm32f4/tinylog_uart.c) 和 `src/tinylog.c` 加入工程，添加 `include/` 头文件路径。
2. 在工程预处理器定义中设置 `TINYLOG_USE_STM32F4_HAL=1`。没有标准输出设备时，再设置 `TINYLOG_ENABLE_STDOUT=0`，无需重定向 `stdout`。
3. 在 UART 初始化后注册输出。下面的 `uart` 应指向工程中已初始化、持续有效的串口句柄：

```c
#include "stm32f4xx_hal.h"
#include "tinylog.h"

void tinylog_uart_init(UART_HandleTypeDef *uart);

void start_logging(UART_HandleTypeDef *uart)
{
    tinylog_uart_init(uart);
    LOG_INFO("UART ready");
}
```

示例使用 `HAL_GetTick` 和阻塞式 `HAL_UART_Transmit`，超时为 100 ms。请根据波特率和最大日志长度调整超时。超时前可能已经发出部分字节。示例不负责配置时钟、GPIO 或 UART；PC 模拟测试不能替代实板验证。

### 缓冲区与错误处理

同步模式和 FreeRTOS 模式使用栈缓冲区；裸机异步模式直接写入队列的空闲槽位。编译 `src/tinylog.c` 时可设置 `TINYLOG_BUFFER_SIZE`（默认 256，最小 64）。前缀、ANSI 序列、正文、换行和结尾的 `\0` 共用这块空间。默认最多发送 255 字节，含换行。超长日志按字节截断，保留换行，可能截断多字节字符。

调用 `tinylog_last_status()` 可查询最近一次未被过滤的写入结果。异步模式下它表示入队结果，不代表设备已接收。初始值为 `TINYLOG_OK`，被过滤的日志和 `tinylog_process` 不改变结果。

| 结果 | 含义 |
| --- | --- |
| `TINYLOG_OK` | 已完整写入输出设备或入队 |
| `TINYLOG_TRUNCATED` | 日志超长，已发送或入队截断后的内容 |
| `TINYLOG_FORMAT_ERROR` | 格式化失败，没有调用输出函数 |
| `TINYLOG_OUTPUT_ERROR` | 同步模式下返回字节数与请求不符，或禁用标准输出后未注册回调；优先于截断状态 |
| `TINYLOG_QUEUE_FULL` | 异步队列已满，新日志未入队 |
| `TINYLOG_NOT_STARTED` | FreeRTOS 模式尚未成功启动，未发送日志 |

## 接入毫秒时钟

默认时间戳为 `00000000`，库不会自行读取系统时间。要显示启动后经过的毫秒数，在第一次记录日志前调用 `tinylog_set_clock`，传入一个无参数、返回 `uint32_t` 的函数。下面的 `board_millis` 需要由你的板级代码提供：

```c
#include "tinylog.h"

extern uint32_t board_millis(void);

void init_logging(void)
{
    tinylog_set_clock(board_millis);
    LOG_INFO("Logging ready");
}
```

- 每条参与格式化的宏日志读取一次时钟。回调应快速返回，不要在回调中再次记录日志。
- 时间戳至少显示八位，不足补零，超过八位不截断。32 位毫秒计数约每 49.7 天回绕一次。
- 调用 `tinylog_set_clock(NULL)` 可恢复全零时间戳（`NULL` 由 `<stddef.h>` 提供）。
- 从 v0.2.0 升级时无需修改 `LOG_*` 调用。直接调用 `tinylog_write` 仍按旧格式输出 `[等级] 正文`，不带时间戳和位置。

## 编译期等级过滤

通过工程的预处理器定义设置 `TINYLOG_MIN_LEVEL`，确保所有调用日志宏的源文件使用同一个配置。不设置时默认输出四个等级。

| 最低等级 | 保留的日志 |
| --- | --- |
| `TINYLOG_FILTER_DEBUG`（默认） | DEBUG、INFO、WARN、ERROR |
| `TINYLOG_FILTER_INFO` | INFO、WARN、ERROR |
| `TINYLOG_FILTER_WARN` | WARN、ERROR |
| `TINYLOG_FILTER_ERROR` | ERROR |

例如在 PowerShell 中构建只保留 WARN 和 ERROR 的版本：

```powershell
gcc -std=c99 -Wall -Wextra -Werror -pedantic -DTINYLOG_MIN_LEVEL=TINYLOG_FILTER_WARN -Iinclude src/tinylog.c examples/basic/main.c -o demo.exe
if ($LASTEXITCODE -eq 0) { .\demo.exe }
```

低于阈值的日志宏在预处理时展开为 `((void)0)`；不会格式化、不会输出，也不会求值参数。不要在日志参数中执行业务需要的操作（例如自增或读取传感器）。被过滤的日志不会读取时钟。过滤只对四个日志宏生效；直接调用 `tinylog_write`、`tinylog_write_at` 或 `tinylog_write_module_at` 会绕过过滤。

## 模块分类过滤

只想看 I2C 调试信息，又不想错过 ADC 异常？在对应的 `.c` 文件中，**首次直接或间接包含 `tinylog.h` 之前**设置模块名和最低等级，原有 `LOG_*` 调用不变：

```c
/* adc.c */
#define TINYLOG_MODULE "ADC"
#define TINYLOG_MODULE_MIN_LEVEL TINYLOG_FILTER_WARN
#include "tinylog.h"
```

```c
/* i2c.c */
#define TINYLOG_MODULE "I2C"
#define TINYLOG_MODULE_MIN_LEVEL TINYLOG_FILTER_DEBUG
#include "tinylog.h"
```

- `TINYLOG_MODULE` 是不带方括号的字符串字面量。只设置名称时继承全局等级，不设置名称时保持原输出格式。
- `TINYLOG_MODULE_MIN_LEVEL` 可以使用上表中的四个等级，也可以设为 `TINYLOG_FILTER_OFF` 彻底关闭该模块（包括 ERROR）。实际阈值取全局和模块中较严格的一个。例如全局设为 WARN 后，I2C 的 DEBUG 也会被移除。
- 过滤在预处理时完成，不求值参数、不读取时钟、不占用队列，也不计入队满丢弃。设置按编译单元生效；多个文件属于同一模块时，可共用一个模块配置头文件。模块标签占用同一条日志的缓冲空间。

在项目根目录运行[多文件示例](examples/modules/main.c)：

```powershell
gcc -std=c99 -Wall -Wextra -Werror -pedantic -Iinclude src/tinylog.c examples/modules/main.c examples/modules/adc.c examples/modules/i2c.c -o demo.exe
if ($LASTEXITCODE -eq 0) { .\demo.exe }
```

默认全局等级下，主程序不带标签，ADC 的 DEBUG 被过滤，I2C 的 DEBUG 仍然可见：

```text
[00000000][INFO ][main.c:8] System started
[00000000][ERROR][ADC][adc.c:8] Conversion timeout
[00000000][DEBUG][I2C][i2c.c:7] Probe address 0x48
[00000000][WARN ][I2C][i2c.c:8] Retrying transfer
```

## ANSI 彩色日志

默认使用纯文本（`TINYLOG_ENABLE_COLOR=0`），输出与 v0.3.0 一致。若终端支持 ANSI 转义序列，在编译 `src/tinylog.c` 时添加 `-DTINYLOG_ENABLE_COLOR=1`，不需要修改日志调用。仅在 `main.c` 中定义该宏不会改变库的输出。

例如在 PowerShell 中运行彩色示例：

```powershell
gcc -std=c99 -Wall -Wextra -Werror -pedantic -DTINYLOG_ENABLE_COLOR=1 -Iinclude src/tinylog.c examples/basic/main.c -o demo.exe
if ($LASTEXITCODE -eq 0) { .\demo.exe }
```

| 等级 | 颜色 | ANSI 前景色代码 |
| --- | --- | --- |
| DEBUG | 青色 | 36 |
| INFO | 绿色 | 32 |
| WARN | 黄色 | 33 |
| ERROR | 红色 | 31 |

仅等级标签（含方括号）着色，标签后立即重置样式。时间戳、文件位置和正文不着色。可同时设置 `TINYLOG_MIN_LEVEL` 过滤日志。输出到文件或不支持 ANSI 的串口工具时，请保留默认设置，避免写入转义字符。

## 性能测试与资源占用

在仓库根目录运行 `python bench/run.py`，比较无日志、编译期过滤、同步输出和裸机异步入队的耗时。使用 `python bench/run.py --arm` 还可分析 Cortex-M4 目标文件的 ROM 相关段、静态 RAM 和单函数栈帧。可选 `--freertos` 参数用于加入 FreeRTOS 资源对照。

[查看测试环境、复现命令和结果](bench/README.md)。主机耗时、模拟串口和未链接目标文件数据均不等同于实板测量。

## 兼容性与限制

1.x 承诺公开 C 接口的源码兼容性，不承诺跨工具链或跨配置的二进制兼容。v0.9.0 工程可以保留原调用和配置，替换配套的头文件与源文件后完整重编译。详见 [API 手册](docs/API.md)。

- 即使禁用标准输出，仍需要 C99 的 `snprintf` 和 `vsnprintf`。输出回调、时钟和最近一次写入状态为全局共享。
- 等级阈值在编译时确定，不支持运行时切换。
- 只有 FreeRTOS 模式支持多个任务同时写入。所有模式均不支持 ISR 日志，也不保证硬实时性。

## 路线图

| 版本 | 功能 | 状态 |
| --- | --- | --- |
| v0.1.0 | 四级日志、格式化输出、PC 示例 | 已实现 |
| v0.2.0 | 编译期日志等级过滤 | 已实现 |
| v0.3.0 | 文件名、行号、毫秒时间戳 | 已实现 |
| v0.4.0 | ANSI 彩色日志 | 已实现 |
| v0.5.0 | 自定义同步输出、PC 和 STM32F4 HAL 串口示例 | 已实现 |
| v0.6.0 | 环形缓冲区、异步输出 | 已实现 |
| v0.7.0 | FreeRTOS 多任务支持 | 已实现 |
| v0.8.0 | 日志模块分类过滤 | 已实现 |
| v0.9.0 | 性能测试、资源占用分析 | 已实现 |
| v1.0.0 | 稳定 API、双语文档、CMake 与回归测试 | 已实现 |

## 许可证

本项目使用 [MIT License](LICENSE)。
