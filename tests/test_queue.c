#ifndef TINYLOG_ENABLE_ASYNC
#define TINYLOG_ENABLE_ASYNC 1
#endif
#include "tinylog.h"
#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "%d: %s\n", __LINE__, #expr); return 1; } } while (0)

static unsigned received;
static int invalid;
static size_t capture(const char *data, size_t n, void *ctx)
{
    char expected[64];
    (void)ctx;
    snprintf(expected, sizeof expected, "[INFO ] item-%u\n", received);
    if (n != strlen(expected) || memcmp(data, expected, n) != 0) invalid = 1;
    ++received;
    return received == 1 ? n - 1 : n;
}

static void enqueue(unsigned i)
{
    char local[32];
    snprintf(local, sizeof local, "item-%u", i);
    tinylog_write(TINYLOG_LEVEL_INFO, "%s", local);
}

int main(void)
{
    const unsigned depth = TINYLOG_QUEUE_DEPTH;
    tinylog_set_output(capture, NULL);
    CHECK(tinylog_process(1) == 0);
    for (unsigned i = 0; i < depth; ++i) enqueue(i);
    CHECK(tinylog_pending() == depth && tinylog_process(0) == 0 && received == 0);
    LOG_WARN("must not overwrite queued data");
    CHECK(tinylog_last_status() == TINYLOG_QUEUE_FULL && tinylog_dropped() == 1);
    for (unsigned i = 0; i < 100; ++i) {
        CHECK(tinylog_process(1) == 1 && tinylog_pending() == depth - 1);
        enqueue(depth + i);
    }
    CHECK(tinylog_process(depth + 1) == depth);
    CHECK(tinylog_pending() == 0 && received == depth + 100 && !invalid);
    CHECK(tinylog_output_errors() == 1 && tinylog_dropped() == 1);
    CHECK(tinylog_last_status() == TINYLOG_OK);
    return 0;
}
