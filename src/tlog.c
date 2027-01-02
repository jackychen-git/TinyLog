/*
 * TinyLog - a small, predictable C logging library.
 *
 * SPDX-License-Identifier: MIT
 */
#define _POSIX_C_SOURCE 200809L

#include "tinylog/tlog.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#ifdef TINYLOG_HAVE_ZLIB
#include <zlib.h>
#define TL_HAVE_ZLIB 1
#else
#define TL_HAVE_ZLIB 0
#endif

#define TL_BATCH_RECORDS 64
#define TL_BATCH_BYTES (64u * 1024u)

typedef struct tl_node {
    struct tl_node *next;
    size_t len;
    unsigned char level;
    unsigned char data[];
} tl_node;

struct tl_logger {
    int fd;
    int lock_fd;        /* lock file for TL_FLAG_SHARED_FILE, else -1 */
    char *lock_path;    /* "<path>.lock" when shared, else NULL */
    char *path;
    size_t max_size;
    unsigned max_files;
    unsigned file_perm;
    unsigned flags;
    tl_log_callback callback;
    void *userdata;
    tl_level level;
    size_t file_size;

    size_t queue_bytes;
    unsigned queue_mode;
    unsigned block_timeout_ms;

    /* Protects file accesses and rotation. */
    pthread_mutex_t file_lock;

    /* Protects level, queue, worker state and statistics. */
    pthread_mutex_t queue_lock;
    pthread_cond_t not_empty;
    pthread_cond_t not_full;
    pthread_cond_t idle;
    tl_node *head;
    tl_node *tail;
    size_t queued_bytes;
    size_t queued_records;
    size_t queue_high_water;
    pthread_t worker;
    int worker_started;
    int worker_busy;
    int closing;
    int child_reset;
    int sync_after_fork;
    uint64_t written;
    uint64_t bytes_written;
    uint64_t dropped;
    uint64_t errors;
    uint64_t flushes;

    struct tl_logger *registry_next;
};

static pthread_mutex_t g_registry_lock = PTHREAD_MUTEX_INITIALIZER;
static tl_logger *g_registry = NULL;
static pthread_once_t g_atfork_once = PTHREAD_ONCE_INIT;

static const char *const level_names[TL_LEVEL_COUNT] = {
    "DEBUG", "INFO", "WARN", "ERROR", "FATAL"
};

static int level_valid(tl_level level)
{
    int value = (int)level;
    return value >= 0 && value < (int)TL_LEVEL_COUNT;
}

const char *tl_level_name(tl_level level)
{
    if (!level_valid(level)) return "UNKNOWN";
    return level_names[(int)level];
}

static const char *basename_of(const char *file)
{
    const char *base = file;
    for (const char *p = file; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    return base;
}

static void format_timestamp(char *dst, size_t size)
{
    struct timespec now;
    struct tm tm_now;
    char base[32];

    if (clock_gettime(CLOCK_REALTIME, &now) != 0) {
        now.tv_sec = 0;
        now.tv_nsec = 0;
    }
    if (localtime_r(&now.tv_sec, &tm_now) == NULL) {
        snprintf(dst, size, "1970-01-01 00:00:00.000");
        return;
    }
    if (strftime(base, sizeof(base), "%Y-%m-%d %H:%M:%S", &tm_now) == 0) {
        base[0] = '\0';
    }
    snprintf(dst, size, "%s.%03ld", base, now.tv_nsec / 1000000L);
}

/*
 * Format one complete record (header + message + trailing newline).
 * The record is placed in stack_buf when it fits; otherwise a heap buffer is
 * allocated and *out_heap is set to 1. Never truncates.
 */
static int build_record(tl_level level, const char *file, int line, const char *func,
                        const char *fmt, va_list ap,
                        char *stack_buf, size_t stack_cap,
                        char **out_buf, size_t *out_len, int *out_heap)
{
    char ts[64];
    char head[512];
    char *buf;
    size_t prefix;
    size_t len;
    int hlen;
    int mlen;
    int mlen2;
    va_list ap_copy;

    format_timestamp(ts, sizeof(ts));
    const char *base = (file != NULL && file[0] != '\0') ? basename_of(file) : "<unknown>";
    const char *fn = (func != NULL && func[0] != '\0') ? func : "-";

    hlen = snprintf(head, sizeof(head), "[%s][%-5s][%s:%d %s] ",
                    ts, tl_level_name(level), base, line, fn);
    if (hlen < 0) return -EINVAL;
    if ((size_t)hlen >= sizeof(head)) return -ENAMETOOLONG;
    prefix = (size_t)hlen;

    buf = stack_buf;
    memcpy(buf, head, prefix);
    va_copy(ap_copy, ap);
    mlen = vsnprintf(buf + prefix, stack_cap - prefix, fmt, ap_copy);
    va_end(ap_copy);
    if (mlen < 0) return -EINVAL;

    if (prefix + (size_t)mlen + 2 > stack_cap) {
        size_t need = prefix + (size_t)mlen + 2;
        buf = (char *)malloc(need);
        if (buf == NULL) return -ENOMEM;
        memcpy(buf, head, prefix);
        va_copy(ap_copy, ap);
        mlen2 = vsnprintf(buf + prefix, (size_t)mlen + 1, fmt, ap_copy);
        va_end(ap_copy);
        if (mlen2 != mlen) {
            free(buf);
            return -EINVAL;
        }
        *out_heap = 1;
    } else {
        *out_heap = 0;
    }

    len = prefix + (size_t)mlen;
    if (len == 0 || buf[len - 1] != '\n') {
        buf[len] = '\n';
        ++len;
    }
    buf[len] = '\0';

    *out_buf = buf;
    *out_len = len;
    return 0;
}

static int write_full(int fd, const char *buf, size_t len)
{
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, buf + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -errno;
        }
        if (n == 0) return -EIO;
        off += (size_t)n;
    }
    return 0;
}

