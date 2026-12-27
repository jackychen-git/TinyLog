# TinyLog

TinyLog 是一个面向嵌入式开发的轻量级 C99 日志库。用统一的日志宏替代散落的 `printf` 调用，可在编译时过滤低等级日志。保留的日志输出到标准输出（`stdout`），带等级前缀，自动追加换行。不需要初始化，也不依赖第三方库。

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

预期输出：

```text
[DEBUG] ADC value: 2048
[INFO ] System started
[WARN ] Temperature too high
[ERROR] Sensor read failed
```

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

低于阈值的日志宏在预处理时展开为 `((void)0)`；不会格式化、不会输出，也不会求值参数。不要在日志参数中执行业务需要的操作（例如自增或读取传感器）。过滤只对四个日志宏生效，直接调用 `tinylog_write` 会绕过过滤。

## v0.2.0 的限制

- 依赖 C 标准库的 `stdio`。裸机工程需要自行配置 `stdout` 重定向；这一版没有随附芯片或串口适配器。
- 暂不提供运行时等级切换、文件名、行号和时间戳。
- 输出是同步的，底层 I/O 可能阻塞；不保证并发日志逐行完整，也不适合在中断或硬实时路径中调用。

## 路线图

| 版本 | 功能 | 状态 |
| --- | --- | --- |
| v0.1.0 | 四级日志、格式化输出、PC 示例 | 已实现 |
| v0.2.0 | 编译期日志等级过滤 | 已实现 |
| v0.3.0 | 文件名、行号、时间戳 | 计划中 |
| v0.4.0 | ANSI 彩色日志 | 计划中 |
| v0.5.0 | 自定义输出接口、多平台适配 | 计划中 |
| v0.6.0 | 环形缓冲区、异步输出 | 计划中 |
| v0.7.0 | FreeRTOS 多任务支持 | 计划中 |
| v0.8.0 | 日志模块分类过滤 | 计划中 |
| v0.9.0 | 性能测试、资源占用分析 | 计划中 |
| v1.0.0 | 稳定 API、完整文档及示例 | 计划中 |

## 许可证

本项目使用 [MIT License](LICENSE)。
