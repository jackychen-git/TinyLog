#include "tinylog.h"

#include <stdarg.h>
#include <stdio.h>

static const char *tinylog_level_name(tinylog_level_t level)
{
    switch (level) {
    case TINYLOG_LEVEL_DEBUG: return "DEBUG";
    case TINYLOG_LEVEL_INFO:  return "INFO ";
    case TINYLOG_LEVEL_WARN:  return "WARN ";
    case TINYLOG_LEVEL_ERROR: return "ERROR";
    default:                 return "UNKWN";
    }
}

void tinylog_write(tinylog_level_t level, const char *format, ...)
{
    va_list args;

    printf("[%s] ", tinylog_level_name(level));

    va_start(args, format);
    vprintf(format, args);
    va_end(args);

    putchar('\n');
}
