/*
 * TinyLog 1.x tlog_* compatibility shim.
 *
 * The shim keeps the process-global root logger and stream handles of the 1.x
 * API and maps them onto independent TinyLog 2.x tl_logger instances.
 *
 * SPDX-License-Identifier: MIT
 */
#define _POSIX_C_SOURCE 200809L

#include "tlog.h"
#include "tinylog/tlog.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define COMPAT_DEFAULT_BUFF (128 * 1024)
#define COMPAT_DEFAULT_LOG_SIZE (50 * 1024 * 1024)
#define COMPAT_MAX_FORMAT_BUF 65536

struct tlog_log {
    tl_logger *tl;
    char *path;
    int max_size;
    unsigned max_files;
    int buffsize;
    unsigned flags;
    mode_t file_perm;
    mode_t archive_perm;
    int screen;
    int max_line_size;
    tlog_output_func output;
    void *private_data;
    struct tlog_log *next;
    int is_root;
};

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static struct tlog_log *g_root;
static struct tlog_log *g_logs;
static tlog_level g_level = TLOG_INFO;
static tlog_format_func g_format;
static tlog_log_output_func g_global_output;
static void *g_global_output_private;
static int g_early_enable = 1;
static int g_early_no_prefix;
static int g_early_color;

static char *compat_strdup(const char *s)
{
    size_t n;
    char *p;

    if (s == NULL) {
        return NULL;
    }
    n = strlen(s) + 1;
    p = (char *)malloc(n);
    if (p != NULL) {
        memcpy(p, s, n);
    }
    return p;
}

static tl_level compat_tl_level(tlog_level level)
{
    switch (level) {
    case TLOG_DEBUG:
        return TL_DEBUG;
    case TLOG_INFO:
        return TL_INFO;
    case TLOG_NOTICE:
        return TL_INFO;
    case TLOG_WARN:
        return TL_WARN;
    case TLOG_ERROR:
        return TL_ERROR;
    case TLOG_FATAL:
        return TL_FATAL;
    default:
        return TL_INFO;
    }
}

static const char *compat_level_name(tlog_level level)
{
    switch (level) {
    case TLOG_DEBUG:
        return "DEBUG";
    case TLOG_INFO:
        return "INFO";
    case TLOG_NOTICE:
        return "NOTICE";
    case TLOG_WARN:
        return "WARN";
    case TLOG_ERROR:
        return "ERROR";
    case TLOG_FATAL:
        return "FATAL";
    case TLOG_OFF:
        return "OFF";
    default:
        return NULL;
    }
}

static void compat_fill_time(struct tlog_time *tm)
{
    struct timeval tv;
    struct tm lt;
    time_t sec;

    memset(tm, 0, sizeof(*tm));
    if (gettimeofday(&tv, NULL) != 0) {
        return;
    }
    sec = (time_t)tv.tv_sec;
    if (localtime_r(&sec, &lt) == NULL) {
        return;
    }
    tm->year = lt.tm_year + 1900;
    tm->mon = (unsigned char)(lt.tm_mon + 1);
    tm->mday = (unsigned char)lt.tm_mday;
    tm->hour = (unsigned char)lt.tm_hour;
    tm->min = (unsigned char)lt.tm_min;
    tm->sec = (unsigned char)lt.tm_sec;
    tm->usec = (unsigned int)(tv.tv_usec > 0 ? tv.tv_usec : 0);
}

static void compat_build_config(const struct tlog_log *log, const char *path,
                                tl_config *cfg)
{
    unsigned flags = 0;

    memset(cfg, 0, sizeof(*cfg));
    cfg->path = path;
    cfg->max_size = (size_t)log->max_size;
    cfg->max_files = log->max_files;
    cfg->file_perm = (unsigned)(log->file_perm != 0 ? log->file_perm : 0640);
    cfg->level = TL_DEBUG;
    if (log->buffsize > 0) {
        cfg->queue_bytes = (size_t)log->buffsize;
    } else {
        cfg->queue_bytes = COMPAT_DEFAULT_BUFF;
    }
    cfg->queue_mode = (log->flags & TLOG_NONBLOCK) ? TL_QUEUE_DROP : TL_QUEUE_BLOCK;
    cfg->block_timeout_ms = 0;
    cfg->callback = NULL;
    cfg->userdata = NULL;

#ifdef TINYLOG_HAVE_ZLIB
    if ((log->flags & TLOG_NOCOMPRESS) == 0) {
        flags |= TL_FLAG_COMPRESS;
    }
#else
    (void)flags;
#endif
    if (log->flags & TLOG_MULTI_WRITE) {
        flags |= TL_FLAG_SHARED_FILE;
    }
    if (log->screen || ((log->flags & TLOG_SCREEN_COLOR) && isatty(STDOUT_FILENO))) {
        flags |= TL_FLAG_CONSOLE;
    }
    if ((log->flags & TLOG_SCREEN_COLOR) && isatty(STDOUT_FILENO)) {
        flags |= TL_FLAG_CONSOLE_COLOR;
    }
    cfg->flags = flags;
}

