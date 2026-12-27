# TinyLog 1.x · API 手册 / API reference

[中文指南](../README.md) · [English guide](../README.en.md) · [tinylog.h](../include/tinylog.h)

## 兼容策略 / Compatibility

1.x 保持文档列出的 C99 调用、类型、既有枚举值及配置语义的源码兼容。补丁版修复问题，次版本可增加向后兼容的接口，破坏性变更留到下一个主版本。头文件和库必须使用同一版本、相同的公共配置重新编译。内部辅助宏 `TINYLOG_WRITE`、`TINYLOG_LEVEL_ENABLED`、私有符号、示例和测试工具不属于稳定 API。

1.x preserves source compatibility for the documented C API, existing enum values and configuration semantics. Patches fix defects, minor versions may add compatible features, and breaking changes require a new major version. Rebuild library and consumers together. Binary compatibility, internal helpers, examples, exact resource use and machine-parseable log text are not guaranteed.

| 版本宏 / Version macro | v1.0.0 |
| --- | --- |
| `TINYLOG_VERSION_MAJOR` | `1` |
| `TINYLOG_VERSION_MINOR` | `0` |
| `TINYLOG_VERSION_PATCH` | `0` |
| `TINYLOG_VERSION_STRING` | `"1.0.0"` |

## 配置 / Build configuration

以下为 C 预处理器取值。CMake 的开关用 `ON` 和 `OFF`。除模块设置外，所有编译单元应采用相同的公共配置。Define public settings consistently across translation units. Module settings belong in each source file before its first direct or indirect inclusion of `tinylog.h`.

| 宏 / Macro | 默认 / Default | 约束与含义 / Contract |
| --- | --- | --- |
| `TINYLOG_MIN_LEVEL` | `TINYLOG_FILTER_DEBUG` | Global floor: `TINYLOG_FILTER_DEBUG` (1), `TINYLOG_FILTER_INFO` (2), `TINYLOG_FILTER_WARN` (3), `TINYLOG_FILTER_ERROR` (4) |
| `TINYLOG_MODULE` | 未定义 / unset | String literal without brackets, e.g. `"ADC"` |
| `TINYLOG_MODULE_MIN_LEVEL` | Global floor | Same four thresholds or `TINYLOG_FILTER_OFF` (5); stricter floor wins |
| `TINYLOG_ENABLE_COLOR` | `0` | `1`: ANSI color on the severity label only |
| `TINYLOG_ENABLE_STDOUT` | `1` | `0`: no fallback; register a sink |
| `TINYLOG_BUFFER_SIZE` | `256` | At least 64 bytes, including prefix, LF and NUL |
| `TINYLOG_ENABLE_ASYNC` | `0` | `1`: bare-metal FIFO; incompatible with FreeRTOS mode |
| `TINYLOG_ENABLE_FREERTOS` | `0` | `1`: static queue and consumer task instead of the FIFO |
| `TINYLOG_QUEUE_DEPTH` | `8` | At least one complete record, queued modes only |
| `TINYLOG_TASK_STACK_DEPTH` | `512` | FreeRTOS task stack in `StackType_t` units, not bytes; size for the port and sink |
| `TINYLOG_TASK_PRIORITY` | `1` | FreeRTOS priority from 0 to `configMAX_PRIORITIES - 1` |

## 日志入口 / Logging

```c
LOG_DEBUG("ADC value: %d", sample);
LOG_INFO("System started");
LOG_WARN("%s", external_text);
LOG_ERROR("Sensor read failed");
```

应用优先使用以上宏。宏自动捕获调用点并追加换行。过滤在预处理时完成，被过滤参数不求值。`tinylog_level_t` 的枚举值与编译期阈值不同，不可混用。日志格式串必须有效，参数类型须匹配，不应将外部文本直接用作格式串。

Prefer macros for source location and filtering. Filtered arguments are not evaluated. Supply valid printf arguments; use `"%s"` for external text. `tinylog_level_t` is a runtime severity: `TINYLOG_LEVEL_DEBUG=0`, `TINYLOG_LEVEL_INFO=1`, `TINYLOG_LEVEL_WARN=2`, `TINYLOG_LEVEL_ERROR=3`. It is **not** a preprocessor threshold.