static int ensure_parent_dirs(const char *path)
{
    char *copy = strdup(path);
    if (copy == NULL) return -ENOMEM;
    for (char *p = copy + 1; *p != '\0'; ++p) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(copy, 0777) != 0 && errno != EEXIST) {
                int rc = -errno;
                free(copy);
                return rc;
            }
            *p = '/';
        }
    }
    free(copy);
    return 0;
}

static int reopen_file(tl_logger *log)
{
    int fd = open(log->path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC,
                  (mode_t)log->file_perm);
    if (fd < 0) return -errno;
    log->fd = fd;
    struct stat st;
    if (fstat(fd, &st) == 0) {
        log->file_size = (size_t)st.st_size;
    } else {
        log->file_size = 0;
    }
    return 0;
}

static char *join_archive_path(const char *path, unsigned index, int gz)
{
    size_t need = strlen(path) + 1 + 10 + (gz ? 3 : 0) + 1;
    char *out = (char *)malloc(need);
    if (out == NULL) return NULL;
    snprintf(out, need, "%s.%u%s", path, index, gz ? ".gz" : "");
    return out;
}

static char *dir_of(const char *path)
{
    const char *slash = strrchr(path, '/');
    if (slash == NULL) return strdup(".");
    if (slash == path) return strdup("/");
    size_t n = (size_t)(slash - path);
    char *dir = (char *)malloc(n + 1);
    if (dir == NULL) return NULL;
    memcpy(dir, path, n);
    dir[n] = '\0';
    return dir;
}

/* Highest numeric suffix N among "<path>.<N>[.gz]" files in the directory. */
static unsigned highest_archive_index(const char *path)
{
    char *dir = dir_of(path);
    if (dir == NULL) return 0;
    const char *slash = strrchr(path, '/');
    const char *base = (slash == NULL) ? path : slash + 1;
    size_t base_len = strlen(base);
    unsigned highest = 0;

    DIR *d = opendir(dir);
    free(dir);
    if (d == NULL) return 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        const char *name = ent->d_name;
        if (strncmp(name, base, base_len) != 0) continue;
        if (name[base_len] != '.') continue;
        const char *digits = name + base_len + 1;
        if (digits[0] < '0' || digits[0] > '9') continue;
        char *end = NULL;
        errno = 0;
        unsigned long value = strtoul(digits, &end, 10);
        if (errno != 0 || end == digits) continue;
        if (strcmp(end, "") != 0 && strcmp(end, ".gz") != 0) continue;
        if (value > 0 && value <= (unsigned long)UINT_MAX && (unsigned)value > highest) {
            highest = (unsigned)value;
        }
    }
    closedir(d);
    return highest;
}

/* 0 = absent, 1 = plain archive, 2 = gzip archive. */
static int archive_kind(const char *path, unsigned index)
{
    char *plain = join_archive_path(path, index, 0);
    char *gz = join_archive_path(path, index, 1);
    int kind = 0;
    struct stat st;
    if (gz != NULL && stat(gz, &st) == 0) {
        kind = 2;
    } else if (plain != NULL && stat(plain, &st) == 0) {
        kind = 1;
    }
    free(plain);
    free(gz);
    return kind;
}

