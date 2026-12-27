#include "tinylog.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef BENCH_POSIX
#include <windows.h>
#else
#include <time.h>
#endif

void bench_step(unsigned value);
extern volatile unsigned bench_sample;

#if !defined(BENCH_BASELINE) && TINYLOG_LEVEL_ENABLED(TINYLOG_FILTER_DEBUG)
#define ACTIVE 1
#else
#define ACTIVE 0
#endif

static uint64_t frequency;
static uint64_t ticks(void)
{
#ifndef BENCH_POSIX
    LARGE_INTEGER t;
    if (!QueryPerformanceCounter(&t)) exit(2);
    return (uint64_t)t.QuadPart;
#else
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) exit(2);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
#endif
}

#define EXPECTED "[00000000][DEBUG][adc.c:35] ADC value: 2048\n"
static unsigned delivered;
static int slow;

#if ACTIVE
static size_t consume(const char *data, size_t length, void *context)
{
    (void)context;
    if (length != sizeof(EXPECTED) - 1 || data[length - 1] != '\n' ||
        (!delivered && memcmp(data, EXPECTED, length) != 0)) {
        fputs("Invalid record\n", stderr);
        exit(3);
    }
    if (slow) {
        /* Approximate 8N1 wire time, not a UART driver or a board measurement. */
        uint64_t start = ticks();
        uint64_t delay = (frequency * length * 10 + 115199) / 115200;
        while (ticks() - start < delay) { }
    }
    ++delivered;
    return length;
}
#endif

int main(int argc, char **argv)
{
#ifndef BENCH_POSIX
    LARGE_INTEGER f;
    if (!QueryPerformanceFrequency(&f)) return 2;
    frequency = (uint64_t)f.QuadPart;
#else
    frequency = 1000000000u;
#endif
    slow = argc == 2 && strcmp(argv[1], "uart") == 0;
    const unsigned samples = slow ? 64 : 100000;
    const unsigned warmup = slow ? 8 : 1000;
    uint64_t total = 0, maximum = 0, pump = 0;
#if ACTIVE
    tinylog_set_output(consume, NULL);
#endif
    for (unsigned i = 0; i < warmup + samples; ++i) {
        unsigned value = 2048 + (i & 15u);
        uint64_t before = ticks();
        bench_step(value);
        uint64_t elapsed = ticks() - before;
        if (i >= warmup) {
            total += elapsed;
            if (elapsed > maximum) maximum = elapsed;
        }
        if (bench_sample != value) return 4;
#if TINYLOG_ENABLE_ASYNC
        /* Drain outside the producer interval. Never time a full-queue drop. */
        if (delivered != i || tinylog_pending() != 1) return 5;
        before = ticks();
        if (tinylog_process(1) != 1) return 6;
        elapsed = ticks() - before;
        if (i >= warmup) pump += elapsed;
#endif
    }
#if TINYLOG_ENABLE_ASYNC
    if (tinylog_dropped() || tinylog_output_errors() || tinylog_pending()) return 7;
#endif
    if (delivered != (ACTIVE ? warmup + samples : 0u)) return 8;
    const double scale = 1e9 / (double)frequency;
    printf("%u,%u,%.2f,%.2f,%.2f\n", samples, ACTIVE ? (unsigned)sizeof(EXPECTED) - 1 : 0u,
           total * scale / samples, maximum * scale, pump * scale / samples);
    return 0;
}
