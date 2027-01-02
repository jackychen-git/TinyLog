/*
 * Tests for the 1.x tlog_* compatibility shim (include/tlog.h).
 */
#define _POSIX_C_SOURCE 200809L

#include "test_util.h"
#include "tlog.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#ifdef TINYLOG_HAVE_ZLIB
#include <zlib.h>
#endif

static int cb_calls;
static char cb_last[512];

static int stream_cb(tlog_log *log, const char *buff, int bufflen)
{
    (void)log;
    ++cb_calls;
    if (bufflen > 0) {
        size_t n = (size_t)bufflen < sizeof(cb_last) - 1 ? (size_t)bufflen : sizeof(cb_last) - 1;
        memcpy(cb_last, buff, n);
        cb_last[n] = '\0';
    }
    return 0;
}

static int global_calls;
static char global_last[512];

static int global_cb(struct tlog_loginfo *info, const char *buff, int bufflen, void *priv)
{
    (void)info;
    (void)priv;
    ++global_calls;
    if (bufflen > 0) {
        size_t n = (size_t)bufflen < sizeof(global_last) - 1 ? (size_t)bufflen : sizeof(global_last) - 1;
        memcpy(global_last, buff, n);
        global_last[n] = '\0';
    }
    return 0;
}

static int custom_format(char *buff, int maxlen, struct tlog_loginfo *info,
                         void *userptr, const char *format, va_list ap)
{
    int n = snprintf(buff, (size_t)maxlen, "FMT[%s|%s] ", info->file ? info->file : "-",
                     userptr ? (const char *)userptr : "-");
    if (n < 0 || n >= maxlen) return -1;
    va_list cp;
    va_copy(cp, ap);
    int m = vsnprintf(buff + n, (size_t)(maxlen - n), format, cp);
    va_end(cp);
    if (m < 0 || n + m >= maxlen) return -1;
    n += m;
    if (n == 0 || buff[n - 1] != '\n') {
        if (n + 1 >= maxlen) return -1;
        buff[n++] = '\n';
        buff[n] = '\0';
    }
    return n;
}

