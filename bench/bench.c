/*
 * TinyLog benchmark: throughput and per-call latency (p50 / p99).
 *
 * Build: cmake -DTINYLOG_BUILD_BENCH=ON .. && cmake --build .
 * Usage: ./tinylog_bench [records_per_thread]
 */
#define _POSIX_C_SOURCE 200809L

#include <tinylog/tlog.h>

#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define WARMUP 1000

struct thread_arg {
    tl_logger *log;
    int id;
    int count;
    uint64_t *latency;
    int failed;
};

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static int cmp_u64(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a;
    uint64_t y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

static void *bench_worker(void *ptr)
{
    struct thread_arg *arg = (struct thread_arg *)ptr;
    for (int i = 0; i < WARMUP; ++i) {
        if (tl_info(arg->log, "warmup thread=%d message=%06d padding=abcdefghijklmnopqrstuvwxyz",
                    arg->id, i) != 0) {
            arg->failed = 1;
            return NULL;
        }
    }
    for (int i = 0; i < arg->count; ++i) {
        uint64_t begin = now_ns();
        int rc = tl_info(arg->log, "message thread=%d seq=%06d padding=abcdefghijklmnopqrstuvwxyz",
                         arg->id, i);
        uint64_t end = now_ns();
        if (rc != 0) {
            arg->failed = 1;
            return NULL;
        }
        arg->latency[i] = end - begin;
    }
    return NULL;
}

static void remove_log_files(const char *path)
{
    unlink(path);
    for (unsigned i = 1; i <= 16; ++i) {
        char buf[640];
        snprintf(buf, sizeof(buf), "%s.%u", path, i);
        unlink(buf);
        snprintf(buf, sizeof(buf), "%s.%u.gz", path, i);
        unlink(buf);
    }
    char lock[640];
    snprintf(lock, sizeof(lock), "%s.lock", path);
    unlink(lock);
}

static void run_case(const char *name, int threads, size_t queue_bytes,
                     size_t max_size, int records_per_thread)
{
    char dir[] = "/tmp/tinylog-bench-XXXXXX";
    if (mkdtemp(dir) == NULL) {
        perror("mkdtemp");
        exit(1);
    }
    char path[512];
    snprintf(path, sizeof(path), "%s/bench.log", dir);

    tl_config cfg = TL_CONFIG_DEFAULT_INIT;
    cfg.path = path;
    cfg.level = TL_INFO;
    cfg.max_size = max_size;
    cfg.max_files = 3;
    cfg.queue_bytes = queue_bytes;
    cfg.queue_mode = TL_QUEUE_BLOCK;
    cfg.block_timeout_ms = 0;

    tl_logger *log = NULL;
    if (tl_open(&log, &cfg) != 0) {
        fprintf(stderr, "tl_open failed for %s\n", name);
        exit(1);
    }

    pthread_t *tids = (pthread_t *)calloc((size_t)threads, sizeof(pthread_t));
    struct thread_arg *args = (struct thread_arg *)calloc((size_t)threads, sizeof(*args));
    int total = threads * records_per_thread;
    uint64_t *all_lat = (uint64_t *)malloc((size_t)total * sizeof(uint64_t));
    if (tids == NULL || args == NULL || all_lat == NULL) {
        perror("malloc");
        exit(1);
    }

    for (int i = 0; i < threads; ++i) {
        args[i].log = log;
        args[i].id = i;
        args[i].count = records_per_thread;
        args[i].latency = (uint64_t *)malloc((size_t)records_per_thread * sizeof(uint64_t));
        if (args[i].latency == NULL) {
            perror("malloc");
            exit(1);
        }
    }

    uint64_t begin = now_ns();
    for (int i = 0; i < threads; ++i) {
        if (pthread_create(&tids[i], NULL, bench_worker, &args[i]) != 0) {
            perror("pthread_create");
            exit(1);
        }
    }
    int failed = 0;
    for (int i = 0; i < threads; ++i) {
        pthread_join(tids[i], NULL);
        if (args[i].failed) failed = 1;
    }
    int flush_rc = tl_flush(log);
    uint64_t end = now_ns();
    if (failed || flush_rc != 0) {
        fprintf(stderr, "benchmark %s failed (flush rc=%d)\n", name, flush_rc);
        exit(1);
    }

    tl_stats st;
    if (tl_get_stats(log, &st) != 0) {
        fprintf(stderr, "tl_get_stats failed\n");
        exit(1);
    }
    double seconds = (double)(end - begin) / 1e9;
    double throughput = (double)total / seconds;

    size_t off = 0;
    for (int i = 0; i < threads; ++i) {
        memcpy(all_lat + off, args[i].latency,
               (size_t)records_per_thread * sizeof(uint64_t));
        off += (size_t)records_per_thread;
        free(args[i].latency);
    }
    qsort(all_lat, (size_t)total, sizeof(uint64_t), cmp_u64);
    uint64_t p50 = all_lat[(size_t)((double)total * 0.50)];
    uint64_t p99 = all_lat[(size_t)((double)total * 0.99)];

    printf("| %-18s | %7d | %10.0f | %7.1f | %6llu | %6llu | %.0f |\n",
           name, threads, throughput, seconds, (unsigned long long)p50,
           (unsigned long long)p99,
           (double)st.bytes_written / (double)total);

    tl_close(log);
    remove_log_files(path);
    rmdir(dir);
    free(tids);
    free(args);
    free(all_lat);
}

int main(int argc, char **argv)
{
    int records = 100000;
    if (argc > 1) {
        records = atoi(argv[1]);
        if (records <= 0) {
            fprintf(stderr, "usage: %s [records_per_thread]\n", argv[0]);
            return 1;
        }
    }

    printf("| %-18s | %7s | %10s | %7s | %6s | %6s | %s |\n",
           "scenario", "threads", "records/s", "sec", "p50 ns", "p99 ns", "avg bytes");
    printf("|---|---:|---:|---:|---:|---:|---:|\n");
    run_case("sync-1", 1, 0, 0, records);
    run_case("sync-4", 4, 0, 0, records / 2 > 0 ? records / 2 : 1);
    run_case("async-1", 1, 256 * 1024, 0, records);
    run_case("async-4", 4, 256 * 1024, 0, records / 2 > 0 ? records / 2 : 1);
    run_case("async-4-rotate", 4, 256 * 1024, 4 * 1024 * 1024,
             records / 2 > 0 ? records / 2 : 1);
    return 0;
}
