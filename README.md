# TinyLog

TinyLog 是一个面向嵌入式开发的轻量级 C99 日志库。用统一的日志宏替代散落的 `printf` 调用，可在编译时过滤低等级日志。保留的日志输出到标准输出（`stdout`），带毫秒时间戳、等级、调用处的文件名和行号，自动追加换行。不依赖第三方库。

## 快速开始

在项目根目录编译并运行示例。使用支持 C99 的编译器，例如 GCC 或 Clang（使用 Clang 时将命令中的 `gcc` 改为 `clang`）。

**Windows（PowerShell）**

```powershell
gcc -std=c99 -Wall -Wextra -Werror -pedantic -Iinclude src/tinylog.c examples/basic/main.c -o demo.exe
if ($LASTEXITCODE -eq 0) { .\demo.exe }
```

**Linux / macOS**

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

- 每条保留的宏日志读取一次时钟。回调应快速返回，不要在回调中再次记录日志。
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

低于阈值的日志宏在预处理时展开为 `((void)0)`；不会格式化、不会输出，也不会求值参数。不要在日志参数中执行业务需要的操作（例如自增或读取传感器）。被过滤的日志不会读取时钟。过滤只对四个日志宏生效，直接调用 `tinylog_write` 或 `tinylog_write_at` 会绕过过滤。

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

## v0.4.0 的限制

- 依赖 C 标准库的 `stdio`。裸机工程需要自行配置 `stdout` 重定向；这一版没有随附芯片或串口适配器。
- 等级阈值在编译时确定，不支持运行时切换。
- 输出是同步的，底层 I/O 可能阻塞；不保证并发日志逐行完整，也不适合在中断或硬实时路径中调用。

## 路线图

| 版本 | 功能 | 状态 |
| --- | --- | --- |
| v0.1.0 | 四级日志、格式化输出、PC 示例 | 已实现 |
| v0.2.0 | 编译期日志等级过滤 | 已实现 |
| v0.3.0 | 文件名、行号、毫秒时间戳 | 已实现 |
| v0.4.0 | ANSI 彩色日志 | 已实现 |
| v0.5.0 | 自定义输出接口、多平台适配 | 计划中 |
| v0.6.0 | 环形缓冲区、异步输出 | 计划中 |
| v0.7.0 | FreeRTOS 多任务支持 | 计划中 |
| v0.8.0 | 日志模块分类过滤 | 计划中 |
| v0.9.0 | 性能测试、资源占用分析 | 计划中 |
| v1.0.0 | 稳定 API、完整文档及示例 | 计划中 |

## 许可证

本项目使用 [MIT License](LICENSE)。