static int compat_write_callback(struct tlog_log *log, tlog_level level,
                                 const char *file, int line, const char *func,
                                 const char *format, va_list ap)
{
    char stack_buf[8192];
    char *buf = stack_buf;
    size_t cap = sizeof(stack_buf);
    size_t used = 0;
    struct tlog_loginfo info;
    int n;
    va_list cp;
    int rc = 0;

    memset(&info, 0, sizeof(info));
    info.level = level;
    info.file = file;
    info.line = line;
    info.func = func;
    compat_fill_time(&info.time);

    if (log == g_root && g_format != NULL) {
        for (;;) {
            va_copy(cp, ap);
            n = g_format(buf, (int)cap, &info, log->private_data, format, cp);
            va_end(cp);
            if (n >= 0 && (size_t)n < cap) {
                used = (size_t)n;
                break;
            }
            if (cap >= COMPAT_MAX_FORMAT_BUF) {
                return -1;
            }
            cap *= 2;
            if (cap > COMPAT_MAX_FORMAT_BUF) {
                cap = COMPAT_MAX_FORMAT_BUF;
            }
            if (buf != stack_buf) {
                free(buf);
            }
            buf = (char *)malloc(cap);
            if (buf == NULL) {
                return -ENOMEM;
            }
        }
    } else {
        va_copy(cp, ap);
        n = vsnprintf(NULL, 0, format, cp);
        va_end(cp);
        if (n < 0) {
            return -EINVAL;
        }
        cap = (size_t)n + 2;
        if (cap > COMPAT_MAX_FORMAT_BUF) {
            cap = COMPAT_MAX_FORMAT_BUF;
        }
        if (cap > sizeof(stack_buf)) {
            buf = (char *)malloc(cap);
            if (buf == NULL) {
                return -ENOMEM;
            }
        }
        va_copy(cp, ap);
        n = vsnprintf(buf, cap, format, cp);
        va_end(cp);
        if (n < 0) {
            rc = -EINVAL;
            goto out;
        }
        used = strlen(buf);
        if (used + 1 >= cap) {
            used = cap - 2;
            buf[used] = '\n';
            buf[used + 1] = '\0';
        } else if (used == 0 || buf[used - 1] != '\n') {
            buf[used++] = '\n';
            buf[used] = '\0';
        }
    }

    if (log != g_root && log->output != NULL) {
        rc = log->output(log, buf, (int)used);
    } else if (log == g_root && g_global_output != NULL) {
        rc = g_global_output(&info, buf, (int)used, g_global_output_private);
    } else if (log->output != NULL) {
        rc = log->output(log, buf, (int)used);
    }

out:
    if (buf != stack_buf) {
        free(buf);
    }
    return rc == 0 ? 0 : -1;
}

static int compat_emit(struct tlog_log *log, tlog_level level, const char *file,
                       int line, const char *func, const char *format, va_list ap)
{
    int use_output;

    if (log == NULL || log->tl == NULL || format == NULL) {
        return -EINVAL;
    }
    use_output = (log == g_root) ? (g_global_output != NULL) : (log->output != NULL);
    if (use_output) {
        return compat_write_callback(log, level, file, line, func, format, ap);
    }
    return tl_vlog(log->tl, compat_tl_level(level), file, line, func, format, ap);
}