int main(void)
{
    char dir[128];
    char root_path[256];
    char root2_path[256];
    char stream_path[256];
    char gz_path[256];
    char *text;
    size_t len = 0;

    test_make_tmpdir(dir, sizeof(dir));
    snprintf(root_path, sizeof(root_path), "%s/root.log", dir);
    snprintf(root2_path, sizeof(root2_path), "%s/root2.log", dir);
    snprintf(stream_path, sizeof(stream_path), "%s/stream.log", dir);
    snprintf(gz_path, sizeof(gz_path), "%s/gz.log", dir);

    CHECK(strcmp(tlog_get_level_string(TLOG_WARN), "WARN") == 0);
    CHECK(strcmp(tlog_get_level_string(TLOG_OFF), "OFF") == 0);
    CHECK(tlog_get_level_string(TLOG_END) == NULL);
    CHECK(tlog_getlevel() == TLOG_INFO);

    /* Main root logger, uncompressed. */
    CHECK(tlog_init(root_path, 4 * 1024 * 1024, 3, 0, TLOG_NOCOMPRESS) == 0);
    CHECK(tlog_init(root_path, 1024, 1, 0, TLOG_NOCOMPRESS) == -1);
    CHECK(tlog_get_root() != NULL);
    CHECK(tlog_log_enabled(TLOG_INFO) == 1);
    CHECK(tlog_log_enabled(TLOG_DEBUG) == 0);

    tlog_debug("filtered-debug %d", 1);
    tlog_info("hello %s", "info");
    tlog_info("no-args-msg");
    tlog_notice("%s", "notice-msg");
    tlog_warn("%s", "warn-msg");
    tlog_error("%s", "error-msg");
    tlog(TLOG_FATAL, "%s", "fatal-msg");
    tlog_write_log("raw-root\n", 9);

    /* Runtime level change enables DEBUG, then OFF filters everything. */
    CHECK(tlog_setlevel(TLOG_DEBUG) == 0);
    CHECK(tlog_getlevel() == TLOG_DEBUG);
    CHECK(tlog_log_enabled(TLOG_DEBUG) == 1);
    tlog_debug("enabled-debug %d", 2);
    CHECK(tlog_setlevel(TLOG_OFF) == 0);
    CHECK(tlog_log_enabled(TLOG_ERROR) == 0);
    tlog_error("%s", "filtered-off");
    CHECK(tlog_setlevel(TLOG_INFO) == 0);
    tlog_error("%s", "after-restore");

    /* Renaming the root moves subsequent records to the new file. */
    tlog_set_logfile(root2_path);
    tlog_info("after-rename %d", 7);

    /* Streams: plain printf/write, private data, per-stream callback. */
    tlog_log *stream = tlog_open(stream_path, 1024 * 1024, 2, 64 * 1024, TLOG_NOCOMPRESS);
    CHECK(stream != NULL);
    int marker = 42;
    tlog_set_private(stream, &marker);
    CHECK(tlog_get_private(stream) == &marker);
    CHECK(tlog_printf(stream, "stream %d", 9) == 0);
    tlog_printf(stream, "line-two\n");
    CHECK(tlog_write(stream, "stream-raw", 10) == 0);
    CHECK(tlog_reg_output_func(stream, stream_cb) == 0);
    tlog_printf(stream, "callback-only %d", 5);
    CHECK(cb_calls == 1);
    CHECK(strstr(cb_last, "callback-only 5") != NULL);
    CHECK(tlog_reg_output_func(tlog_get_root(), stream_cb) == -1);
    CHECK(tlog_reg_output_func(stream, NULL) == 0);
    tlog_printf(stream, "after-callback");
    tlog_close(stream);

    /* Global output callback plus custom format function. */
    CHECK(tlog_reg_format_func(custom_format) == 0);
    CHECK(tlog_reg_log_output_func(global_cb, (void *)"P") == 0);
    tlog_info("global-cb %d", 11);
    CHECK(global_calls == 1);
    CHECK(strstr(global_last, "FMT[") != NULL);
    CHECK(strstr(global_last, "|P]") != NULL);
    CHECK(strstr(global_last, "global-cb 11") != NULL);
    CHECK(tlog_reg_log_output_func(NULL, NULL) == 0);
    CHECK(tlog_reg_format_func(NULL) == 0);

    /* Time helper. */
    struct tlog_time tm;
    CHECK(tlog_localtime(&tm) == 0);
    CHECK(tm.year >= 2024);
    CHECK(tm.mon >= 1 && tm.mon <= 12);

    /* Default flags (compression enabled when built with zlib): resize logs. */
#ifdef TINYLOG_HAVE_ZLIB
    char gz_first[300];
    tlog_log *gz = tlog_open(gz_path, 300, 2, 0, 0);
    CHECK(gz != NULL);
    for (int i = 0; i < 80; ++i) {
        tlog_printf(gz, "gzip line %d padding-abcdefghijklmnopqrstuvwxyz", i);
    }
    tlog_close(gz);
    snprintf(gz_first, sizeof(gz_first), "%s.1.gz", gz_path);
    gzFile zf = gzopen(gz_first, "rb");
    CHECK(zf != NULL);
    char decoded[4096];
    int got = gzread(zf, decoded, sizeof(decoded) - 1);
    gzclose(zf);
    CHECK(got > 0);
    decoded[got] = '\0';
    CHECK(strstr(decoded, "gzip line") != NULL);
#endif

    tlog_exit();
    CHECK(tlog_get_root() == NULL);

    text = test_read_file(root_path, &len);
    CHECK(text != NULL);
    CHECK(strstr(text, "hello info") != NULL);
    CHECK(strstr(text, "no-args-msg") != NULL);
    CHECK(strstr(text, "notice-msg") != NULL);
    CHECK(strstr(text, "warn-msg") != NULL);
    CHECK(strstr(text, "error-msg") != NULL);
    CHECK(strstr(text, "fatal-msg") != NULL);
    CHECK(strstr(text, "raw-root") != NULL);
    CHECK(strstr(text, "enabled-debug 2") != NULL);
    CHECK(strstr(text, "after-restore") != NULL);
    CHECK(strstr(text, "filtered-debug") == NULL);
    CHECK(strstr(text, "filtered-off") == NULL);
    CHECK(strstr(text, "after-rename") == NULL);
    free(text);

    text = test_read_file(root2_path, &len);
    CHECK(text != NULL);
    CHECK(strstr(text, "after-rename 7") != NULL);
    free(text);

    text = test_read_file(stream_path, &len);
    CHECK(text != NULL);
    CHECK(strstr(text, "stream 9") != NULL);
    CHECK(strstr(text, "line-two") != NULL);
    CHECK(strstr(text, "stream-raw") != NULL);
    CHECK(strstr(text, "after-callback") != NULL);
    CHECK(strstr(text, "callback-only") == NULL);
    free(text);

    test_remove_tree(dir);
    printf("test_compat: OK\n");
    return 0;
}
