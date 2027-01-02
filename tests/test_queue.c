#define _POSIX_C_SOURCE 200809L

#include <tinylog/tlog.h>
#include "test_util.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <time.h>

static int g_read_fd = -1;
static pthread_t g_reader;
static int g_reader_started = 0;
static size_t g_read_bytes = 0;
static size_t g_read_lines = 0;

static void *reader_main(void *arg)
{
    (void)arg;
    char buf[4096];
    for (;;) {
        ssize_t n = read(g_read_fd, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (n == 0) break;
        g_read_bytes += (size_t)n;
        for (ssize_t i = 0; i < n; ++i) {
            if (buf[i] == '\n') ++g_read_lines;
        }
    }
    return NULL;
}

static void start_reader(void)
{
    CHECK(!g_reader_started);
    g_read_lines = 0;
    g_read_bytes = 0;
    CHECK(pthread_create(&g_reader, NULL, reader_main, NULL) == 0);
    g_reader_started = 1;
}

static void stop_reader(void)
{
    if (!g_reader_started) return;
    CHECK(pthread_join(g_reader, NULL) == 0);
    g_reader_started = 0;
}

static int open_fifo(const char *path)
{
    CHECK(mkfifo(path, 0600) == 0);
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    CHECK(fd >= 0);
    /* Blocking reads are needed after the logger opened the write end. */
    int flags = fcntl(fd, F_GETFL);
    CHECK(flags >= 0);
    CHECK(fcntl(fd, F_SETFL, flags & ~O_NONBLOCK) == 0);
    return fd;
}

static unsigned long long now_ms(void)
{
    struct timespec ts;
    CHECK(clock_gettime(CLOCK_MONOTONIC, &ts) == 0);
    return (unsigned long long)ts.tv_sec * 1000ULL +
           (unsigned long long)ts.tv_nsec / 1000000ULL;
}

/* Builds a ~130 byte record so a few dozen of them exceed the queue budget. */
static int emit(tl_logger *log, int seq)
{
    static const char pad[] =
        "pppppppppppppppppppppppppppppppppppppppppppppppppppppppppppp";
    return tl_info(log, "seq %05d %s", seq, pad);
}

static void test_drop(const char *dir)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/drop.fifo", dir);
    g_read_fd = open_fifo(path);

    tl_config cfg = TL_CONFIG_DEFAULT_INIT;
    cfg.path = path;
    cfg.queue_bytes = 2048;
    cfg.queue_mode = TL_QUEUE_DROP;
    tl_logger *log = NULL;
    CHECK(tl_open(&log, &cfg) == 0);

    int attempts = 0;
    int accepted = 0;
    int dropped = 0;
    for (; attempts < 20000 && dropped == 0; ++attempts) {
        int rc = emit(log, attempts);
        if (rc == -EAGAIN) {
            ++dropped;
        } else {
            CHECK(rc == 0);
            ++accepted;
        }
    }
    CHECK(dropped >= 1);
    CHECK(accepted < attempts);

    tl_stats st;
    CHECK(tl_get_stats(log, &st) == 0);
    CHECK(st.dropped >= 1);
    CHECK(st.queued_bytes <= cfg.queue_bytes);

    start_reader();
    tl_close(log);
    stop_reader();
    close(g_read_fd);
    g_read_fd = -1;
    CHECK(g_read_lines == (size_t)accepted);
}

static void test_block_timeout(const char *dir)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/block.fifo", dir);
    g_read_fd = open_fifo(path);

    tl_config cfg = TL_CONFIG_DEFAULT_INIT;
    cfg.path = path;
    cfg.queue_bytes = 2048;
    cfg.queue_mode = TL_QUEUE_BLOCK;
    cfg.block_timeout_ms = 60;
    tl_logger *log = NULL;
    CHECK(tl_open(&log, &cfg) == 0);

    int attempts = 0;
    int accepted = 0;
    int timed_out = 0;
    for (; attempts < 20000 && timed_out == 0; ++attempts) {
        unsigned long long begin = now_ms();
        int rc = emit(log, attempts);
        unsigned long long elapsed = now_ms() - begin;
        if (rc == -EAGAIN) {
            ++timed_out;
            CHECK(elapsed >= 40);
        } else {
            CHECK(rc == 0);
            ++accepted;
        }
    }
    CHECK(timed_out == 1);

    tl_stats st;
    CHECK(tl_get_stats(log, &st) == 0);
    CHECK(st.dropped >= 1);
    CHECK(st.queued_bytes <= cfg.queue_bytes);

    start_reader();
    tl_close(log);
    stop_reader();
    close(g_read_fd);
    g_read_fd = -1;
    CHECK(g_read_lines == (size_t)accepted);
}

static void test_overwrite(const char *dir)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/overwrite.fifo", dir);
    g_read_fd = open_fifo(path);

    tl_config cfg = TL_CONFIG_DEFAULT_INIT;
    cfg.path = path;
    cfg.queue_bytes = 2048;
    cfg.queue_mode = TL_QUEUE_OVERWRITE;
    tl_logger *log = NULL;
    CHECK(tl_open(&log, &cfg) == 0);

    const int total = 4000;
    for (int i = 0; i < total; ++i) {
        CHECK(emit(log, i) == 0);
    }
    tl_stats st;
    CHECK(tl_get_stats(log, &st) == 0);
    CHECK(st.dropped > 0);
    CHECK(st.queued_bytes <= cfg.queue_bytes);
    CHECK(st.queue_high_water <= cfg.queue_bytes);
    uint64_t expected_lines = (uint64_t)total - st.dropped;

    start_reader();
    tl_close(log);
    stop_reader();
    close(g_read_fd);
    g_read_fd = -1;
    CHECK((uint64_t)g_read_lines == expected_lines);
}

static void test_oversized(const char *dir)
{
    static const unsigned modes[3] = {
        TL_QUEUE_BLOCK, TL_QUEUE_DROP, TL_QUEUE_OVERWRITE
    };
    char path[512];
    char msg[300];
    memset(msg, 'x', sizeof(msg) - 1);
    msg[sizeof(msg) - 1] = '\0';

    for (unsigned i = 0; i < 3; ++i) {
        snprintf(path, sizeof(path), "%s/oversized-%u.log", dir, i);
        tl_config cfg = TL_CONFIG_DEFAULT_INIT;
        cfg.path = path;
        cfg.queue_bytes = 128;
        cfg.queue_mode = modes[i];
        cfg.block_timeout_ms = 50;
        tl_logger *log = NULL;
        CHECK(tl_open(&log, &cfg) == 0);
        CHECK(tl_info(log, "%s", msg) == -EAGAIN);
        CHECK(tl_info(log, "ok") == 0);
        CHECK(tl_flush(log) == 0);
        tl_stats st;
        CHECK(tl_get_stats(log, &st) == 0);
        CHECK(st.dropped == 1);
        CHECK(st.written == 1);
        tl_close(log);
        char *content = test_read_file(path, NULL);
        CHECK(content != NULL);
        CHECK(test_count_lines(content) == 1);
        CHECK(strstr(content, "ok\n") != NULL);
        free(content);
    }
}

int main(void)
{
    char dir[256];
    test_make_tmpdir(dir, sizeof(dir));

    test_drop(dir);
    test_block_timeout(dir);
    test_overwrite(dir);
    test_oversized(dir);

    test_remove_tree(dir);
    puts("test_queue: ok");
    return 0;
}