static int compat_emit_raw(struct tlog_log *log, const char *buff, int bufflen)
{
    const char *text = (buff != NULL) ? buff : "";
    int use_output;

    if (log == NULL || log->tl == NULL || bufflen < 0) {
        return -1;
    }
    use_output = (log == g_root) ? (g_global_output != NULL) : (log->output != NULL);
    if (!use_output) {
        return tl_log(log->tl, TL_INFO, "tlog", 0, "tlog_write", "%.*s",
                      bufflen, text);
    }
    {
        struct tlog_loginfo info;
        char stack_buf[8192];
        char *buf = stack_buf;
        size_t n = (size_t)bufflen;
        int rc;

        memset(&info, 0, sizeof(info));
        info.level = TLOG_INFO;
        info.file = "tlog";
        info.line = 0;
        info.func = "tlog_write";
        compat_fill_time(&info.time);
        if (n + 2 > sizeof(stack_buf)) {
            buf = (char *)malloc(n + 2);
            if (buf == NULL) {
                return -ENOMEM;
            }
        }
        if (n > 0) {
            memcpy(buf, text, n);
        }
        if (n == 0 || buf[n - 1] != '\n') {
            buf[n++] = '\n';
        }
        buf[n] = '\0';
        if (log == g_root) {
            rc = g_global_output(&info, buf, (int)n, g_global_output_private);
        } else {
            rc = log->output(log, buf, (int)n);
        }
        if (buf != stack_buf) {
            free(buf);
        }
        return rc == 0 ? 0 : -1;
    }
}

static struct tlog_log *compat_create(const char *logfile, int maxlogsize,
                                      int maxlogcount, int buffsize,
                                      unsigned int flag)
{
    struct tlog_log *log;
    tl_config cfg;
    int rc;

    if (logfile == NULL || logfile[0] == '\0') {
        return NULL;
    }
    if (buffsize > 0 && buffsize < 16384) {
        return NULL;
    }
    log = (struct tlog_log *)calloc(1, sizeof(*log));
    if (log == NULL) {
        return NULL;
    }
    log->path = compat_strdup(logfile);
    if (log->path == NULL) {
        free(log);
        return NULL;
    }
    log->max_size = (maxlogsize >= 0) ? maxlogsize : COMPAT_DEFAULT_LOG_SIZE;
    log->max_files = (maxlogcount > 0) ? (unsigned)maxlogcount : 0;
    log->buffsize = (buffsize > 0) ? buffsize : COMPAT_DEFAULT_BUFF;
    log->flags = flag;
    log->file_perm = 0640;
    log->archive_perm = 0440;
    log->screen = ((flag & TLOG_SCREEN) != 0) ? 1 : 0;
    log->max_line_size = TLOG_MAX_LINE_LEN;

    compat_build_config(log, log->path, &cfg);
    rc = tl_open(&log->tl, &cfg);
    if (rc != 0) {
        free(log->path);
        free(log);
        return NULL;
    }
    log->next = g_logs;
    g_logs = log;
    return log;
}

static int compat_reopen_locked(struct tlog_log *log, const char *new_path)
{
    tl_config cfg;
    tl_logger *new_tl = NULL;
    char *path_copy;
    int rc;

    path_copy = compat_strdup(new_path);
    if (path_copy == NULL) {
        return -1;
    }
    compat_build_config(log, path_copy, &cfg);
    rc = tl_open(&new_tl, &cfg);
    if (rc != 0) {
        free(path_copy);
        return -1;
    }
    tl_close(log->tl);
    log->tl = new_tl;
    free(log->path);
    log->path = path_copy;
    return 0;
}

void tlog_set_private(tlog_log *log, void *private_data)
{
    if (log != NULL) {
        log->private_data = private_data;
    }
}

void *tlog_get_private(tlog_log *log)
{
    return (log != NULL) ? log->private_data : NULL;
}

tlog_log *tlog_get_root(void)
{
    return g_root;
}

int tlog_localtime(struct tlog_time *tm)
{
    if (tm == NULL) {
        return -1;
    }
    compat_fill_time(tm);
    return 0;
}

int tlog_ext(tlog_level level, const char *file, int line, const char *func,
             void *userptr, const char *format, ...)
{
    va_list ap;
    int rc;

    (void)userptr;
    if (format == NULL || (int)level < 0 || level >= TLOG_OFF) {
        return 0;
    }
    if (level < g_level || g_root == NULL) {
        return 0;
    }
    va_start(ap, format);
    rc = compat_emit(g_root, level, file, line, func, format, ap);
    va_end(ap);
    return rc;
}

