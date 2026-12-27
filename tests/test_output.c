#include "tinylog.h"
#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "%d: %s\n", __LINE__, #expr); return 1; } } while (0)

static char line[TINYLOG_BUFFER_SIZE];
static size_t length;
static unsigned calls;
static int short_write;

static uint32_t tick(void) { return 1234; }

static size_t capture(const char *data, size_t n, void *ctx)
{
    ++calls;
    if (ctx != line || !n || n >= sizeof line || data[n] != '\0' || data[n-1] != '\n') {
        return 0;
    }
    memcpy(line, data, n + 1);
    length = n;
    return short_write ? n - 1 : n;
}

int main(void)
{
    CHECK(strcmp(TINYLOG_VERSION_STRING, "1.0.0") == 0);
    CHECK(tinylog_last_status() == TINYLOG_OK);
    tinylog_set_output(capture, line);
    tinylog_set_clock(tick);
    tinylog_write_at(TINYLOG_LEVEL_WARN, "C:\\src\\adc.c", 35, "value=%d", 42);
#if TINYLOG_ENABLE_COLOR
    CHECK(strcmp(line, "[00001234]\x1b[33m[WARN ]\x1b[0m[adc.c:35] value=42\n") == 0);
#else
    CHECK(strcmp(line, "[00001234][WARN ][adc.c:35] value=42\n") == 0);
#endif
    tinylog_set_clock(NULL);
    tinylog_write_module_at(TINYLOG_LEVEL_INFO, "[ADC]", "dir/adc.c", 9, "%s", "ready");
    CHECK(strncmp(line, "[00000000]", 10) == 0);
    CHECK(strstr(line, "[ADC][adc.c:9] ready\n") != NULL);
    tinylog_write(TINYLOG_LEVEL_INFO, "a%cb", 0);
    CHECK(length >= 4 && memcmp(line + length - 4, "a\0b\n", 4) == 0);
    CHECK(calls == 3);

    /* The unknown-level label is always plain: "[UNKWN] " occupies 8 bytes. */
    tinylog_write((tinylog_level_t)99, "%0*d", (int)sizeof line - 10, 1);
    CHECK(length == sizeof line - 1 && line[length-2] == '1');
    CHECK(tinylog_last_status() == TINYLOG_OK);
    tinylog_write((tinylog_level_t)99, "%0*d", (int)sizeof line - 9, 1);
    CHECK(length == sizeof line - 1 && line[length-1] == '\n');
    CHECK(tinylog_last_status() == TINYLOG_TRUNCATED);
    short_write = 1;
    LOG_ERROR("%01000d", 1);
    CHECK(tinylog_last_status() == TINYLOG_OUTPUT_ERROR && calls == 6);
    tinylog_set_output(NULL, NULL);
    LOG_INFO("no fallback");
    CHECK(tinylog_last_status() == TINYLOG_OUTPUT_ERROR && calls == 6);
    return 0;
}