/*
 * Shift existing archives up by one so that index 1 is free for the active
 * file: path.<j>[.gz] -> path.<j+1>[.gz]. With max_files > 0 only indices
 * 1..max_files are kept. Returns 0 or a negative errno.
 */
static int shift_archives(tl_logger *log)
{
    unsigned current = highest_archive_index(log->path);

    if (log->max_files > 0 && current >= log->max_files) {
        for (unsigned i = log->max_files; i <= current; ++i) {
            for (int gz = 0; gz <= 1; ++gz) {
                char *p = join_archive_path(log->path, i, gz);
                if (p == NULL) return -ENOMEM;
                if (unlink(p) != 0 && errno != ENOENT) {
                    int rc = -errno;
                    free(p);
                    return rc;
                }
                free(p);
            }
            if (i == UINT_MAX) break;
        }
        current = log->max_files - 1;
    }

    for (unsigned j = current; j >= 1; --j) {
        int kind = archive_kind(log->path, j);
        if (kind == 0) continue;
        int gz = (kind == 2);
        char *src = join_archive_path(log->path, j, gz);
        char *dst = join_archive_path(log->path, j + 1, gz);
        if (src == NULL || dst == NULL) {
            free(src);
            free(dst);
            return -ENOMEM;
        }
        if (rename(src, dst) != 0 && errno != ENOENT) {
            int rc = -errno;
            free(src);
            free(dst);
            return rc;
        }
        free(src);
        free(dst);
    }
    return 0;
}

static int compress_archive(const char *src, const char *dst, unsigned perm)
{
#if TL_HAVE_ZLIB
    int in = open(src, O_RDONLY | O_CLOEXEC);
    if (in < 0) return -errno;
    gzFile gz = gzopen(dst, "wb");
    if (gz == NULL) {
        close(in);
        return -EIO;
    }
    int rc = 0;
    char buf[16384];
    for (;;) {
        ssize_t n = read(in, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) continue;
            rc = -errno;
            break;
        }
        if (n == 0) break;
        if (gzwrite(gz, buf, (unsigned)n) != (int)n) {
            rc = -EIO;
            break;
        }
    }
    close(in);
    if (gzclose(gz) != Z_OK && rc == 0) rc = -EIO;
    if (rc == 0) {
        (void)chmod(dst, (mode_t)perm);
        if (unlink(src) != 0) rc = -errno;
    } else {
        (void)unlink(dst);
    }
    return rc;
#else
    (void)src;
    (void)dst;
    (void)perm;
    return -ENOTSUP;
#endif
}

static int rotate_locked(tl_logger *log)
{
    if (log->fd >= 0) {
        close(log->fd);
        log->fd = -1;
    }
    int rc = shift_archives(log);
    if (rc == 0 && (log->flags & TL_FLAG_COMPRESS)) {
        char *dst = join_archive_path(log->path, 1, 1);
        if (dst == NULL) {
            rc = -ENOMEM;
        } else {
            rc = compress_archive(log->path, dst, log->file_perm);
            free(dst);
        }
    } else if (rc == 0) {
        char *dst = join_archive_path(log->path, 1, 0);
        if (dst == NULL) {
            rc = -ENOMEM;
        } else {
            if (rename(log->path, dst) != 0 && errno != ENOENT) rc = -errno;
            free(dst);
        }
    }
    int reopen_rc = reopen_file(log);
    if (rc != 0) return rc;
    return reopen_rc;
}

static void shared_lock(tl_logger *log)
{
    if ((log->flags & TL_FLAG_SHARED_FILE) && log->lock_fd >= 0) {
        while (flock(log->lock_fd, LOCK_EX) != 0 && errno == EINTR) {}
    }
}

static void shared_unlock(tl_logger *log)
{
    if ((log->flags & TL_FLAG_SHARED_FILE) && log->lock_fd >= 0) {
        (void)flock(log->lock_fd, LOCK_UN);
    }
}

/*
 * In shared-file mode, follow rotations performed by other processes: reopen
 * the active path when our fd points at a renamed inode, or create it when
 * another process just rotated it away. Caller holds file_lock and flock.
 */
