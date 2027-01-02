# TinyLog

[![CI](https://github.com/jackychen-git/TinyLog/actions/workflows/ci.yml/badge.svg)](https://github.com/jackychen-git/TinyLog/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

面向 POSIX / 嵌入式 Linux 的轻量 C99 日志库：内存预算可预测、无外部进程依赖、长日志不截断。
灵感来自 [pymumu/tinylog](https://github.com/pymumu/tinylog)，2.0 系列为全新 API 重写（旧 1.x 实现见 tag `v1.0.0`）。

> 当前状态：`2.0.0-dev`（M2）。同步文件 sink、按大小轮转、有界异步队列与背压策略、
> 运行时统计、fork 安全均已提供；多 sink、压缩等见[路线图](#路线图)。

## 特性（M2）

- C99 + POSIX（`pthread`、`open/write`、`fsync`），无第三方依赖。
- 线程安全的同步或异步文件 sink：`O_APPEND` 追加写，`tl_flush()` 执行 `fsync`。
- 有界异步队列（`queue_bytes` 内存预算，单消费者后台线程）：
  - `TL_QUEUE_BLOCK`：队列满时等待可用空间，`block_timeout_ms` 可设超时；
  - `TL_QUEUE_DROP`：队列满时丢弃新记录；
  - `TL_QUEUE_OVERWRITE`：队列满时覆盖最旧记录；
  - 单条记录本身超过 `queue_bytes` 时三种策略都整条丢弃，不截断、不超预算。
- `tl_get_stats()`：记录写入数/字节数、丢弃数、错误数、flush 次数、队列占用与高水位。
- fork 安全：子进程不再使用父进程的 worker，并把该 logger 切换为同步写入，
  丢弃子进程继承的队列副本（父进程的队列由父进程 worker 写完），无重复行、无死锁。
- 自动创建日志文件的父目录；文件权限可配置（默认 `0640`）。
- 按大小轮转：归档为 `app.log.1`（最新）… `app.log.N`（最旧），`max_files` 控制保留份数，`0` 表示全部保留。
- 单条日志不截断：超过内部栈缓冲（640 字节）自动改用堆缓冲完整输出。
- 运行时级别过滤（`tl_set_level`），`tl_enabled()` 供热点路径快速判断。
- 行格式固定、易解析：`[YYYY-MM-DD HH:MM:SS.mmm][LEVEL][file.c:line func] message`。
- CMake 安装与导出：`find_package(TinyLog)` + `TinyLog::tinylog`，同时提供 pkg-config 文件。
- 7 个单元测试、示例、CI（gcc/clang + ASan/UBSan + TSan）。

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

详细设计与对 pymumu/tinylog 的改进分析见 [docs/design-proposal.md](docs/design-proposal.md)。

## 路线图

- **M1**：仓库骨架、公共头、同步文件 sink、大小轮转、单测与 CI。
- **M2（当前）**：有界异步队列、背压/丢弃/覆盖策略、统计信息、fork 安全与并发/队列/fork 测试。
- **M3**：多 sink、内置可选压缩、明确多进程语义、基准报告。
- **M4**：1.x `tlog_*` 兼容 shim、中英文档完善、v2.0.0 发布。

## 许可证

[MIT](LICENSE)
