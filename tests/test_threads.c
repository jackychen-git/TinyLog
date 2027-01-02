#define _POSIX_C_SOURCE 200809L

#include <tinylog/tlog.h>
#include "test_util.h"

#include <pthread.h>
#include <stdint.h>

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
    snprintf(path, sizeof(path), "%s/app.log", dir);

    tl_config cfg = TL_CONFIG_DEFAULT_INIT;
    cfg.path = path;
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
    tl_close(g_log);

    char *content = test_read_file(path, NULL);
    CHECK(content != NULL);
    CHECK(test_count_lines(content) == (size_t)THREADS * LINES);

    size_t lines = 0;
    char *cursor = content;
    while (*cursor != '\0') {
        char *nl = strchr(cursor, '\n');
        CHECK(nl != NULL);
        *nl = '\0';
        test_check_head(cursor, "[INFO ]");
        CHECK(strstr(cursor, "][test_threads.c:") != NULL);
        const char *msg = strstr(cursor, "] t=");
        CHECK(msg != NULL);
        unsigned t = 0;
        unsigned n = 0;
        CHECK(sscanf(msg, "] t=%u n=%u", &t, &n) == 2);
        CHECK(t < THREADS && n < LINES);
        CHECK(g_seen[t][n] == 0);
        g_seen[t][n] = 1;
        ++lines;
        cursor = nl + 1;
    }
    CHECK(lines == (size_t)THREADS * LINES);
    free(content);
    test_remove_tree(dir);
    puts("test_threads: ok");
    return 0;
}
