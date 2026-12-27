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

#ifndef TINYLOG_MIN_LEVEL
#define TINYLOG_MIN_LEVEL TINYLOG_FILTER_DEBUG
#endif

#if (TINYLOG_MIN_LEVEL) < TINYLOG_FILTER_DEBUG || (TINYLOG_MIN_LEVEL) > TINYLOG_FILTER_ERROR
#error "TINYLOG_MIN_LEVEL must be one of TINYLOG_FILTER_DEBUG, TINYLOG_FILTER_INFO, TINYLOG_FILTER_WARN, TINYLOG_FILTER_ERROR"
#endif

/* Set to 1 when compiling tinylog.c for an ANSI-capable terminal. */
#ifndef TINYLOG_ENABLE_COLOR
#define TINYLOG_ENABLE_COLOR 0
#endif

#if (TINYLOG_ENABLE_COLOR) != 0 && (TINYLOG_ENABLE_COLOR) != 1
#error "TINYLOG_ENABLE_COLOR must be 0 or 1"
#endif

/* Stack buffer per call, including the trailing newline and NUL. */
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
    TINYLOG_OUTPUT_ERROR
} tinylog_status_t;

/* Status of the last non-filtered call. A short write takes precedence. */
tinylog_status_t tinylog_last_status(void);

/* Register an uptime clock before logging. NULL restores the zero timestamp. */
typedef uint32_t (*tinylog_clock_t)(void);
void tinylog_set_clock(tinylog_clock_t clock_ms);

/* Called by LOG_* with the caller's source location. */
void tinylog_write_at(tinylog_level_t level, const char *file, unsigned long line,
                      const char *format, ...);

/* Legacy unfiltered output without a timestamp or source location. */
void tinylog_write(tinylog_level_t level, const char *format, ...);

#if (TINYLOG_MIN_LEVEL) <= TINYLOG_FILTER_DEBUG
#define LOG_DEBUG(...) \
    tinylog_write_at(TINYLOG_LEVEL_DEBUG, __FILE__, __LINE__, __VA_ARGS__)
#else
#define LOG_DEBUG(...) ((void)0)
#endif

#if (TINYLOG_MIN_LEVEL) <= TINYLOG_FILTER_INFO
#define LOG_INFO(...) \
    tinylog_write_at(TINYLOG_LEVEL_INFO, __FILE__, __LINE__, __VA_ARGS__)
#else
#define LOG_INFO(...) ((void)0)
#endif

#if (TINYLOG_MIN_LEVEL) <= TINYLOG_FILTER_WARN
#define LOG_WARN(...) \
    tinylog_write_at(TINYLOG_LEVEL_WARN, __FILE__, __LINE__, __VA_ARGS__)
#else
#define LOG_WARN(...) ((void)0)
#endif

#define LOG_ERROR(...) \
    tinylog_write_at(TINYLOG_LEVEL_ERROR, __FILE__, __LINE__, __VA_ARGS__)

#endif