int tlog_vext(tlog_level level, const char *file, int line, const char *func,
              void *userptr, const char *format, va_list ap)
{
    (void)userptr;
    if (format == NULL || (int)level < 0 || level >= TLOG_OFF) {
        return 0;
    }
    if (level < g_level || g_root == NULL) {
        return 0;
    }
    return compat_emit(g_root, level, file, line, func, format, ap);
}

int tlog_write_log(const char *buff, int bufflen)
{
    if (g_root == NULL) {
        return -1;
    }
    return compat_emit_raw(g_root, buff, bufflen);
}

int tlog_write(struct tlog_log *log, const char *buff, int bufflen)
{
    return compat_emit_raw(log, buff, bufflen);
}

int tlog_setlevel(tlog_level level)
{
    if ((int)level < 0 || level >= TLOG_END) {
        return -1;
    }
    g_level = level;
    return 0;
}

int tlog_log_enabled(tlog_level level)
{
    if ((int)level < 0 || level >= TLOG_OFF) {
        return 0;
    }
    return (level >= g_level) ? 1 : 0;
}

tlog_level tlog_getlevel(void)
{
    return g_level;
}

const char *tlog_get_level_string(tlog_level level)
{
    return compat_level_name(level);
}

void tlog_setlogscreen(int enable)
{
    tlog_logscreen(g_root, enable);
}

void tlog_logscreen(tlog_log *log, int enable)
{
    int wanted;

    if (log == NULL) {
        return;
    }
    wanted = (enable != 0) ? 1 : 0;
    pthread_mutex_lock(&g_lock);
    if (log->screen != wanted) {
        log->screen = wanted;
        (void)compat_reopen_locked(log, log->path);
    }
    pthread_mutex_unlock(&g_lock);
}

void tlog_set_maxlog_count(int count)
{
    tlog_logcount(g_root, count);
}

void tlog_logcount(tlog_log *log, int count)
{
    unsigned wanted;

    if (log == NULL) {
        return;
    }
    wanted = (count > 0) ? (unsigned)count : 0;
    pthread_mutex_lock(&g_lock);
    if (log->max_files != wanted) {
        log->max_files = wanted;
        (void)compat_reopen_locked(log, log->path);
    }
    pthread_mutex_unlock(&g_lock);
}

void tlog_set_maxline_size(tlog_log *log, int size)
{
    if (log == NULL) {
        return;
    }
    if (size < 128) {
        size = 128;
    } else if (size > 8192) {
        size = 8192;
    }
    log->max_line_size = size;
}

void tlog_set_permission(tlog_log *log, mode_t file, mode_t archive)
{
    if (log == NULL) {
        return;
    }
    pthread_mutex_lock(&g_lock);
    log->file_perm = file;
    log->archive_perm = archive;
    (void)compat_reopen_locked(log, log->path);
    pthread_mutex_unlock(&g_lock);
}

int tlog_init(const char *logfile, int maxlogsize, int maxlogcount,
              int buffsize, unsigned int flag)
{
    struct tlog_log *log;

    pthread_mutex_lock(&g_lock);
    if (g_root != NULL) {
        pthread_mutex_unlock(&g_lock);
        fprintf(stderr, "tlog: already initialized.\n");
        return -1;
    }
    if (buffsize > 0 && buffsize < 16384) {
        pthread_mutex_unlock(&g_lock);
        fprintf(stderr, "tlog: buffer size is invalid.\n");
        return -1;
    }
    log = compat_create(logfile, maxlogsize, maxlogcount, buffsize, flag);
    if (log == NULL) {
        pthread_mutex_unlock(&g_lock);
        fprintf(stderr, "tlog: init tlog root failed.\n");
        return -1;
    }
    log->is_root = 1;
    g_root = log;
    pthread_mutex_unlock(&g_lock);
    return 0;
}

static void compat_destroy_locked(struct tlog_log *log)
{
    struct tlog_log **pp;

    pp = &g_logs;
    while (*pp != NULL) {
        if (*pp == log) {
            *pp = log->next;
            break;
        }
        pp = &(*pp)->next;
    }
    if (g_root == log) {
        g_root = NULL;
    }
    tl_close(log->tl);
    free(log->path);
    free(log);
}

