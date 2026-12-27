#ifndef TINYLOG_H
#define TINYLOG_H

typedef enum {
    TINYLOG_LEVEL_DEBUG = 0,
    TINYLOG_LEVEL_INFO,
    TINYLOG_LEVEL_WARN,
    TINYLOG_LEVEL_ERROR
} tinylog_level_t;

/* Writes a line to stdout using printf-style formatting; not thread-safe. */
void tinylog_write(tinylog_level_t level, const char *format, ...);

#define LOG_DEBUG(...) tinylog_write(TINYLOG_LEVEL_DEBUG, __VA_ARGS__)
#define LOG_INFO(...)  tinylog_write(TINYLOG_LEVEL_INFO,  __VA_ARGS__)
#define LOG_WARN(...)  tinylog_write(TINYLOG_LEVEL_WARN,  __VA_ARGS__)
#define LOG_ERROR(...) tinylog_write(TINYLOG_LEVEL_ERROR, __VA_ARGS__)

#endif
