# 1.x `tlog_*` 兼容 shim

TinyLog 2.x 自带一个可选的兼容头 `<tlog.h>` 和 `src/tlog_compat.c`（已编入
`libtinylog`），让按 [pymumu/tinylog](https://github.com/pymumu/tinylog) 1.x
`tlog_*` 接口写的 C/C++ 源码无需改写即可编译运行。

```c
#include <tlog.h>

if (tlog_init("/var/log/app.log", 10 * 1024 * 1024, 5, 0, TLOG_NOCOMPRESS) != 0)
    return -1;
tlog_info("started, pid=%d", (int)getpid());
tlog_log *audit = tlog_open("/var/log/audit.log", 1024 * 1024, 3, 0, TLOG_NOCOMPRESS);
tlog_printf(audit, "user %s logged in", "alice");
tlog_close(audit);
tlog_exit();
```

链接方式不变（`-ltinylog` / CMake `TinyLog::tinylog`），C++ 下也可继续使用
`tlog_info << "value=" << x;` 与 `tlog_out(stream) << ...`。

## 参数映射

| 1.x 参数 | 2.x 行为 |
| --- | --- |
| `tlog_init` / `tlog_open` 的 `logfile` | 传给 `tl_open`；父目录自动创建 |
| `maxlogsize` | `max_size`；负数使用 50 MiB 默认值 |
| `maxlogcount` | `max_files`；`<= 0` 保留全部归档 |
| `buffsize` | 异步队列字节预算；`0` 使用 128 KiB 默认值，`0 < buffsize < 16384` 拒绝（与 1.x 一致） |
| `TLOG_NONBLOCK` | `TL_QUEUE_DROP`（默认 `TL_QUEUE_BLOCK`） |
| 未指定 `TLOG_NOCOMPRESS` | 在编译时找到 zlib 时启用 `TL_FLAG_COMPRESS`（`.gz` 归档）；否则自动退化为不压缩 |
| `TLOG_MULTI_WRITE` | `TL_FLAG_SHARED_FILE`（`flock` 多进程共享文件） |
| `TLOG_SCREEN` / `TLOG_SCREEN_COLOR` | `TL_FLAG_CONSOLE` / `TL_FLAG_CONSOLE_COLOR`（输出到 **stderr**，而非 1.x 的 stdout） |
| `TLOG_SUPPORT_FORK` | 始终安全：2.x 核心通过 `pthread_atfork` 处理 fork |
| `TLOG_SEGMENT`、`TLOG_FORMAT_NO_PREFIX` | 接受但忽略（2.x 记录格式固定带前缀） |
| `TLOG_DEBUG..TLOG_FATAL` | 映射到 `TL_DEBUG..TL_FATAL`；`TLOG_NOTICE` 记为 `INFO`；`TLOG_OFF` 关闭全部输出 |

默认级别与 1.x 相同为 `TLOG_INFO`，通过 `tlog_setlevel()` 修改；
`tlog_log_enabled(level)` 在 `level >= 当前级别` 且未关闭时返回 1。
`TLOG_NOCOMPRESS` 在未链接 zlib 的构建中无影响。

## 回调与格式化

- `tlog_reg_output_func(stream, cb)`：为流注册输出回调。设置后该流的
  `tlog_write` / `tlog_printf` 只调用回调，不再写文件；传 `NULL` 恢复写文件。
  不能对 root 注册（返回 -1，与 1.x 一致）。
- `tlog_reg_log_output_func(cb, priv)`：root 的全局输出回调；设置后
  `tlog_*` 日志只交付给回调，不再写文件；传 `NULL` 恢复。
- `tlog_reg_format_func(fn)`：自定义格式化函数，在调用上述输出回调前生效；
  仅影响回调路径（未设置输出回调时仍由 2.x 核心格式化）。传 `NULL` 恢复默认。
- 回调在调用线程执行（1.x shim 不改变核心的异步分发：如果原始流使用异步队列，
  记录仍由后台 worker 写文件；直接回调路径则在调用线程执行）。回调内不要
  递归调用同一日志接口。
- `tlog_set_early_printf` 及 early printf 回调仅记录参数，不产生提前输出。
- `tlog_set_logfile` / `tlog_rename_logfile` / `tlog_setlogscreen` /
  `tlog_logscreen` / `tlog_logcount` / `tlog_set_maxlog_count` /
  `tlog_set_permission`：通过安全地 flush 并重新打开底层 2.x logger 实现，
  会先落盘当前队列；不要在日志调用并发期间从其他线程切换目标文件。
  归档权限参数被忽略（2.x 统一使用文件权限）。

## 与原生 2.x API 的关系

兼容层只覆盖 1.x 的 `tlog_*` 符号与 `<tlog.h>`；新项目应直接使用
`<tinylog/tlog.h>` 的 `tl_*` 实例化 API，以获得多 sink、统计、队列策略、
可配置错误码等完整能力。`TL_VERSION_STRING` 为 `2.0.0`，兼容层与 2.x
共享同一版本号。
