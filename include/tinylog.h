#ifndef TINYLOG_H
#define TINYLOG_H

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

/* Unfiltered write to stdout using printf-style formatting; not thread-safe. */
void tinylog_write(tinylog_level_t level, const char *format, ...);

#if (TINYLOG_MIN_LEVEL) <= TINYLOG_FILTER_DEBUG
#define LOG_DEBUG(...) tinylog_write(TINYLOG_LEVEL_DEBUG, __VA_ARGS__)
#else
#define LOG_DEBUG(...) ((void)0)
#endif

#if (TINYLOG_MIN_LEVEL) <= TINYLOG_FILTER_INFO
#define LOG_INFO(...) tinylog_write(TINYLOG_LEVEL_INFO, __VA_ARGS__)
#else
#define LOG_INFO(...) ((void)0)
#endif

#if (TINYLOG_MIN_LEVEL) <= TINYLOG_FILTER_WARN
#define LOG_WARN(...) tinylog_write(TINYLOG_LEVEL_WARN, __VA_ARGS__)
#else
#define LOG_WARN(...) ((void)0)
#endif

#define LOG_ERROR(...) tinylog_write(TINYLOG_LEVEL_ERROR, __VA_ARGS__)

#endif