void tlog_exit(void)
{
    pthread_mutex_lock(&g_lock);
    while (g_logs != NULL) {
        compat_destroy_locked(g_logs);
    }
    g_root = NULL;
    g_format = NULL;
    g_global_output = NULL;
    g_global_output_private = NULL;
    g_early_enable = 1;
    g_early_no_prefix = 0;
    g_early_color = 0;
    pthread_mutex_unlock(&g_lock);
}

tlog_log *tlog_open(const char *logfile, int maxlogsize, int maxlogcount,
                    int buffsize, unsigned int flag)
{
    struct tlog_log *log;

    pthread_mutex_lock(&g_lock);
    if (g_root == NULL) {
        pthread_mutex_unlock(&g_lock);
        fprintf(stderr, "tlog: tlog is not initialized.\n");
        return NULL;
    }
    log = compat_create(logfile, maxlogsize, maxlogcount, buffsize, flag);
    pthread_mutex_unlock(&g_lock);
    return log;
}

void tlog_close(tlog_log *log)
{
    if (log == NULL) {
        return;
    }
    pthread_mutex_lock(&g_lock);
    compat_destroy_locked(log);
    pthread_mutex_unlock(&g_lock);
}

void tlog_rename_logfile(tlog_log *log, const char *logfile)
{
    if (log == NULL || logfile == NULL || logfile[0] == '\0') {
        return;
    }
    pthread_mutex_lock(&g_lock);
    (void)compat_reopen_locked(log, logfile);
    pthread_mutex_unlock(&g_lock);
}

void tlog_set_logfile(const char *logfile)
{
    tlog_rename_logfile(g_root, logfile);
}

int tlog_printf(tlog_log *log, const char *format, ...)
{
    va_list ap;
    int rc;

    if (log == NULL || format == NULL) {
        return -1;
    }
    va_start(ap, format);
    rc = compat_emit(log, TLOG_INFO, "tlog", 0, "tlog_printf", format, ap);
    va_end(ap);
    return rc;
}

int tlog_vprintf(tlog_log *log, const char *format, va_list ap)
{
    if (log == NULL || format == NULL) {
        return -1;
    }
    return compat_emit(log, TLOG_INFO, "tlog", 0, "tlog_vprintf", format, ap);
}

int tlog_reg_output_func(tlog_log *log, tlog_output_func output)
{
    if (log == NULL || log == g_root) {
        return -1;
    }
    log->output = output;
    return 0;
}

int tlog_reg_format_func(tlog_format_func callback)
{
    pthread_mutex_lock(&g_lock);
    g_format = callback;
    pthread_mutex_unlock(&g_lock);
    return 0;
}

int tlog_reg_log_output_func(tlog_log_output_func output, void *private_data)
{
    pthread_mutex_lock(&g_lock);
    g_global_output = output;
    g_global_output_private = private_data;
    if (g_root != NULL) {
        g_root->private_data = private_data;
    }
    pthread_mutex_unlock(&g_lock);
    return 0;
}

void tlog_set_early_printf(int enable, int no_prefix, int color)
{
    g_early_enable = (enable != 0) ? 1 : 0;
    g_early_no_prefix = (no_prefix != 0) ? 1 : 0;
    g_early_color = (color != 0) ? 1 : 0;
}

void tlog_reg_early_printf_callback(tlog_early_print_func callback)
{
    (void)callback;
}

void tlog_reg_early_printf_output_callback(tlog_log_output_func callback,
                                           int log_screen, void *private_data)
{
    (void)callback;
    (void)log_screen;
    (void)private_data;
}

int tlog_stdout_with_color(tlog_level level, const char *buff, int bufflen)
{
    static const char *const colors[] = {
        "\x1b[36m", "\x1b[32m", "\x1b[33m", "\x1b[33m", "\x1b[31m", "\x1b[1;31m"
    };
    const char *color = NULL;
    int use_color = isatty(STDOUT_FILENO);
    int idx = (int)level;

    if (buff == NULL || bufflen < 0) {
        return -1;
    }
    if (idx >= 0 && idx < (int)(sizeof(colors) / sizeof(colors[0]))) {
        color = colors[idx];
    }
    if (use_color && color != NULL) {
        (void)fwrite(color, 1, strlen(color), stdout);
    }
    if (bufflen > 0) {
        (void)fwrite(buff, 1, (size_t)bufflen, stdout);
    }
    if (use_color && color != NULL) {
        (void)fwrite("\x1b[0m", 1, 4, stdout);
    }
    return 0;
}
