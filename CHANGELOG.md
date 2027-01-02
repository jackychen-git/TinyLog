# TinyLog 更新记录 / Changelog

## v2.0.0 — M4（正式发布）

### 新增

- 1.x `tlog_*` 兼容 shim：新增兼容头 `include/tlog.h` 与 `src/tlog_compat.c`（已编入
  `libtinylog`），支持 `tlog_init`/`tlog_exit`、`tlog_open`/`tlog_close`、
  `tlog_ext`/`tlog_vext`、`tlog_printf`/`tlog_vprintf`、`tlog_write`/`tlog_write_log`、
  级别与屏幕/文件/归档设置、流输出回调、root 全局输出回调、自定义格式化回调、
  `tlog_localtime`、`tlog_stdout_with_color` 以及 C++ `Tlog`/`TlogOut` 流式宏。
- 旧 1.x 标志映射：`TLOG_NONBLOCK`→队列丢弃，`TLOG_MULTI_WRITE`→共享文件，
  `TLOG_SCREEN`/`TLOG_SCREEN_COLOR`→控制台/颜色，`TLOG_NOCOMPRESS`→不压缩，
  未指定时在 zlib 可用时启用 gzip 归档。
- 新增 `docs/compat-1x.md`（参数对照与差异说明）与 `tests/test_compat.c`
  （级别过滤、原始/格式化写、流/全局回调、自定义格式化、重命名、默认 gzip 归档）。

### 变更

- `TL_VERSION_STRING` 从 `2.0.0-dev` 定为 `2.0.0`；项目进入正式发布状态。
- README 中英文补齐兼容 shim 章节与差异说明；CMake 构建加入 `tlog_compat.c` 与第 11 个测试。

### 已知差异

- `TLOG_NOTICE` 记为 `INFO`；控制台输出走 stderr；`TLOG_SEGMENT`、
  `TLOG_FORMAT_NO_PREFIX` 与 early printf 输出被忽略；归档权限参数被忽略。
- `tlog_set_logfile`、`tlog_setlogscreen`、`tlog_logcount`、`tlog_set_permission`
  通过 flush 并重新打开实现，不应与并发日志写入同时调用。

---

## v2.0.0 — M3

### 新增

- 多 sink：`TL_FLAG_CONSOLE`（stderr）、`TL_FLAG_CONSOLE_COLOR`（ANSI 级别颜色）与
  `tl_config.callback` / `userdata` 回调 sink；同一 logger 的 sink 按记录顺序分发，
  异步模式下统一在 worker 线程执行。
- 可选 gzip 归档压缩：`TL_FLAG_COMPRESS`，CMake 自动探测 zlib；轮转生成标准 `path.N.gz`
  （`zcat` 可读），不依赖外部 gzip 进程；未链接 zlib 时开启返回 `-ENOTSUP`。
- 多进程文件语义：`TL_FLAG_PROCESS_SUFFIX`（每进程 `path.<pid>`）、
  `TL_FLAG_SHARED_FILE`（基于 `path.lock` 的 `flock` + inode 变化重开，
  多进程共享同一文件并安全轮转，要求各进程配置一致）。
- 基准程序 `bench/bench.c` 与报告 `docs/benchmark.md`（`-DTINYLOG_BUILD_BENCH=ON`）。
- 新增 3 个测试：`test_sink`（回调/控制台/颜色/异步分发/进程后缀）、
  `test_compress`（gzip 归档、保留份数、同步/异步压缩）、
  `test_multiproc`（两进程共享文件并发轮转不丢不重、每进程后缀）。

### 变更

- `tl_config` 末尾新增 `flags`、`callback`、`userdata`，`TL_CONFIG_DEFAULT_INIT` 已更新。
- `tl_flush()` 在共享文件模式下先对活动文件做 inode 刷新再 `fsync`。
- `tinylog.pc` 的 `Libs.private` 在启用 zlib 时包含 `-lz`；CMake 导出包按需 `find_dependency(ZLIB)`。

---

## v2.0.0 — M2

### 新增

- 有界异步队列：`tl_config` 新增 `queue_bytes`（0 = 保持同步写入，默认）、
  `queue_mode`（`TL_QUEUE_BLOCK` / `TL_QUEUE_DROP` / `TL_QUEUE_OVERWRITE`）与
  `block_timeout_ms`。单消费者 worker 成批写入，队列预算严格按字节限制；
  单条记录本身超过 `queue_bytes` 时整条丢弃并返回 `-EAGAIN`，不截断。
- `tl_get_stats()` 与 `tl_stats`：`written`、`bytes_written`、`dropped`、`errors`、
  `flushes`、`queued_bytes`、`queued_records`、`queue_bytes`、`queue_high_water`。
