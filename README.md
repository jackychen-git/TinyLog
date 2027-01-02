# TinyLog

[![CI](https://github.com/jackychen-git/TinyLog/actions/workflows/ci.yml/badge.svg)](https://github.com/jackychen-git/TinyLog/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

面向 POSIX / 嵌入式 Linux 的轻量 C99 日志库：内存预算可预测、无外部进程依赖、长日志不截断。
灵感来自 [pymumu/tinylog](https://github.com/pymumu/tinylog)，2.0 系列为全新 API 重写（旧 1.x 实现见 tag `v1.0.0`）。

> 当前状态：`2.0.0-dev`（M1）。已提供同步文件 sink 与按大小轮转；异步队列、压缩、多 sink 等见[路线图](#路线图)。

## 特性（M1）

- C99 + POSIX（`pthread`、`open/write`、`fsync`），无第三方依赖。
- 线程安全的同步文件 sink：`O_APPEND` 追加写，`tl_flush()` 执行 `fsync`。
- 自动创建日志文件的父目录；文件权限可配置（默认 `0640`）。
- 按大小轮转：归档为 `app.log.1`（最新）… `app.log.N`（最旧），`max_files` 控制保留份数，`0` 表示全部保留。
- 单条日志不截断：超过内部栈缓冲（640 字节）自动改用堆缓冲完整输出。
- 运行时级别过滤（`tl_set_level`），`tl_enabled()` 供热点路径快速判断。
- 行格式固定、易解析：`[YYYY-MM-DD HH:MM:SS.mmm][LEVEL][file.c:line func] message`。
- CMake 安装与导出：`find_package(TinyLog)` + `TinyLog::tinylog`，同时提供 pkg-config 文件。
- 4 个单元测试、示例、CI（gcc/clang + ASan/UBSan + TSan）。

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

- 所有格式化在调用线程内完成，最终由互斥锁序列化写入，保证多行记录不交错。
- 轮转时先关闭当前文件，再重命名归档并重新打开新文件；日志记录不会出现半行。
- 单条记录大于 `max_size` 时仍完整写入当前文件，下一条记录到来时再触发轮转。
- 归档编号：数字越小越新；`max_files > 0` 时超出保留份数的归档会被删除。

详细设计与对 pymumu/tinylog 的改进分析见 [docs/design-proposal.md](docs/design-proposal.md)。

## 路线图

- **M1（当前）**：仓库骨架、公共头、同步文件 sink、大小轮转、单测与 CI。
- **M2**：有界异步队列、背压/丢弃策略、统计信息、fork 安全。
- **M3**：多 sink、内置可选压缩、明确多进程语义、基准报告。
- **M4**：1.x `tlog_*` 兼容 shim、中英文档完善、v2.0.0 发布。

## 许可证

[MIT](LICENSE)
