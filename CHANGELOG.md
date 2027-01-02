# TinyLog 更新记录 / Changelog

## v2.0.0-dev — M1（开发中）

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

- M2：有界异步队列、背压策略、统计；M3：多 sink / 可选压缩 / 多进程语义；
  M4：1.x 兼容 shim 与 v2.0.0 正式版。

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
