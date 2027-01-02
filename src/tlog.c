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
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

struct tl_logger {
    int fd;
    char *path;
    size_t max_size;
    unsigned max_files;
    unsigned file_perm;
    tl_level level;
    size_t file_size;
    pthread_mutex_t lock;
};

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

static char *join_index_path(const char *path, unsigned index)
{
    size_t need = strlen(path) + 1 + 10 + 1;
    char *out = (char *)malloc(need);
    if (out == NULL) return NULL;
    snprintf(out, need, "%s.%u", path, index);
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

/* Highest numeric suffix N among "<path>.<N>" files in the same directory. */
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
        if (errno != 0 || end == digits || *end != '\0') continue;
        if (value > 0 && value <= (unsigned long)UINT_MAX && (unsigned)value > highest) {
            highest = (unsigned)value;
        }
    }
    closedir(d);
    return highest;
}

/*
 * Rename the active file into the archive sequence:
 *   path        -> path.1        (newest archive)
 *   path.1      -> path.2
 *   ...
 * When max_files > 0 only path.1 .. path.<max_files> are kept.
 * When max_files == 0 all archives are kept (numbering continues).
 */
static int rename_archives(tl_logger *log)
{
    unsigned current = highest_archive_index(log->path);
    int rc = 0;

    if (log->max_files > 0 && current >= log->max_files) {
        unsigned i = log->max_files;
        while (i <= current) {
            char *p = join_index_path(log->path, i);
            if (p == NULL) return -ENOMEM;
            if (unlink(p) != 0 && errno != ENOENT) {
                rc = -errno;
                free(p);
                return rc;
            }
            free(p);
            if (i == UINT_MAX) break;
            ++i;
        }
        current = log->max_files - 1;
    }

    /* Shift every existing archive up by one so that path.1 is the newest. */
    for (unsigned j = current; j >= 1; --j) {
        char *src = join_index_path(log->path, j);
        char *dst = join_index_path(log->path, j + 1);
        if (src == NULL || dst == NULL) {
            free(src);
            free(dst);
            return -ENOMEM;
        }
        if (rename(src, dst) != 0 && errno != ENOENT) {
            rc = -errno;
            free(src);
            free(dst);
            return rc;
        }
        free(src);
        free(dst);
    }
    char *first = join_index_path(log->path, 1);
    if (first == NULL) return -ENOMEM;
    if (rename(log->path, first) != 0 && errno != ENOENT) rc = -errno;
    free(first);
    return rc;
}

static int rotate_locked(tl_logger *log)
{
    if (log->fd >= 0) {
        close(log->fd);
        log->fd = -1;
    }
    int rc = rename_archives(log);
    int reopen_rc = reopen_file(log);
    if (rc != 0) return rc;
    return reopen_rc;
}

static int write_locked(tl_logger *log, const char *buf, size_t len)
{
    if (log->fd < 0) return -EBADF;
    if (log->max_size > 0 && log->file_size > 0 &&
        (log->file_size >= log->max_size || len > log->max_size - log->file_size)) {
        int rc = rotate_locked(log);
        if (rc != 0) return rc;
    }
    int rc = write_full(log->fd, buf, len);
    if (rc != 0) return rc;
    log->file_size += len;
    return 0;
}

int tl_open(tl_logger **out, const tl_config *cfg)
{
    if (out == NULL || cfg == NULL) return -EINVAL;
    *out = NULL;
    if (cfg->path == NULL || cfg->path[0] == '\0') return -EINVAL;
    if (!level_valid(cfg->level)) return -EINVAL;

    tl_logger *log = (tl_logger *)calloc(1, sizeof(*log));
    if (log == NULL) return -ENOMEM;
    log->fd = -1;
    log->path = strdup(cfg->path);
    if (log->path == NULL) {
        free(log);
        return -ENOMEM;
    }
    log->max_size = cfg->max_size;
    log->max_files = cfg->max_files;
    log->file_perm = (cfg->file_perm != 0) ? cfg->file_perm : 0640;
    log->level = cfg->level;
    if (log->file_perm > 0777) {
        free(log->path);
        free(log);
        return -EINVAL;
    }

    int prc = pthread_mutex_init(&log->lock, NULL);
    if (prc != 0) {
        free(log->path);
        free(log);
        return -prc;
    }

    int rc = ensure_parent_dirs(log->path);
    if (rc == 0) rc = reopen_file(log);
    if (rc != 0) {
        pthread_mutex_destroy(&log->lock);
        free(log->path);
        free(log);
        return rc;
    }
    *out = log;
    return 0;
}

void tl_close(tl_logger *log)
{
    if (log == NULL) return;
    (void)tl_flush(log);
    pthread_mutex_lock(&log->lock);
    if (log->fd >= 0) {
        close(log->fd);
        log->fd = -1;
    }
    pthread_mutex_unlock(&log->lock);
    pthread_mutex_destroy(&log->lock);
    free(log->path);
    free(log);
}

int tl_flush(tl_logger *log)
{
    if (log == NULL) return -EINVAL;
    pthread_mutex_lock(&log->lock);
    int rc = 0;
    if (log->fd >= 0) {
        if (fsync(log->fd) != 0) rc = -errno;
    } else {
        rc = -EBADF;
    }
    pthread_mutex_unlock(&log->lock);
    return rc;
}

int tl_set_level(tl_logger *log, tl_level level)
{
    if (log == NULL || !level_valid(level)) return -EINVAL;
    pthread_mutex_lock(&log->lock);
    log->level = level;
    pthread_mutex_unlock(&log->lock);
    return 0;
}

tl_level tl_get_level(tl_logger *log)
{
    if (log == NULL) return TL_INFO;
    pthread_mutex_lock(&log->lock);
    tl_level level = log->level;
    pthread_mutex_unlock(&log->lock);
    return level;
}

int tl_enabled(tl_logger *log, tl_level level)
{
    if (log == NULL || !level_valid(level)) return 0;
    pthread_mutex_lock(&log->lock);
    int enabled = (level >= log->level) ? 1 : 0;
    pthread_mutex_unlock(&log->lock);
    return enabled;
}

int tl_vlog(tl_logger *log, tl_level level, const char *file, int line,
            const char *func, const char *fmt, va_list ap)
{
    if (log == NULL || fmt == NULL || !level_valid(level)) return -EINVAL;

    pthread_mutex_lock(&log->lock);
    int enabled = (level >= log->level) ? 1 : 0;
    pthread_mutex_unlock(&log->lock);
    if (!enabled) return 0;

    char stack_buf[640];
    char *record = NULL;
    size_t len = 0;
    int heap = 0;
    int rc = build_record(level, file, line, func, fmt, ap,
                          stack_buf, sizeof(stack_buf), &record, &len, &heap);
    if (rc != 0) return rc;

    pthread_mutex_lock(&log->lock);
    rc = write_locked(log, record, len);
    pthread_mutex_unlock(&log->lock);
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
