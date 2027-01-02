/*
 * TinyLog 1.x compatibility header (tlog_* API).
 *
 * This header lets sources written for pymumu/tinylog's 1.x tlog_* API build
 * against TinyLog 2.x. It is a shim over <tinylog/tlog.h>, not the native API;
 * new code should use the tl_* API directly.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef TLOG_H
#define TLOG_H

#include <stdarg.h>
#include <sys/stat.h>
#include <sys/types.h>

#ifdef __cplusplus
#include <iostream>
#include <sstream>
#include <string>
extern "C" {
#endif

typedef enum {
    TLOG_DEBUG = 0,
    TLOG_INFO = 1,
    TLOG_NOTICE = 2,
    TLOG_WARN = 3,
    TLOG_ERROR = 4,
    TLOG_FATAL = 5,
    TLOG_OFF = 6,
    TLOG_END = 7
} tlog_level;

#if defined(__GNUC__) || defined(__clang__)
#define TINYLOG_COMPAT_PACKED __attribute__((packed))
#else
#define TINYLOG_COMPAT_PACKED
#endif

struct tlog_time {
    int year;
    unsigned int usec;
    unsigned char mon;
    unsigned char mday;
    unsigned char hour;
    unsigned char min;
    unsigned char sec;
} TINYLOG_COMPAT_PACKED;

#ifndef TLOG_MAX_LINE_LEN
#define TLOG_MAX_LINE_LEN (1024)
#endif

/* TLOG flags. Unsupported flags are accepted and ignored by the shim. */
#define TLOG_NOCOMPRESS (1 << 0)
#define TLOG_SEGMENT (1 << 1)
#define TLOG_MULTI_WRITE (1 << 2)
#define TLOG_NONBLOCK (1 << 3)
#define TLOG_SCREEN (1 << 4)
#define TLOG_SUPPORT_FORK (1 << 5)
#define TLOG_SCREEN_COLOR (1 << 6)
#define TLOG_FORMAT_NO_PREFIX (1 << 7)

struct tlog_loginfo {
    tlog_level level;
    const char *file;
    const char *func;
    int line;
    struct tlog_time time;
} TINYLOG_COMPAT_PACKED;

#ifndef BASE_FILE_NAME
#define BASE_FILE_NAME (__FILE__)
#endif

#define TINYLOG_COMPAT_TLOG_2(level, format) \
    tlog_ext((level), BASE_FILE_NAME, __LINE__, __func__, NULL, (format))
#define TINYLOG_COMPAT_TLOG_N(level, format, ...) \
    tlog_ext((level), BASE_FILE_NAME, __LINE__, __func__, NULL, (format), __VA_ARGS__)
#define TINYLOG_COMPAT_TLOG_SELECT(_1, _2, _3, _4, _5, _6, _7, _8, _9, _10, \
                                   _11, _12, _13, _14, _15, _16, _17, _18, _19, _20, \
                                   NAME, ...) NAME
#define tlog(...) \
    TINYLOG_COMPAT_TLOG_SELECT(__VA_ARGS__, \
        TINYLOG_COMPAT_TLOG_N, TINYLOG_COMPAT_TLOG_N, TINYLOG_COMPAT_TLOG_N, \
        TINYLOG_COMPAT_TLOG_N, TINYLOG_COMPAT_TLOG_N, TINYLOG_COMPAT_TLOG_N, \
        TINYLOG_COMPAT_TLOG_N, TINYLOG_COMPAT_TLOG_N, TINYLOG_COMPAT_TLOG_N, \
        TINYLOG_COMPAT_TLOG_N, TINYLOG_COMPAT_TLOG_N, TINYLOG_COMPAT_TLOG_N, \
        TINYLOG_COMPAT_TLOG_N, TINYLOG_COMPAT_TLOG_N, TINYLOG_COMPAT_TLOG_N, \
        TINYLOG_COMPAT_TLOG_N, TINYLOG_COMPAT_TLOG_N, TINYLOG_COMPAT_TLOG_N, \
        TINYLOG_COMPAT_TLOG_2, TINYLOG_COMPAT_TLOG_INVALID)(__VA_ARGS__)

int tlog_ext(tlog_level level, const char *file, int line, const char *func,
             void *userptr, const char *format, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 6, 7)))
#endif
    ;
int tlog_vext(tlog_level level, const char *file, int line, const char *func,
              void *userptr, const char *format, va_list ap);

int tlog_write_log(const char *buff, int bufflen);

int tlog_setlevel(tlog_level level);
int tlog_log_enabled(tlog_level level);
tlog_level tlog_getlevel(void);