- `tl_flush()` 在异步模式下等待队列排空并完成 worker 当前批次后再 `fsync`；
  `tl_close()` 排空后退出 worker。
- fork 安全：`pthread_atfork` 冻结并重建 logger 锁；子进程首次使用 logger 时丢弃
  继承的队列副本并切换为同步写入（父进程 worker 继续写完自己的队列），无重复行、无死锁。
- 新增 3 个测试：`test_async`（异步基本/统计/超大记录/多线程）、
  `test_queue`（基于 FIFO 的 DROP / BLOCK 超时 / OVERWRITE 确定性溢出测试）、
  `test_fork`（异步 + 同步 logger 的 fork 写入）。

### 变更

- 同步模式下写入错误与 flush 也会计入统计。
- 异步模式下 `tl_log` 的返回值：成功入队 0；被丢弃 `-EAGAIN`；logger 正在关闭 `-ECANCELED`。

---

## v2.0.0 — M1

按 [docs/design-proposal.md](docs/design-proposal.md) 的改进设计重写。2.x 与 1.x API 不兼容；
1.x 旧实现保留在 tag `v1.0.0` 及更早的 tag 中（见文末历史记录）。

### 新增

- 全新实例化 API：`tl_open` / `tl_close` / `tl_flush` / `tl_log` / `tl_vlog` /
  `tl_set_level` / `tl_get_level` / `tl_enabled` / `tl_level_name`，以及
  `tl_debug`、`tl_info`、`tl_warn`、`tl_error`、`tl_fatal` 便捷宏。
- 同步文件 sink：`O_APPEND` 追加写、自动创建父目录、文件权限可配（默认 `0640`）、
  `pthread` 互斥保证线程安全、`tl_flush` 执行 `fsync`。
- 按大小轮转：归档为 `app.log.1`（最新）… `app.log.N`（最旧），`max_files`
  控制保留份数，`0` 表示全部保留。
- 单条日志不截断：超过内部栈缓冲的记录自动扩容并完整输出。
- 行格式：`[YYYY-MM-DD HH:MM:SS.mmm][LEVEL][file.c:line func] message`。
- CMake 安装/导出（`find_package(TinyLog)`、`TinyLog::tinylog`）与 pkg-config 文件。
- 4 个单测（文件 sink、级别过滤、轮转、多线程完整性）、示例，以及
  CI（gcc/clang + ASan/UBSan + TSan）。

### 计划

- 已全部完成，见 M4 正式发布。

---

以下为 1.x 旧实现的历史记录（tag `v1.0.0`）：

## [v1.0.0](https://github.com/jackychen-git/TinyLog/releases/tag/v1.0.0)

首个稳定版。First stable source API release.

- 明确 1.x 源码兼容策略、公开接口和版本宏；保留 v0.9.0 的调用方式、枚举值和默认日志格式。
- 新增 CMake 静态库目标 `TinyLog::tinylog`、可选示例与八项主机回归测试。
- 新增 GitHub Actions 的 GCC / Clang 构建和测试矩阵。
- 补齐[中文](README.md)、[English](README.en.md) 和 [API 手册](docs/API.md)。
- 升级：原有工程无须改写日志调用。使用配套的头文件和源文件重新编译；两种排队模式仍然互斥，不支持 ISR 调用。

## 0.x 开发版本 / Development releases

| 标签 | 主要变化 |
| --- | --- |
| [v0.9.0](https://github.com/jackychen-git/TinyLog/tree/v0.9.0) | 主机性能基准与 Cortex-M4 目标文件资源分析 |
| [v0.8.0](https://github.com/jackychen-git/TinyLog/tree/v0.8.0) | 模块标识与编译期独立阈值 |
| [v0.7.0](https://github.com/jackychen-git/TinyLog/tree/v0.7.0) | FreeRTOS 静态队列与专用日志任务 |
| [v0.6.0](https://github.com/jackychen-git/TinyLog/tree/v0.6.0) | 裸机异步 FIFO、处理预算与丢弃统计 |
| [v0.5.0](https://github.com/jackychen-git/TinyLog/tree/v0.5.0) | 输出回调、截断和错误状态、STM32F4 UART 示例 |
| [v0.4.0](https://github.com/jackychen-git/TinyLog/tree/v0.4.0) | 可选 ANSI 等级颜色 |
| [v0.3.0](https://github.com/jackychen-git/TinyLog/tree/v0.3.0) | 毫秒时间戳和调用位置 |
| [v0.2.0](https://github.com/jackychen-git/TinyLog/tree/v0.2.0) | 编译期最低等级过滤 |
| [v0.1.0](https://github.com/jackychen-git/TinyLog/tree/v0.1.0) | 基础 C99 四级日志与 PC 示例 |