```c
void tinylog_write(tinylog_level_t level, const char *format, ...);
void tinylog_write_at(tinylog_level_t level, const char *file,
                      unsigned long line, const char *format, ...);
void tinylog_write_module_at(tinylog_level_t level, const char *module_label,
                             const char *file, unsigned long line,
                             const char *format, ...);
```

三个函数都绕过编译期过滤。`tinylog_write` 只输出等级和正文。带位置的接口取路径最后一段，`module_label` 需要包含方括号，例如 `"[ADC]"`。`file == NULL` 使用简短格式。

All three functions bypass compile-time filtering. `tinylog_write` emits only severity and message. The other two use the basename of `file`; a null file selects the short format. Pass `"[ADC]"` or `NULL` as the explicit module label. Byte truncation preserves the final LF but may split UTF-8. With the default capacity the sink receives at most 255 bytes.

## 时钟与输出 / Clock and sink

```c
typedef uint32_t (*tinylog_clock_t)(void);
void tinylog_set_clock(tinylog_clock_t clock_ms);
typedef size_t (*tinylog_output_t)(const char *data, size_t length, void *context);
void tinylog_set_output(tinylog_output_t output, void *context);
```

- 时钟返回启动后毫秒数，32 位回绕。时间戳最小宽度为八位。`tinylog_set_clock(NULL)` 恢复全零。Clock values are captured at formatting time; the callback must be safe for every producer.
- `length` 含末尾 LF，不含终止 NUL。必须按长度消费，不要依赖 `strlen`。Return the number of bytes accepted. A mismatch is a failure, with no retry. The pointer expires on return; copy before asynchronous DMA.
- `context` 由调用方持有，使用期间必须有效。`tinylog_set_output(NULL, NULL)` 恢复默认输出。The current sink is selected at delivery time. Drain the bare-metal queue before switching if previous records belong to the old device.
- 禁止在回调中重入或在 ISR 中调用。Do not call from interrupts or reenter from callbacks. Only FreeRTOS mode supports concurrent producers. Configure callbacks before starting tasks and keep them fixed.

## 队列 / Queued modes

| 接口 / API | 可用模式 / Availability | 行为 / Behavior |
| --- | --- | --- |
| `size_t tinylog_process(size_t budget)` | 裸机异步 / FIFO | Consume up to `budget` records, including failed sends. Returns count removed. Zero does nothing. |
| `int tinylog_freertos_start(void)` | FreeRTOS | Call before starting the scheduler. Returns 1 on success or if already started, 0 on failure. Requires `configSUPPORT_STATIC_ALLOCATION=1`. |
| `size_t tinylog_pending(void)` | 两种队列 / Both | Records waiting, excluding a record already taken by the output task. Not a device flush. |
| `uint32_t tinylog_dropped(void)` | 两种队列 / Both | New records rejected because the queue was full. |
| `uint32_t tinylog_output_errors(void)` | 两种队列 / Both | Delivery failures, including short writes. Both counters wrap modulo 2^32. |

裸机模式由主循环主动发送，预算限制条数而非耗时。FreeRTOS 模式由专用任务串行发送。队满时丢新日志，不覆盖旧日志。异步模式仍有格式化开销，不保证实时性。Bare-metal draining can block in the sink. FreeRTOS producers use zero queue wait, but still format and copy records; configure a reentrant C library and adequate stacks. Neither mode provides a hard real-time guarantee.

## 写入结果 / Write status

`tinylog_status_t tinylog_last_status(void)` 返回全局最近一次未过滤写入的状态，初始值为 `TINYLOG_OK`。Global snapshot, not a per-task result. Queued modes report admission, not subsequent delivery; draining does not overwrite it.

| 值 | 枚举值 / Constant | 含义 / Meaning |
| ---: | --- | --- |
| 0 | `TINYLOG_OK` | 完整发送或入队 / Accepted in full |
| 1 | `TINYLOG_TRUNCATED` | 截断后发送或入队 / Accepted after truncation |
| 2 | `TINYLOG_FORMAT_ERROR` | 格式化失败 / No record submitted |
| 3 | `TINYLOG_OUTPUT_ERROR` | 同步发送失败 / Missing sink or byte count mismatch, overrides truncation |
| 4 | `TINYLOG_QUEUE_FULL` | 队满 / New record rejected |
| 5 | `TINYLOG_NOT_STARTED` | FreeRTOS 未启动 / No successful start yet |