static int refresh_shared_locked(tl_logger *log)
{
    if (!(log->flags & TL_FLAG_SHARED_FILE)) return 0;

    struct stat pst;
    if (stat(log->path, &pst) != 0) {
        if (errno != ENOENT) return -errno;
        if (log->fd >= 0) {
            close(log->fd);
            log->fd = -1;
        }
        return reopen_file(log);
    }

    struct stat fst;
    if (log->fd >= 0 && fstat(log->fd, &fst) == 0 &&
        fst.st_dev == pst.st_dev && fst.st_ino == pst.st_ino) {
        log->file_size = (size_t)pst.st_size;
        return 0;
    }
    if (log->fd >= 0) {
        close(log->fd);
        log->fd = -1;
    }
    return reopen_file(log);
}

/* Caller holds file_lock. */
static int write_locked(tl_logger *log, const char *buf, size_t len)
{
    int rc = refresh_shared_locked(log);
    if (rc != 0) return rc;
    if (log->fd < 0) return -EBADF;
    if (log->max_size > 0 && log->file_size > 0 &&
        (log->file_size >= log->max_size || len > log->max_size - log->file_size)) {
        rc = rotate_locked(log);
        if (rc != 0) return rc;
    }
    rc = write_full(log->fd, buf, len);
    if (rc != 0) return rc;
    log->file_size += len;
    return 0;
}

static int write_console_record(tl_logger *log, tl_level level,
                                const char *buf, size_t len)
{
    const char *color = NULL;
    if (log->flags & TL_FLAG_CONSOLE_COLOR) {
        switch (level) {
        case TL_DEBUG: color = "\x1b[36m"; break;
        case TL_INFO:  color = "\x1b[32m"; break;
        case TL_WARN:  color = "\x1b[33m"; break;
        case TL_ERROR: color = "\x1b[31m"; break;
        case TL_FATAL: color = "\x1b[1;31m"; break;
        default: color = NULL; break;
        }
    }
    int rc = 0;
    if (color != NULL) {
        rc = write_full(STDERR_FILENO, color, strlen(color));
        if (rc != 0) return rc;
    }
    rc = write_full(STDERR_FILENO, buf, len);
    if (rc == 0 && color != NULL) {
        rc = write_full(STDERR_FILENO, "\x1b[0m", 4);
    }
    return rc;
}

/*
 * Send one record to every configured sink: primary file, optional console,
 * optional callback. Caller holds file_lock and the inter-process lock.
 */
static int deliver_locked(tl_logger *log, tl_level level,
                          const char *buf, size_t len)
{
    int rc = write_locked(log, buf, len);
    pthread_mutex_lock(&log->queue_lock);
    if (rc == 0) {
        ++log->written;
        log->bytes_written += len;
    } else {
        ++log->errors;
    }
    pthread_mutex_unlock(&log->queue_lock);

    if (log->flags & TL_FLAG_CONSOLE) {
        int console_rc = write_console_record(log, level, buf, len);
        if (console_rc != 0) {
            pthread_mutex_lock(&log->queue_lock);
            ++log->errors;
            pthread_mutex_unlock(&log->queue_lock);
        }
    }
    if (log->callback != NULL) {
        log->callback(log->userdata, level, buf, len);
    }
    return rc;
}

/* ------------------------------------------------------------------------- */
/* Registry and fork handling                                                */
/* ------------------------------------------------------------------------- */

static void fork_prepare(void)
{
    pthread_mutex_lock(&g_registry_lock);
    for (tl_logger *log = g_registry; log != NULL; log = log->registry_next) {
        pthread_mutex_lock(&log->file_lock);
        pthread_mutex_lock(&log->queue_lock);
    }
}

static void fork_parent(void)
{
    for (tl_logger *log = g_registry; log != NULL; log = log->registry_next) {
        pthread_mutex_unlock(&log->queue_lock);
        pthread_mutex_unlock(&log->file_lock);
    }
    pthread_mutex_unlock(&g_registry_lock);
}

static int init_cond_monotonic(pthread_cond_t *cond)
{
    pthread_condattr_t attr;
    int rc = pthread_condattr_init(&attr);
    if (rc != 0) return rc;
    rc = pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
    if (rc == 0) rc = pthread_cond_init(cond, &attr);
    pthread_condattr_destroy(&attr);
    return rc;
}

