/*
 * TinyLog - a small, predictable C logging library.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef TINYLOG_TLOG_H
#define TINYLOG_TLOG_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TL_VERSION_MAJOR 2
#define TL_VERSION_MINOR 0
#define TL_VERSION_PATCH 0
#define TL_VERSION_STRING "2.0.0-dev"

#if defined(__GNUC__) || defined(__clang__)
#define TL_PRINTF_LIKE(fmt_index, first_arg) \
    __attribute__((format(printf, fmt_index, first_arg)))
#else
#define TL_PRINTF_LIKE(fmt_index, first_arg)
#endif

/* Severity levels, from most verbose to most severe. */
typedef enum {
    TL_DEBUG = 0,
    TL_INFO,
    TL_WARN,
    TL_ERROR,
    TL_FATAL,
    TL_LEVEL_COUNT
} tl_level;

typedef struct tl_logger tl_logger;

/* What happens when the async queue cannot accept a record. */
typedef enum {
    TL_QUEUE_BLOCK = 0, /* wait for space up to block_timeout_ms (0 = forever) */
    TL_QUEUE_DROP,      /* drop the new record */
    TL_QUEUE_OVERWRITE  /* drop the oldest queued records to make room */
} tl_queue_mode;

/* tl_config.flags bits. */
#define TL_FLAG_PROCESS_SUFFIX 0x01u /* append ".<pid>" to the log path */
#define TL_FLAG_SHARED_FILE    0x02u /* flock-coordinated file sharing across processes */
#define TL_FLAG_CONSOLE        0x04u /* also write records to stderr */
#define TL_FLAG_CONSOLE_COLOR  0x08u /* ANSI color for the console sink */
#define TL_FLAG_COMPRESS       0x10u /* gzip rotated archives (*.gz); needs zlib */
#define TL_FLAG_ALL (TL_FLAG_PROCESS_SUFFIX | TL_FLAG_SHARED_FILE | \
                     TL_FLAG_CONSOLE | TL_FLAG_CONSOLE_COLOR | TL_FLAG_COMPRESS)

/*
 * Optional callback sink. Invoked for every record that reaches the sink
 * stage, with the complete NUL-terminated record (including trailing '\n').
 * It runs on the writing thread (the async worker in async mode) while the
 * logger's file lock is held: keep it fast and never call back into the same
 * logger (tl_log/tl_flush/tl_close on it) from inside the callback.
 */
typedef void (*tl_log_callback)(void *userdata, tl_level level,
                                const char *record, size_t len);

/*
 * Logger configuration. Zero-initialise, then set the fields you need, or
 * start from TL_CONFIG_DEFAULT_INIT.
 */
typedef struct {
    const char *path;      /* log file path (required) */
    size_t      max_size;  /* rotate when the next record would exceed this; 0 = never */
    unsigned    max_files; /* rotated files to keep; 0 = keep all */
    unsigned    file_perm; /* permissions for new files, e.g. 0640; 0 = 0640 */
    tl_level    level;     /* minimum level written (TL_DEBUG .. TL_FATAL) */
    size_t      queue_bytes;      /* async queue memory budget; 0 = synchronous */
    unsigned    queue_mode;       /* tl_queue_mode; default TL_QUEUE_BLOCK */
    unsigned    block_timeout_ms; /* TL_QUEUE_BLOCK wait limit; 0 = wait forever */
    unsigned    flags;            /* TL_FLAG_* bits */
    tl_log_callback callback;     /* optional callback sink; NULL = none */
    void       *userdata;         /* passed to callback */
} tl_config;

#define TL_CONFIG_DEFAULT_INIT \
    { NULL, 0, 0, 0640, TL_INFO, 0, TL_QUEUE_BLOCK, 0, 0, NULL, NULL }

/* Runtime counters. All fields are cumulative since tl_open(). */
typedef struct {
    uint64_t written;         /* records written to the file */
    uint64_t bytes_written;   /* bytes written to the file */
    uint64_t dropped;         /* records dropped before reaching the file */
    uint64_t errors;          /* failed write, rotate or fsync operations */
    uint64_t flushes;         /* successful tl_flush calls */
    size_t   queued_bytes;    /* bytes currently waiting in the async queue */
    size_t   queued_records;  /* records currently waiting in the async queue */
    size_t   queue_bytes;     /* configured queue budget (0 = synchronous) */
    size_t   queue_high_water; /* peak queued_bytes observed */
} tl_stats;

/*
 * Open a logger. On success 0 is stored in *out and 0 is returned.
 * On failure *out is NULL and a negative errno value is returned.
 * TL_FLAG_COMPRESS returns -ENOTSUP when the library was built without zlib.
 * TL_FLAG_SHARED_FILE makes writes/rotation coherent across cooperating
 * processes that open the same path with identical rotation settings.
 */
int tl_open(tl_logger **out, const tl_config *cfg);

/* Flush, close and release a logger. tl_close(NULL) is a no-op. */
void tl_close(tl_logger *log);

/* Flush the underlying file to disk (fsync). Returns 0 or a negative errno. */
int tl_flush(tl_logger *log);

/* Change / query the minimum level. Thread-safe. */
int tl_set_level(tl_logger *log, tl_level level);
tl_level tl_get_level(tl_logger *log);

/* Return 1 when a record at `level` would be written, 0 otherwise. */
int tl_enabled(tl_logger *log, tl_level level);

/* Copy the runtime counters into *out. Returns 0 or a negative errno. */
int tl_get_stats(tl_logger *log, tl_stats *out);

/* Name of a level ("DEBUG", "INFO", "WARN", "ERROR", "FATAL", "UNKNOWN"). */
const char *tl_level_name(tl_level level);

/*
 * Write one record. Returns 0 on success (including when filtered out), or a
 * negative errno value on failure. Records longer than an internal stack
 * buffer are allocated on the heap, never truncated.
 *
 * In asynchronous mode (queue_bytes > 0) the formatted record is queued for
 * the writer thread and 0 is returned. -EAGAIN means the record was dropped:
 * the queue stayed full past block_timeout_ms, the queue mode is
 * TL_QUEUE_DROP, or the record alone exceeds queue_bytes. -ECANCELED means
 * the logger is closing.
 */
int tl_vlog(tl_logger *log, tl_level level, const char *file, int line,
            const char *func, const char *fmt, va_list ap);
int tl_log(tl_logger *log, tl_level level, const char *file, int line,
           const char *func, const char *fmt, ...) TL_PRINTF_LIKE(6, 7);

/* Convenience macros that record file, line and function automatically. */
#define tl_debug(log, ...) tl_log((log), TL_DEBUG, __FILE__, __LINE__, __func__, __VA_ARGS__)
#define tl_info(log, ...)  tl_log((log), TL_INFO,  __FILE__, __LINE__, __func__, __VA_ARGS__)
#define tl_warn(log, ...)  tl_log((log), TL_WARN,  __FILE__, __LINE__, __func__, __VA_ARGS__)
#define tl_error(log, ...) tl_log((log), TL_ERROR, __FILE__, __LINE__, __func__, __VA_ARGS__)
#define tl_fatal(log, ...) tl_log((log), TL_FATAL, __FILE__, __LINE__, __func__, __VA_ARGS__)

#ifdef __cplusplus
}
#endif

#endif /* TINYLOG_TLOG_H */
