#include "tinylog.h"

#include <stdarg.h>
#include <stdio.h>

static tinylog_clock_t uptime_ms;

void tinylog_set_clock(tinylog_clock_t clock_ms)
{
    uptime_ms = clock_ms;
}

static const char *tinylog_basename(const char *path)
{
    const char *name = path;

    for (; *path != '\0'; ++path) {
        if (*path == '/' || *path == '\\') {
            name = path + 1;
        }
    }
    return name;
}

#if TINYLOG_ENABLE_COLOR
#define TINYLOG_LABEL(color, text) "\x1b[" color "m" text "\x1b[0m"
#else
#define TINYLOG_LABEL(color, text) text
#endif

static const char *tinylog_level_label(tinylog_level_t level)
{
    switch (level) {
    case TINYLOG_LEVEL_DEBUG: return TINYLOG_LABEL("36", "[DEBUG]");
    case TINYLOG_LEVEL_INFO:  return TINYLOG_LABEL("32", "[INFO ]");
    case TINYLOG_LEVEL_WARN:  return TINYLOG_LABEL("33", "[WARN ]");
    case TINYLOG_LEVEL_ERROR: return TINYLOG_LABEL("31", "[ERROR]");
    default:                 return "[UNKWN]";
    }
}

static void tinylog_vwrite(tinylog_level_t level, const char *file,
                           unsigned long line, const char *format, va_list args)
{
    if (file != NULL) {
        uint32_t now = uptime_ms != NULL ? uptime_ms() : 0;
        printf("[%08lu]%s[%s:%lu] ", (unsigned long)now,
               tinylog_level_label(level), tinylog_basename(file), line);
    } else {
        printf("%s ", tinylog_level_label(level));
    }
    vprintf(format, args);
    putchar('\n');
}

void tinylog_write_at(tinylog_level_t level, const char *file, unsigned long line,
                      const char *format, ...)
{
    va_list args;

    va_start(args, format);
    tinylog_vwrite(level, file, line, format, args);
    va_end(args);
}

void tinylog_write(tinylog_level_t level, const char *format, ...)
{
    va_list args;

    va_start(args, format);
    tinylog_vwrite(level, NULL, 0, format, args);
    va_end(args);
}
