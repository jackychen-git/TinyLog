# TinyLog

[![CI](https://github.com/jackychen-git/TinyLog/actions/workflows/ci.yml/badge.svg)](https://github.com/jackychen-git/TinyLog/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

面向 POSIX / 嵌入式 Linux 的轻量 C99 日志库：内存预算可预测、无外部进程依赖、长日志不截断。
灵感来自 [pymumu/tinylog](https://github.com/pymumu/tinylog)，2.0 系列为全新 API 重写（旧 1.x 实现见 tag `v1.0.0`）。

> 当前状态：`2.0.0`（M4 正式版）。同步/异步文件 sink、按大小轮转、有界队列与背压、统计、fork 安全、
> 多 sink（控制台/回调）、可选 gzip 归档压缩、多进程文件、基准报告与 1.x `tlog_*` 兼容 shim 均已提供。

## 特性（2.0.0）

- C99 + POSIX（`pthread`、`open/write`、`fsync`），无强制第三方依赖；可选 zlib 通过 CMake 自动探测。
- 线程安全的同步或异步文件 sink：`O_APPEND` 追加写，`tl_flush()` 执行 `fsync`。
- 有界异步队列（`queue_bytes` 内存预算，单消费者后台线程）：
  - `TL_QUEUE_BLOCK`：队列满时等待可用空间，`block_timeout_ms` 可设超时；
  - `TL_QUEUE_DROP`：队列满时丢弃新记录；
  - `TL_QUEUE_OVERWRITE`：队列满时覆盖最旧记录；
  - 单条记录本身超过 `queue_bytes` 时三种策略都整条丢弃，不截断、不超预算。
- 多 sink（`tl_config.flags` / `callback`）：
  - 文件（主 sink，始终启用）；
  - 控制台 `TL_FLAG_CONSOLE`（写 stderr），`TL_FLAG_CONSOLE_COLOR` 输出 ANSI 级别颜色；
  - 回调 `callback`：收到完整 NUL 结尾记录与级别（在写线程执行，需快速且不可重入）。
  同步模式在调用线程顺序分发，异步模式统一由 worker 分发，同一 logger 的各 sink 记录顺序一致。
- 可选 gzip 归档压缩 `TL_FLAG_COMPRESS`：轮转时在库内用 zlib 生成标准 `.gz`（`path.1.gz` …，`zcat` 可读），
  不依赖外部进程；以 `-DTINYLOG_BUILD_*` 或 CMake 未找到 zlib 时，启用该标志会返回 `-ENOTSUP`。
- 多进程语义：
  - `TL_FLAG_PROCESS_SUFFIX`：每进程独立文件 `path.<pid>`（推荐默认，无共享竞争）；
  - `TL_FLAG_SHARED_FILE`：显式共享同一文件，通过 `path.lock` 的 `flock` 协调写入与轮转，
    检测 inode 变化自动重开，各进程需使用相同的 `max_size`/`max_files`/`compress` 配置。
- `tl_get_stats()`：记录写入数/字节数、丢弃数、错误数、flush 次数、队列占用与高水位。
- fork 安全：子进程不再使用父进程的 worker，并把该 logger 切换为同步写入，
  丢弃子进程继承的队列副本（父进程的队列由父进程 worker 写完），无重复行、无死锁；
  共享文件模式的锁 fd 在子进程重建。
- 自动创建日志文件的父目录；文件权限可配置（默认 `0640`）。
- 按大小轮转：归档为 `app.log.1`（最新）… `app.log.N`（最旧），`max_files` 控制保留份数，`0` 表示全部保留。
- 单条日志不截断：超过内部栈缓冲（640 字节）自动改用堆缓冲完整输出。
- 运行时级别过滤（`tl_set_level`），`tl_enabled()` 供热点路径快速判断。
- 行格式固定、易解析：`[YYYY-MM-DD HH:MM:SS.mmm][LEVEL][file.c:line func] message`。
- 原生实例化 API（`tl_open`/`tl_log`/`tl_close`）与 1.x `tlog_*` 兼容 shim（`<tlog.h>`，详见 [docs/compat-1x.md](docs/compat-1x.md)）。
- CMake 安装与导出：`find_package(TinyLog)` + `TinyLog::tinylog`，同时提供 pkg-config 文件。
- 11 个单元测试、示例、基准程序与报告、CI（gcc/clang + ASan/UBSan + TSan）。

## 快速开始

```c
#include <tinylog/tlog.h>

int main(void)
{
    tl_config cfg = TL_CONFIG_DEFAULT_INIT;
    cfg.path = "app.log";
    cfg.max_size = 64 * 1024;  /* 超过 64 KiB 轮转 */
    cfg.max_files = 3;         /* 保留 app.log.1 ~ app.log.3 */
    cfg.level = TL_INFO;
    cfg.queue_bytes = 64 * 1024; /* 可选：64 KiB 有界异步队列；0 = 同步写入 */
    cfg.queue_mode = TL_QUEUE_BLOCK;
    cfg.block_timeout_ms = 100;   /* 队列满最多等 100 ms，超时丢弃并计入 dropped */
    cfg.flags = TL_FLAG_CONSOLE | TL_FLAG_PROCESS_SUFFIX; /* 可选：stderr + 每进程文件 */

    tl_logger *log = NULL;
    if (tl_open(&log, &cfg) != 0)
        return 1;

    tl_info(log, "server started on port %d", 8080);
    tl_warn(log, "disk usage is at %d%%", 81);
    tl_error(log, "code=%d msg=%s", 5, "sample error");
    tl_debug(log, "filtered out at INFO level");

    tl_close(log);
    return 0;
}
```

输出示例：

```text
[2026-01-02 15:44:00.123][INFO ][main.c:14 main] server started on port 8080
[2026-01-02 15:44:00.124][WARN ][main.c:15 main] disk usage is at 81%
[2026-01-02 15:44:00.124][ERROR][main.c:16 main] code=5 msg=sample error
```

直接用 gcc 编译：

```sh
cc -std=c99 -Iinclude examples/basic/main.c src/tlog.c -lpthread -o demo && ./demo
```

## API 摘要

| 接口 | 说明 |
| --- | --- |
| `tl_open(&log, &cfg)` | 打开 logger；失败返回负 errno 值 |
| `tl_close(log)` | `fsync`、关闭并释放；`tl_close(NULL)` 安全 |
| `tl_log(...)` / `tl_vlog(...)` | 写一条记录，成功（含被过滤）返回 0 |
| `tl_debug()` … `tl_fatal()` | 自动带上文件、行号、函数的便捷宏 |
| `tl_flush(log)` | `fsync` 落盘 |
| `tl_set_level()` / `tl_get_level()` | 运行时设置/查询最低级别（线程安全） |
| `tl_enabled(log, level)` | 该级别是否会被输出 |
| `tl_level_name(level)` | 级别名称字符串 |
| `tl_get_stats(log, &stats)` | 获取写入/丢弃/错误/flush 计数与队列占用、高水位 |
| `TL_FLAG_*` / `callback` / `userdata` | 多 sink（控制台/颜色/回调）、gzip 压缩、多进程文件模式 |

完整字段与语义见 [`include/tinylog/tlog.h`](include/tinylog/tlog.h) 中的注释。

## 构建与测试

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

安装（库、头文件、CMake 包配置与 `tinylog.pc`）：

```sh
cmake --install build --prefix /usr/local
```

在其他 CMake 工程中使用：

```cmake
find_package(TinyLog 2 REQUIRED)
target_link_libraries(app PRIVATE TinyLog::tinylog)
```

## 设计说明

- 同步模式（`queue_bytes == 0`）：格式化后直接加锁写入，多记录不交错。
- 异步模式（`queue_bytes > 0`）：格式化仍在调用线程完成；记录整条拷贝进有界队列，
  由单消费者 worker 成批取出写入（每批最多 64 条 / 64 KiB，内存预算之外最多再占一批）。
  队列满时按 `queue_mode` 处理；超预算或超时被丢弃的记录计入 `stats.dropped`，
  入队时返回 `-EAGAIN`。`tl_flush()` 等待队列排空后 `fsync`；`tl_close()` 排空后退出 worker。
- fork：`pthread_atfork` 在 fork 时冻结/重建各 logger 的锁；子进程第一次使用 logger 时
  丢弃继承的队列副本并切换为同步写入，`tl_close()` 不会 join 不存在的 worker。
- 轮转时先关闭当前文件，再重命名归档并重新打开新文件；日志记录不会出现半行。
- 单条记录大于 `max_size` 时仍完整写入当前文件，下一条记录到来时再触发轮转。
- 归档编号：数字越小越新；`max_files > 0` 时超出保留份数的归档会被删除。
- 开启 `TL_FLAG_COMPRESS` 时，当前文件先经 zlib 写成 `path.1.gz` 再删除原文件；旧归档按序号后移并保留各自的 `.gz` 后缀。压缩在写线程内完成（异步模式下不占用调用线程，但会占用 worker）。
- `TL_FLAG_SHARED_FILE` 下每次写入批次/单条写都持有 `path.lock` 的 `flock`，写入前比较活动文件 inode，发现被其他进程轮转则重新打开；轮转与重命名在同一把锁内完成。
- 基准结果见 [docs/benchmark.md](docs/benchmark.md)，由 `bench/bench.c` 生成（`-DTINYLOG_BUILD_BENCH=ON`）。

详细设计与对 pymumu/tinylog 的改进分析见 [docs/design-proposal.md](docs/design-proposal.md)。

## 1.x 兼容 shim

旧代码继续 `#include <tlog.h>` 并链接同一个 `libtinylog` 即可使用 1.x 的 `tlog_init`、
`tlog_open`、`tlog_printf`、`tlog_info` 等接口（C 与 C++ 流式宏都可用）。核心映射：
`TLOG_NONBLOCK`→丢弃策略、`TLOG_MULTI_WRITE`→共享文件、`TLOG_SCREEN*`→stderr 控制台、
默认级别 `TLOG_INFO`、默认启用 gzip 归档（无 zlib 时自动退化）。

主要差异（细节与新旧对照表见 [docs/compat-1x.md](docs/compat-1x.md)）：
- `TLOG_NOTICE` 记录为 `INFO`；控制台输出到 stderr 而非 stdout；`TLOG_SEGMENT` 与
  `TLOG_FORMAT_NO_PREFIX` 被忽略；`tlog_set_early_printf` 仅保存参数。
- 输出回调（`tlog_reg_output_func` / `tlog_reg_log_output_func`）接管记录后不再写文件；
  `tlog_reg_format_func` 仅在回调路径生效。
- `tlog_set_logfile`、`tlog_setlogscreen`、`tlog_logcount`、`tlog_set_permission` 通过
  flush 并重新打开底层 2.x logger 实现（不要在并发日志写入期间切换）；归档权限参数被忽略。
- 新项目建议直接使用 2.x 原生 API，功能更完整。

## 路线图

- **M1**：仓库骨架、公共头、同步文件 sink、大小轮转、单测与 CI。
- **M2**：有界异步队列、背压/丢弃/覆盖策略、统计信息、fork 安全与并发/队列/fork 测试。
- **M3**：多 sink（控制台/颜色/回调）、可选 zlib gzip 压缩归档、多进程文件语义、基准报告。
- **M4（已完成，v2.0.0）**：1.x `tlog_*` 兼容 shim、中英文档完善、版本号 2.0.0。

## 许可证

[MIT](LICENSE)
