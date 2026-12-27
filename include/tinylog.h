#ifndef TINYLOG_H
#define TINYLOG_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    TINYLOG_LEVEL_DEBUG = 0,
    TINYLOG_LEVEL_INFO,
    TINYLOG_LEVEL_WARN,
    TINYLOG_LEVEL_ERROR
} tinylog_level_t;

/* Preprocessor constants for TINYLOG_MIN_LEVEL. Keep zero invalid so an
 * undefined name in a build flag does not silently enable all logs. */
#define TINYLOG_FILTER_DEBUG 1
#define TINYLOG_FILTER_INFO  2
#define TINYLOG_FILTER_WARN  3
#define TINYLOG_FILTER_ERROR 4
#define TINYLOG_FILTER_OFF   5 /* Module-only: suppress even ERROR. */

#ifndef TINYLOG_MIN_LEVEL
#define TINYLOG_MIN_LEVEL TINYLOG_FILTER_DEBUG
#endif

#if (TINYLOG_MIN_LEVEL) < TINYLOG_FILTER_DEBUG || (TINYLOG_MIN_LEVEL) > TINYLOG_FILTER_ERROR
#error "TINYLOG_MIN_LEVEL must be one of TINYLOG_FILTER_DEBUG, TINYLOG_FILTER_INFO, TINYLOG_FILTER_WARN, TINYLOG_FILTER_ERROR"
#endif

/* Define these per translation unit before the first include of tinylog.h.
 * A module can tighten, but never relax, the global build threshold. */
#ifndef TINYLOG_MODULE_MIN_LEVEL
#define TINYLOG_MODULE_MIN_LEVEL TINYLOG_MIN_LEVEL
#endif

#if (TINYLOG_MODULE_MIN_LEVEL) < TINYLOG_FILTER_DEBUG || (TINYLOG_MODULE_MIN_LEVEL) > TINYLOG_FILTER_OFF
#error "TINYLOG_MODULE_MIN_LEVEL must be a TINYLOG_FILTER_* value from DEBUG through OFF"
#endif

#define TINYLOG_LEVEL_ENABLED(threshold) \
    ((threshold) >= (TINYLOG_MIN_LEVEL) && (threshold) >= (TINYLOG_MODULE_MIN_LEVEL))

/* Set to 1 when compiling tinylog.c for an ANSI-capable terminal. */
#ifndef TINYLOG_ENABLE_COLOR
#define TINYLOG_ENABLE_COLOR 0
#endif

#if (TINYLOG_ENABLE_COLOR) != 0 && (TINYLOG_ENABLE_COLOR) != 1
#error "TINYLOG_ENABLE_COLOR must be 0 or 1"
#endif

/* Set these consistently across the library and application. */
#ifndef TINYLOG_ENABLE_ASYNC
#define TINYLOG_ENABLE_ASYNC 0
#endif

#if (TINYLOG_ENABLE_ASYNC) != 0 && (TINYLOG_ENABLE_ASYNC) != 1
#error "TINYLOG_ENABLE_ASYNC must be 0 or 1"
#endif

#ifndef TINYLOG_ENABLE_FREERTOS
#define TINYLOG_ENABLE_FREERTOS 0
#endif

#if (TINYLOG_ENABLE_FREERTOS) != 0 && (TINYLOG_ENABLE_FREERTOS) != 1
#error "TINYLOG_ENABLE_FREERTOS must be 0 or 1"
#endif

#if TINYLOG_ENABLE_FREERTOS && TINYLOG_ENABLE_ASYNC
#error "Choose either the FreeRTOS task or the bare-metal async queue"
#endif

#if TINYLOG_ENABLE_FREERTOS
#ifndef TINYLOG_TASK_STACK_DEPTH
#define TINYLOG_TASK_STACK_DEPTH 512
#endif
#ifndef TINYLOG_TASK_PRIORITY
#define TINYLOG_TASK_PRIORITY 1
#endif
#endif

#if TINYLOG_ENABLE_ASYNC || TINYLOG_ENABLE_FREERTOS
#ifndef TINYLOG_QUEUE_DEPTH
#define TINYLOG_QUEUE_DEPTH 8
#endif

#if TINYLOG_QUEUE_DEPTH < 1
#error "TINYLOG_QUEUE_DEPTH must be at least 1"
#endif
#endif

/* Bytes per record, including the trailing newline and NUL. */
#ifndef TINYLOG_BUFFER_SIZE
#define TINYLOG_BUFFER_SIZE 256
#endif