static void fork_child(void)
{
    pthread_mutex_init(&g_registry_lock, NULL);
    for (tl_logger *log = g_registry; log != NULL; log = log->registry_next) {
        pthread_mutex_init(&log->file_lock, NULL);
        pthread_mutex_init(&log->queue_lock, NULL);
        pthread_cond_init(&log->not_empty, NULL);
        (void)init_cond_monotonic(&log->not_full);
        pthread_cond_init(&log->idle, NULL);
        log->worker_started = 0;
        log->worker_busy = 0;
        /* Our inherited lock fd shares flock state with the parent. */
        if (log->lock_fd >= 0 && log->lock_path != NULL) {
            close(log->lock_fd);
            log->lock_fd = open(log->lock_path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        }
        /* The child has no worker thread: drain the backlog synchronously. */
        if (log->queue_bytes > 0 && !log->sync_after_fork) {
            log->child_reset = 1;
        }
    }
}

static void register_atfork_once(void)
{
    (void)pthread_atfork(fork_prepare, fork_parent, fork_child);
}

static void registry_add(tl_logger *log)
{
    pthread_once(&g_atfork_once, register_atfork_once);
    pthread_mutex_lock(&g_registry_lock);
    log->registry_next = g_registry;
    g_registry = log;
    pthread_mutex_unlock(&g_registry_lock);
}

static void registry_remove(tl_logger *log)
{
    pthread_mutex_lock(&g_registry_lock);
    tl_logger **link = &g_registry;
    while (*link != NULL && *link != log) {
        link = &(*link)->registry_next;
    }
    if (*link == log) *link = log->registry_next;
    pthread_mutex_unlock(&g_registry_lock);
}

/*
 * In a forked child the async worker no longer exists. Queued records belong
 * to the parent (its worker still writes them), so discard the child's copy
 * and switch this logger to synchronous mode.
 */
static void drain_child_backlog(tl_logger *log)
{
    if (!log->child_reset) return;

    pthread_mutex_lock(&log->queue_lock);
    tl_node *list = log->head;
    log->head = NULL;
    log->tail = NULL;
    log->queued_bytes = 0;
    log->queued_records = 0;
    log->worker_busy = 0;
    log->closing = 0;
    log->child_reset = 0;
    log->sync_after_fork = 1;
    pthread_mutex_unlock(&log->queue_lock);

    while (list != NULL) {
        tl_node *next = list->next;
        free(list);
        list = next;
    }
}

static int logger_is_async(const tl_logger *log)
{
    return log->queue_bytes > 0 && !log->sync_after_fork;
}

/* ------------------------------------------------------------------------- */
/* Async queue                                                               */
/* ------------------------------------------------------------------------- */

static void add_wait_ms(struct timespec *ts, unsigned ms)
{
    ts->tv_sec += (time_t)(ms / 1000u);
    ts->tv_nsec += (long)(ms % 1000u) * 1000000L;
    if (ts->tv_nsec >= 1000000000L) {
        ts->tv_sec += 1;
        ts->tv_nsec -= 1000000000L;
    }
}

static int enqueue_record(tl_logger *log, tl_level level,
                          const char *data, size_t len)
{
    if (len > log->queue_bytes) {
        pthread_mutex_lock(&log->queue_lock);
        ++log->dropped;
        pthread_mutex_unlock(&log->queue_lock);
        return -EAGAIN;
    }

    tl_node *node = (tl_node *)malloc(sizeof(*node) + len + 1);
    if (node == NULL) {
        pthread_mutex_lock(&log->queue_lock);
        ++log->dropped;
        pthread_mutex_unlock(&log->queue_lock);
        return -ENOMEM;
    }
    node->next = NULL;
    node->len = len;
    node->level = (unsigned char)level;
    memcpy(node->data, data, len);
    node->data[len] = '\0';

    pthread_mutex_lock(&log->queue_lock);
    if (log->closing) {
        pthread_mutex_unlock(&log->queue_lock);
        free(node);
        return -ECANCELED;
    }

    if (log->queue_bytes - log->queued_bytes < len) {
        if (log->queue_mode == TL_QUEUE_DROP) {
            ++log->dropped;
            pthread_mutex_unlock(&log->queue_lock);
            free(node);
            return -EAGAIN;
        }
        if (log->queue_mode == TL_QUEUE_OVERWRITE) {
            while (log->head != NULL &&
                   log->queue_bytes - log->queued_bytes < len) {
                tl_node *old = log->head;
                log->head = old->next;
                if (log->head == NULL) log->tail = NULL;
                log->queued_bytes -= old->len;
                --log->queued_records;
                ++log->dropped;
                free(old);
            }
        } else { /* TL_QUEUE_BLOCK */
            int timed_out = 0;
            struct timespec deadline;
            if (log->block_timeout_ms > 0) {
                clock_gettime(CLOCK_MONOTONIC, &deadline);
                add_wait_ms(&deadline, log->block_timeout_ms);
            }
            while (log->queue_bytes - log->queued_bytes < len &&
                   !log->closing && !timed_out) {
                if (log->block_timeout_ms == 0) {
                    pthread_cond_wait(&log->not_full, &log->queue_lock);
                } else if (pthread_cond_timedwait(&log->not_full,
                                                  &log->queue_lock,
                                                  &deadline) == ETIMEDOUT) {
                    timed_out = 1;
                }
            }
            if (log->closing) {
                pthread_mutex_unlock(&log->queue_lock);
                free(node);
                return -ECANCELED;
            }
            if (timed_out && log->queue_bytes - log->queued_bytes < len) {
                ++log->dropped;
                pthread_mutex_unlock(&log->queue_lock);
                free(node);
                return -EAGAIN;
            }
        }
    }

    if (log->tail != NULL) {
        log->tail->next = node;
    } else {
        log->head = node;
    }
    log->tail = node;
    log->queued_bytes += len;
    ++log->queued_records;
    if (log->queued_bytes > log->queue_high_water) {
        log->queue_high_water = log->queued_bytes;
    }
    pthread_cond_signal(&log->not_empty);
    pthread_mutex_unlock(&log->queue_lock);
    return 0;
}

static void *worker_main(void *arg)
{
    tl_logger *log = (tl_logger *)arg;

    for (;;) {
        pthread_mutex_lock(&log->queue_lock);
        while (log->head == NULL && !log->closing) {
            pthread_cond_wait(&log->not_empty, &log->queue_lock);
        }
        if (log->head == NULL && log->closing) {
            pthread_mutex_unlock(&log->queue_lock);
            break;
        }

        tl_node *batch_head = NULL;
        tl_node *batch_tail = NULL;
        size_t batch_count = 0;
        size_t batch_bytes = 0;
        while (log->head != NULL && batch_count < TL_BATCH_RECORDS &&
               (batch_count == 0 ||
                batch_bytes + log->head->len <= TL_BATCH_BYTES)) {
            tl_node *node = log->head;
            log->head = node->next;
            if (log->head == NULL) log->tail = NULL;
            log->queued_bytes -= node->len;
            --log->queued_records;
            node->next = NULL;
            if (batch_tail != NULL) {
                batch_tail->next = node;
            } else {
                batch_head = node;
            }
            batch_tail = node;
            ++batch_count;
            batch_bytes += node->len;
        }
        log->worker_busy = 1;
        pthread_cond_broadcast(&log->not_full);
        pthread_mutex_unlock(&log->queue_lock);

        pthread_mutex_lock(&log->file_lock);
        shared_lock(log);
        while (batch_head != NULL) {
            tl_node *next = batch_head->next;
            (void)deliver_locked(log, (tl_level)batch_head->level,
                                 (const char *)batch_head->data, batch_head->len);
            free(batch_head);
            batch_head = next;
        }
        shared_unlock(log);
        pthread_mutex_unlock(&log->file_lock);
        pthread_mutex_lock(&log->queue_lock);
        log->worker_busy = 0;
        if (log->head == NULL) {
            pthread_cond_broadcast(&log->idle);
        }
        pthread_mutex_unlock(&log->queue_lock);
    }
    return NULL;
}


/* ------------------------------------------------------------------------- */
/* Public API                                                                */
/* ------------------------------------------------------------------------- */

int tl_open(tl_logger **out, const tl_config *cfg)
{
    if (out == NULL || cfg == NULL) return -EINVAL;
    *out = NULL;
    if (cfg->path == NULL || cfg->path[0] == '\0') return -EINVAL;
    if (!level_valid(cfg->level)) return -EINVAL;
    if (cfg->queue_mode > (unsigned)TL_QUEUE_OVERWRITE) return -EINVAL;
    if (cfg->file_perm > 0777) return -EINVAL;
    if ((cfg->flags & ~TL_FLAG_ALL) != 0) return -EINVAL;
    if ((cfg->flags & TL_FLAG_COMPRESS) && !TL_HAVE_ZLIB) return -ENOTSUP;

    tl_logger *log = (tl_logger *)calloc(1, sizeof(*log));
    if (log == NULL) return -ENOMEM;
    log->fd = -1;
    log->lock_fd = -1;
    log->path = strdup(cfg->path);
    if (log->path == NULL) {
        free(log);
        return -ENOMEM;
    }
    if (cfg->flags & TL_FLAG_PROCESS_SUFFIX) {
        size_t need = strlen(log->path) + 1 + 24;
        char *suffixed = (char *)malloc(need);
        if (suffixed == NULL) {
            free(log->path);
            free(log);
            return -ENOMEM;
        }
        snprintf(suffixed, need, "%s.%ld", log->path, (long)getpid());
        free(log->path);
        log->path = suffixed;
    }
    log->max_size = cfg->max_size;
    log->max_files = cfg->max_files;
    log->file_perm = (cfg->file_perm != 0) ? cfg->file_perm : 0640;
    log->flags = cfg->flags;
    log->callback = cfg->callback;
    log->userdata = cfg->userdata;
    log->level = cfg->level;
    log->queue_bytes = cfg->queue_bytes;
    log->queue_mode = cfg->queue_mode;
    log->block_timeout_ms = cfg->block_timeout_ms;

    if (pthread_mutex_init(&log->file_lock, NULL) != 0) {
        free(log->path);
        free(log);
        return -ENOMEM;
    }
    if (pthread_mutex_init(&log->queue_lock, NULL) != 0) {
        pthread_mutex_destroy(&log->file_lock);
        free(log->path);
        free(log);
        return -ENOMEM;
    }
    if (pthread_cond_init(&log->not_empty, NULL) != 0) {
        pthread_mutex_destroy(&log->queue_lock);
        pthread_mutex_destroy(&log->file_lock);
        free(log->path);
        free(log);
        return -ENOMEM;
    }
    if (init_cond_monotonic(&log->not_full) != 0) {
        pthread_cond_destroy(&log->not_empty);
        pthread_mutex_destroy(&log->queue_lock);
        pthread_mutex_destroy(&log->file_lock);
        free(log->path);
        free(log);
        return -ENOMEM;
    }
    if (pthread_cond_init(&log->idle, NULL) != 0) {
        pthread_cond_destroy(&log->not_full);
        pthread_cond_destroy(&log->not_empty);
        pthread_mutex_destroy(&log->queue_lock);
        pthread_mutex_destroy(&log->file_lock);
        free(log->path);
        free(log);
        return -ENOMEM;
    }

    int rc = ensure_parent_dirs(log->path);
    if (rc == 0 && (log->flags & TL_FLAG_SHARED_FILE)) {
        size_t need = strlen(log->path) + 6;
        log->lock_path = (char *)malloc(need);
        if (log->lock_path == NULL) {
            rc = -ENOMEM;
        } else {
            snprintf(log->lock_path, need, "%s.lock", log->path);
            log->lock_fd = open(log->lock_path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
            if (log->lock_fd < 0) rc = -errno;
        }
    }
    if (rc == 0) rc = reopen_file(log);
    if (rc != 0) {
        if (log->lock_fd >= 0) close(log->lock_fd);
        pthread_cond_destroy(&log->idle);
        pthread_cond_destroy(&log->not_full);
        pthread_cond_destroy(&log->not_empty);
        pthread_mutex_destroy(&log->queue_lock);
        pthread_mutex_destroy(&log->file_lock);
        free(log->lock_path);
        free(log->path);
        free(log);
        return rc;
    }

    if (log->queue_bytes > 0) {
        int prc = pthread_create(&log->worker, NULL, worker_main, log);
        if (prc != 0) {
            close(log->fd);
            if (log->lock_fd >= 0) close(log->lock_fd);
            pthread_cond_destroy(&log->idle);
            pthread_cond_destroy(&log->not_full);
            pthread_cond_destroy(&log->not_empty);
            pthread_mutex_destroy(&log->queue_lock);
            pthread_mutex_destroy(&log->file_lock);
            free(log->lock_path);
            free(log->path);
            free(log);
            return -prc;
        }
        log->worker_started = 1;
    }

    registry_add(log);
    *out = log;
    return 0;
}

void tl_close(tl_logger *log)
{
    if (log == NULL) return;
    registry_remove(log);
    drain_child_backlog(log);

    pthread_mutex_lock(&log->queue_lock);
    log->closing = 1;
    pthread_cond_broadcast(&log->not_empty);
    pthread_cond_broadcast(&log->not_full);
    pthread_mutex_unlock(&log->queue_lock);

    if (log->worker_started) {
        (void)pthread_join(log->worker, NULL);
        log->worker_started = 0;
    }

    tl_node *leftover = NULL;
    pthread_mutex_lock(&log->queue_lock);
    leftover = log->head;
    log->head = NULL;
    log->tail = NULL;
    log->queued_bytes = 0;
    log->queued_records = 0;
    pthread_mutex_unlock(&log->queue_lock);
    while (leftover != NULL) {
        tl_node *next = leftover->next;
        free(leftover);
        leftover = next;
    }

    pthread_mutex_lock(&log->file_lock);
    if (log->fd >= 0) {
        close(log->fd);
        log->fd = -1;
    }
    if (log->lock_fd >= 0) {
        close(log->lock_fd);
        log->lock_fd = -1;
    }
    pthread_mutex_unlock(&log->file_lock);

    pthread_cond_destroy(&log->idle);
    pthread_cond_destroy(&log->not_full);
    pthread_cond_destroy(&log->not_empty);
    pthread_mutex_destroy(&log->queue_lock);
    pthread_mutex_destroy(&log->file_lock);
    free(log->lock_path);
    free(log->path);
    free(log);
}

int tl_flush(tl_logger *log)
{
    if (log == NULL) return -EINVAL;
    drain_child_backlog(log);

    if (logger_is_async(log)) {
        pthread_mutex_lock(&log->queue_lock);
        while (log->head != NULL || log->worker_busy) {
            pthread_cond_wait(&log->idle, &log->queue_lock);
        }
        pthread_mutex_unlock(&log->queue_lock);
    }

    int rc = 0;
    pthread_mutex_lock(&log->file_lock);
    shared_lock(log);
    if ((log->flags & TL_FLAG_SHARED_FILE) != 0) {
        rc = refresh_shared_locked(log);
    }
    if (rc != 0) {
        /* error already recorded below */
    } else if (log->fd < 0) {
        rc = -EBADF;
    } else if (fsync(log->fd) != 0) {
        rc = -errno;
    }
    shared_unlock(log);
    pthread_mutex_lock(&log->queue_lock);
    if (rc == 0) {
        ++log->flushes;
    } else {
        ++log->errors;
    }
    pthread_mutex_unlock(&log->queue_lock);
    pthread_mutex_unlock(&log->file_lock);
    return rc;
}

int tl_set_level(tl_logger *log, tl_level level)
{
    if (log == NULL || !level_valid(level)) return -EINVAL;
    pthread_mutex_lock(&log->queue_lock);
    log->level = level;
    pthread_mutex_unlock(&log->queue_lock);
    return 0;
}

tl_level tl_get_level(tl_logger *log)
{
    if (log == NULL) return TL_INFO;
    pthread_mutex_lock(&log->queue_lock);
    tl_level level = log->level;
    pthread_mutex_unlock(&log->queue_lock);
    return level;
}

int tl_enabled(tl_logger *log, tl_level level)
{
    if (log == NULL || !level_valid(level)) return 0;
    pthread_mutex_lock(&log->queue_lock);
    int enabled = (level >= log->level) ? 1 : 0;
    pthread_mutex_unlock(&log->queue_lock);
    return enabled;
}

int tl_get_stats(tl_logger *log, tl_stats *out)
{
    if (log == NULL || out == NULL) return -EINVAL;
    drain_child_backlog(log);
    pthread_mutex_lock(&log->queue_lock);
    out->written = log->written;
    out->bytes_written = log->bytes_written;
    out->dropped = log->dropped;
    out->errors = log->errors;
    out->flushes = log->flushes;
    out->queued_bytes = log->queued_bytes;
    out->queued_records = log->queued_records;
    out->queue_bytes = log->queue_bytes;
    out->queue_high_water = log->queue_high_water;
    pthread_mutex_unlock(&log->queue_lock);
    return 0;
}

int tl_vlog(tl_logger *log, tl_level level, const char *file, int line,
            const char *func, const char *fmt, va_list ap)
{
    if (log == NULL || fmt == NULL || !level_valid(level)) return -EINVAL;
    drain_child_backlog(log);

    pthread_mutex_lock(&log->queue_lock);
    int enabled = (level >= log->level) ? 1 : 0;
    pthread_mutex_unlock(&log->queue_lock);
    if (!enabled) return 0;

    char stack_buf[640];
    char *record = NULL;
    size_t len = 0;
    int heap = 0;
    int rc = build_record(level, file, line, func, fmt, ap,
                          stack_buf, sizeof(stack_buf), &record, &len, &heap);
    if (rc != 0) return rc;

    if (logger_is_async(log)) {
        rc = enqueue_record(log, level, record, len);
    } else {
        pthread_mutex_lock(&log->file_lock);
        shared_lock(log);
        rc = deliver_locked(log, level, record, len);
        shared_unlock(log);
        pthread_mutex_unlock(&log->file_lock);
    }
    if (heap) free(record);
    return rc;
}

int tl_log(tl_logger *log, tl_level level, const char *file, int line,
           const char *func, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int rc = tl_vlog(log, level, file, line, func, fmt, ap);
    va_end(ap);
    return rc;
}
