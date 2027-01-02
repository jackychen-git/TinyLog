#define _POSIX_C_SOURCE 200809L

#include <tinylog/tlog.h>
#include "test_util.h"

#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <sys/stat.h>

#define THREADS 4
#define LINES 500

static tl_logger *g_log;
static unsigned char g_seen[THREADS][LINES];

static void *worker(void *arg)
{
    unsigned id = (unsigned)(uintptr_t)arg;
    for (unsigned i = 0; i < LINES; ++i) {
        if (tl_info(g_log, "t=%u n=%u", id, i) != 0) return (void *)1;
    }
    return NULL;
}

int main(void)
{
    char dir[256];
    char path[512];
    test_make_tmpdir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/async.log", dir);

    tl_logger *log = NULL;
    tl_config bad = TL_CONFIG_DEFAULT_INIT;
    bad.path = path;
    bad.queue_bytes = 1024;
    bad.queue_mode = 99;
    CHECK(tl_open(&log, &bad) == -EINVAL);
    CHECK(log == NULL);

    tl_config cfg = TL_CONFIG_DEFAULT_INIT;
    CHECK(cfg.queue_bytes == 0);
    CHECK(cfg.queue_mode == TL_QUEUE_BLOCK);
    cfg.path = path;
    cfg.queue_bytes = 64 * 1024;
    cfg.block_timeout_ms = 5000;
    CHECK(tl_open(&log, &cfg) == 0);
    CHECK(tl_get_stats(NULL, NULL) == -EINVAL);
    tl_stats st;
    CHECK(tl_get_stats(log, NULL) == -EINVAL);
    CHECK(tl_get_stats(NULL, &st) == -EINVAL);

    CHECK(tl_debug(log, "hidden") == 0);
    CHECK(tl_info(log, "one") == 0);
    CHECK(tl_warn(log, "two %d", 2) == 0);
    CHECK(tl_error(log, "three") == 0);
    CHECK(tl_flush(log) == 0);

    char *content = test_read_file(path, NULL);
    CHECK(content != NULL);
    CHECK(test_count_lines(content) == 3);
    CHECK(strstr(content, "one\n") != NULL);
    CHECK(strstr(content, "two 2\n") != NULL);
    CHECK(strstr(content, "three\n") != NULL);
    free(content);

    CHECK(tl_get_stats(log, &st) == 0);
    CHECK(st.written == 3);
    CHECK(st.dropped == 0);
    CHECK(st.errors == 0);
    CHECK(st.flushes >= 1);
    CHECK(st.queue_bytes == 64 * 1024);
    CHECK(st.queue_high_water > 0 && st.queue_high_water <= st.queue_bytes);
    CHECK(st.queued_bytes == 0 && st.queued_records == 0);
    struct stat sb;
    CHECK(stat(path, &sb) == 0);
    CHECK(st.bytes_written == (uint64_t)sb.st_size);

    /* A record larger than queue_bytes is dropped in every policy. */
    cfg.queue_bytes = 128;
    tl_logger *small = NULL;
    CHECK(tl_open(&small, &cfg) == 0);
    char msg[300];
    memset(msg, 'x', sizeof(msg) - 1);
    msg[sizeof(msg) - 1] = '\0';
    CHECK(tl_info(small, "%s", msg) == -EAGAIN);
    CHECK(tl_info(small, "fits") == 0);
    CHECK(tl_flush(small) == 0);
    CHECK(tl_get_stats(small, &st) == 0);
    CHECK(st.dropped == 1);
    CHECK(st.written == 1);
    tl_close(small);
    tl_close(log);

    /* Multi-threaded async logging with blocking policy: no drops. */
    unlink(path);
    cfg.queue_bytes = 4096;
    cfg.block_timeout_ms = 0;
    CHECK(tl_open(&g_log, &cfg) == 0);
    pthread_t threads[THREADS];
    for (int i = 0; i < THREADS; ++i) {
        CHECK(pthread_create(&threads[i], NULL, worker, (void *)(uintptr_t)i) == 0);
    }
    for (int i = 0; i < THREADS; ++i) {
        void *ret = NULL;
        CHECK(pthread_join(threads[i], &ret) == 0);
        CHECK(ret == NULL);
    }
    CHECK(tl_flush(g_log) == 0);
    CHECK(tl_get_stats(g_log, &st) == 0);
    CHECK(st.dropped == 0);
    CHECK(st.written == (uint64_t)THREADS * LINES);
    CHECK(st.queue_high_water <= cfg.queue_bytes);
    tl_close(g_log);

    content = test_read_file(path, NULL);
    CHECK(content != NULL);
    CHECK(test_count_lines(content) == (size_t)THREADS * LINES);
    memset(g_seen, 0, sizeof(g_seen));
    size_t lines = 0;
    char *cursor = content;
    while (*cursor != '\0') {
        char *nl = strchr(cursor, '\n');
        CHECK(nl != NULL);
        *nl = '\0';
        test_check_head(cursor, "[INFO ]");
        const char *msgp = strstr(cursor, "] t=");
        CHECK(msgp != NULL);
        unsigned t = 0;
        unsigned n = 0;
        CHECK(sscanf(msgp, "] t=%u n=%u", &t, &n) == 2);
        CHECK(t < THREADS && n < LINES);
        CHECK(g_seen[t][n] == 0);
        g_seen[t][n] = 1;
        ++lines;
        cursor = nl + 1;
    }
    CHECK(lines == (size_t)THREADS * LINES);
    free(content);

    test_remove_tree(dir);
    puts("test_async: ok");
    return 0;
}