void tlog_set_logfile(const char *logfile);
void tlog_setlogscreen(int enable);
const char *tlog_get_level_string(tlog_level level);
void tlog_set_maxlog_count(int count);

int tlog_init(const char *logfile, int maxlogsize, int maxlogcount,
              int buffsize, unsigned int flag);
void tlog_exit(void);

typedef int (*tlog_format_func)(char *buff, int maxlen,
                                struct tlog_loginfo *info, void *userptr,
                                const char *format, va_list ap);
int tlog_reg_format_func(tlog_format_func callback);

typedef int (*tlog_log_output_func)(struct tlog_loginfo *info, const char *buff,
                                    int bufflen, void *private_data);
int tlog_reg_log_output_func(tlog_log_output_func output, void *private_data);

void tlog_set_early_printf(int enable, int no_prefix, int color);
typedef void (*tlog_early_print_func)(struct tlog_loginfo *loginfo,
                                      const char *format, va_list ap);
void tlog_reg_early_printf_callback(tlog_early_print_func callback);
void tlog_reg_early_printf_output_callback(tlog_log_output_func callback,
                                           int log_screen, void *private_data);

struct tlog_log;
typedef struct tlog_log tlog_log;

tlog_log *tlog_get_root(void);

tlog_log *tlog_open(const char *logfile, int maxlogsize, int maxlogcount,
                    int buffsize, unsigned int flag);
int tlog_write(struct tlog_log *log, const char *buff, int bufflen);
void tlog_close(tlog_log *log);
void tlog_rename_logfile(struct tlog_log *log, const char *logfile);

int tlog_printf(tlog_log *log, const char *format, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;
int tlog_vprintf(tlog_log *log, const char *format, va_list ap);
void tlog_logscreen(tlog_log *log, int enable);

typedef int (*tlog_output_func)(struct tlog_log *log, const char *buff, int bufflen);
int tlog_reg_output_func(tlog_log *log, tlog_output_func output);

void tlog_set_private(tlog_log *log, void *private_data);
void *tlog_get_private(tlog_log *log);

int tlog_localtime(struct tlog_time *tm);
void tlog_set_maxline_size(struct tlog_log *log, int size);
void tlog_logcount(struct tlog_log *log, int count);
void tlog_set_permission(struct tlog_log *log, mode_t file, mode_t archive);
int tlog_stdout_with_color(tlog_level level, const char *buff, int bufflen);

#ifdef __cplusplus
} /* extern "C" */

class Tlog {
public:
    Tlog(tlog_level level, const char *file, int line, const char *func, void *userptr)
        : level_(level), file_(file), line_(line), func_(func), userptr_(userptr) {}
    ~Tlog() { tlog_ext(level_, file_, line_, func_, userptr_, "%s", msg_.str().c_str()); }
    std::ostream &Stream() { return msg_; }
private:
    tlog_level level_;
    const char *file_;
    int line_;
    const char *func_;
    void *userptr_;
    std::ostringstream msg_;
};

class TlogOut {
public:
    explicit TlogOut(tlog_log *log) : log_(log) {}
    ~TlogOut()
    {
        if (log_ != NULL) {
            tlog_printf(log_, "%s", msg_.str().c_str());
        }
    }
    std::ostream &Stream() { return msg_; }
private:
    tlog_log *log_;
    std::ostringstream msg_;
};

#define Tlog_stream(level) \
    if (tlog_getlevel() <= (level)) Tlog((level), BASE_FILE_NAME, __LINE__, __func__, NULL).Stream()
#define tlog_debug Tlog_stream(TLOG_DEBUG)
#define tlog_info Tlog_stream(TLOG_INFO)
#define tlog_notice Tlog_stream(TLOG_NOTICE)
#define tlog_warn Tlog_stream(TLOG_WARN)
#define tlog_error Tlog_stream(TLOG_ERROR)
#define tlog_fatal Tlog_stream(TLOG_FATAL)
#define tlog_out(stream) TlogOut(stream).Stream()

#else /* !__cplusplus */
#define tlog_debug(...) tlog(TLOG_DEBUG, __VA_ARGS__)
#define tlog_info(...) tlog(TLOG_INFO, __VA_ARGS__)
#define tlog_notice(...) tlog(TLOG_NOTICE, __VA_ARGS__)
#define tlog_warn(...) tlog(TLOG_WARN, __VA_ARGS__)
#define tlog_error(...) tlog(TLOG_ERROR, __VA_ARGS__)
#define tlog_fatal(...) tlog(TLOG_FATAL, __VA_ARGS__)
#endif /* __cplusplus */

#endif /* TLOG_H */
