#include "tinylog.h"

#include <stdarg.h>
#include <stdio.h>

static tinylog_clock_t uptime_ms;
static tinylog_output_t output_fn;
static void *output_context;
static tinylog_status_t last_status;

void tinylog_set_output(tinylog_output_t output, void *context)
{
    output_fn = output;
    output_context = output != NULL ? context : NULL;
}

tinylog_status_t tinylog_last_status(void)
{
    return last_status;
}

static size_t tinylog_send(const char *data, size_t length)
{
    if (output_fn != NULL) {
        return output_fn(data, length, output_context);
    }
#if TINYLOG_ENABLE_STDOUT
    return fwrite(data, 1, length, stdout);
#else
    return 0;
#endif
}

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

static tinylog_status_t tinylog_vwrite(tinylog_level_t level, const char *file,
                                       unsigned long line, const char *format, va_list args)
{
    char record[TINYLOG_BUFFER_SIZE];
    const size_t capacity = sizeof(record) - 1; /* Reserve a byte for newline. */
    size_t used;
    int count;
    tinylog_status_t status = TINYLOG_OK;

    if (file != NULL) {
        uint32_t now = uptime_ms != NULL ? uptime_ms() : 0;
        count = snprintf(record, capacity, "[%08lu]%s[%s:%lu] ", (unsigned long)now,
                         tinylog_level_label(level), tinylog_basename(file), line);
    } else {
        count = snprintf(record, capacity, "%s ", tinylog_level_label(level));
    }
    if (count < 0) {
        return TINYLOG_FORMAT_ERROR;
    }
    /* Both formatters report the required length, even on truncation. */
    used = 0;
    if ((unsigned)count < capacity) {
        used = (size_t)count;
        count = vsnprintf(record + used, capacity - used, format, args);
        if (count < 0) {
            return TINYLOG_FORMAT_ERROR;
        }
    }
    if ((unsigned)count >= capacity - used) {
        used = capacity - 1;
        status = TINYLOG_TRUNCATED;
    } else {
        used += (size_t)count;
    }
    record[used++] = '\n';
    record[used] = '\0';
    return tinylog_send(record, used) == used ? status : TINYLOG_OUTPUT_ERROR;
}

void tinylog_write_at(tinylog_level_t level, const char *file, unsigned long line,
                      const char *format, ...)
{
    va_list args;

    va_start(args, format);
    last_status = tinylog_vwrite(level, file, line, format, args);
    va_end(args);
}

void tinylog_write(tinylog_level_t level, const char *format, ...)
{
    va_list args;

    va_start(args, format);
    last_status = tinylog_vwrite(level, NULL, 0, format, args);
    va_end(args);
}
