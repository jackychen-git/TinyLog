#ifndef TINYLOG_H
#define TINYLOG_H

#include <stddef.h>
#include <stdint.h>

/** Public source API version. Rebuild library and consumers together. */
#define TINYLOG_VERSION_MAJOR 1
#define TINYLOG_VERSION_MINOR 0
#define TINYLOG_VERSION_PATCH 0
#define TINYLOG_VERSION_STRING "1.0.0"

/** Severity of a record. Use TINYLOG_FILTER_* for preprocessor thresholds. */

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

/** Consume length bytes synchronously and return the number accepted.
 * Length includes the newline, not the trailing NUL. Do not retain data or
 * reenter the logger. A short write is a failure and is never retried. */
typedef size_t (*tinylog_output_t)(const char *data, size_t length, void *context);

/** Register an output and caller-owned context before starting producers.
 * NULL output restores stdout, or no sink if TINYLOG_ENABLE_STDOUT is 0. */
void tinylog_set_output(tinylog_output_t output, void *context);

typedef enum {
    TINYLOG_OK = 0,
    TINYLOG_TRUNCATED = 1,    /**< Record shortened, final newline preserved. */
    TINYLOG_FORMAT_ERROR = 2, /**< Formatter failed; no record submitted. */
    TINYLOG_OUTPUT_ERROR = 3, /**< Synchronous sink missing or failed. */
    TINYLOG_QUEUE_FULL = 4,   /**< New record rejected, queue unchanged. */
    TINYLOG_NOT_STARTED = 5   /**< FreeRTOS startup has not succeeded. */
} tinylog_status_t;

/** Global snapshot, initially TINYLOG_OK. Queued modes report enqueue status.
 * Filtered calls and subsequent delivery do not change this value. */
tinylog_status_t tinylog_last_status(void);

#if TINYLOG_ENABLE_ASYNC
/** Send up to budget records in FIFO order using the current output.
 * Returns records consumed, including failures. Zero budget does no work.
 * Single-context use only. The budget limits records, not execution time. */
size_t tinylog_process(size_t budget);
#endif

#if TINYLOG_ENABLE_FREERTOS
/** Call after registering callbacks, before starting the scheduler.
 * Returns 1 on success or if already started, 0 on failure. No ISR API. */
int tinylog_freertos_start(void);
#endif

#if TINYLOG_ENABLE_ASYNC || TINYLOG_ENABLE_FREERTOS
/** Queued records, excluding any already taken by the output task. */
size_t tinylog_pending(void);
/** New records rejected due to queue saturation, modulo 2^32. */
uint32_t tinylog_dropped(void);
/** Failed sends, including short writes, modulo 2^32. */
uint32_t tinylog_output_errors(void);
#endif

/** Milliseconds since startup, modulo 2^32. Must be safe for all producers. */
typedef uint32_t (*tinylog_clock_t)(void);
/** Register before logging. NULL restores the zero timestamp. */
void tinylog_set_clock(tinylog_clock_t clock_ms);

/** Unfiltered printf-style write with source location. Prefer LOG_* below. */
void tinylog_write_at(tinylog_level_t level, const char *file, unsigned long line,
                      const char *format, ...);

/** Unfiltered printf-style write without a timestamp or source location. */
void tinylog_write(tinylog_level_t level, const char *format, ...);

/** Unfiltered write. Pass a bracketed module label (e.g. "[ADC]") or NULL. */
void tinylog_write_module_at(tinylog_level_t level, const char *module_label,
                             const char *file, unsigned long line, const char *format, ...);

#ifdef TINYLOG_MODULE
#define TINYLOG_WRITE(level, ...) \
    tinylog_write_module_at(level, "[" TINYLOG_MODULE "]", __FILE__, __LINE__, __VA_ARGS__)
#else
#define TINYLOG_WRITE(level, ...) \
    tinylog_write_at(level, __FILE__, __LINE__, __VA_ARGS__)
#endif

/** LOG_DEBUG, LOG_INFO, LOG_WARN and LOG_ERROR accept printf arguments.
 * Filtered calls do not evaluate arguments. The library appends a newline.
 * Do not call from interrupts or from inside clock/output callbacks. */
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
