# TinyLog 更新记录 / Changelog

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