#if TINYLOG_BUFFER_SIZE < 64
#error "TINYLOG_BUFFER_SIZE must be at least 64 to fit the colored level label"
#endif

/* Disable the fallback on targets without a stdout device. */
#ifndef TINYLOG_ENABLE_STDOUT
#define TINYLOG_ENABLE_STDOUT 1
#endif

#if (TINYLOG_ENABLE_STDOUT) != 0 && (TINYLOG_ENABLE_STDOUT) != 1
#error "TINYLOG_ENABLE_STDOUT must be 0 or 1"
#endif

/* Consume data synchronously and return bytes written. Length includes the
 * newline, not the trailing NUL. The buffer expires when the callback returns. */
typedef size_t (*tinylog_output_t)(const char *data, size_t length, void *context);

/* Caller owns context. NULL output restores the configured default. */
void tinylog_set_output(tinylog_output_t output, void *context);

typedef enum {
    TINYLOG_OK = 0,
    TINYLOG_TRUNCATED,
    TINYLOG_FORMAT_ERROR,
    TINYLOG_OUTPUT_ERROR,
    TINYLOG_QUEUE_FULL,
    TINYLOG_NOT_STARTED
} tinylog_status_t;

/* Global snapshot, not a per-task result. Queued modes report enqueue status. */
tinylog_status_t tinylog_last_status(void);

#if TINYLOG_ENABLE_ASYNC
/* Single-context use only. Send up to budget records in FIFO order via the
 * current output. Return records consumed, including failed writes. */
size_t tinylog_process(size_t budget);
#endif

#if TINYLOG_ENABLE_FREERTOS
/* Configure callbacks first, then call before starting the scheduler.
 * Returns 1 on success, 0 on failure. Task context only; no ISR API. */
int tinylog_freertos_start(void);
#endif

#if TINYLOG_ENABLE_ASYNC || TINYLOG_ENABLE_FREERTOS
/* Queue occupancy excludes any record already taken by the output task. */
size_t tinylog_pending(void);
/* Cumulative counts of rejected new records and failed sends, respectively. */
uint32_t tinylog_dropped(void);
uint32_t tinylog_output_errors(void);
#endif

/* Register an uptime clock before logging. NULL restores the zero timestamp. */
typedef uint32_t (*tinylog_clock_t)(void);
void tinylog_set_clock(tinylog_clock_t clock_ms);

/* Called by LOG_* with the caller's source location. */
void tinylog_write_at(tinylog_level_t level, const char *file, unsigned long line,
                      const char *format, ...);

/* Legacy unfiltered output without a timestamp or source location. */
void tinylog_write(tinylog_level_t level, const char *format, ...);

/* module_label includes the brackets; the compiler joins the literals. */
void tinylog_write_module_at(tinylog_level_t level, const char *module_label,
                             const char *file, unsigned long line, const char *format, ...);

#ifdef TINYLOG_MODULE
#define TINYLOG_WRITE(level, ...) \
    tinylog_write_module_at(level, "[" TINYLOG_MODULE "]", __FILE__, __LINE__, __VA_ARGS__)
#else
#define TINYLOG_WRITE(level, ...) \
    tinylog_write_at(level, __FILE__, __LINE__, __VA_ARGS__)
#endif

#if TINYLOG_LEVEL_ENABLED(TINYLOG_FILTER_DEBUG)
#define LOG_DEBUG(...) TINYLOG_WRITE(TINYLOG_LEVEL_DEBUG, __VA_ARGS__)
#else
#define LOG_DEBUG(...) ((void)0)
#endif

#if TINYLOG_LEVEL_ENABLED(TINYLOG_FILTER_INFO)
#define LOG_INFO(...) TINYLOG_WRITE(TINYLOG_LEVEL_INFO, __VA_ARGS__)
#else
#define LOG_INFO(...) ((void)0)
#endif

#if TINYLOG_LEVEL_ENABLED(TINYLOG_FILTER_WARN)
#define LOG_WARN(...) TINYLOG_WRITE(TINYLOG_LEVEL_WARN, __VA_ARGS__)
#else
#define LOG_WARN(...) ((void)0)
#endif

#if TINYLOG_LEVEL_ENABLED(TINYLOG_FILTER_ERROR)
#define LOG_ERROR(...) TINYLOG_WRITE(TINYLOG_LEVEL_ERROR, __VA_ARGS__)
#else
#define LOG_ERROR(...) ((void)0)
#endif

#endif
