#define _POSIX_C_SOURCE 200809L

#include <tinylog/tlog.h>
#include "test_util.h"

#include <errno.h>
#include <fcntl.h>

typedef struct {
    int total;
    int infos;
    int warns;
    int errors;
    size_t bad_len;
    char log[8192];
    size_t used;
} capture;

static void on_record(void *userdata, tl_level level, const char *record, size_t len)
{
    capture *cap = (capture *)userdata;
    cap->total++;
    if (level == TL_INFO) cap->infos++;
    if (level == TL_WARN) cap->warns++;
    if (level == TL_ERROR) cap->errors++;
    if (record == NULL || strlen(record) != len || len == 0 || record[len - 1] != '\n') {
        cap->bad_len++;
    }
    if (record != NULL && cap->used + len < sizeof(cap->log)) {
        memcpy(cap->log + cap->used, record, len);
        cap->used += len;
        cap->log[cap->used] = '\0';
    }
}

/* Redirect stderr to a file, run fn, restore stderr, return the captured text. */
struct redirect {
    int saved;
    int fd;
};

static void redirect_begin(struct redirect *r, const char *path)
{
    r->saved = dup(STDERR_FILENO);
    CHECK(r->saved >= 0);
    r->fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    CHECK(r->fd >= 0);
    CHECK(dup2(r->fd, STDERR_FILENO) >= 0);
}

static char *redirect_end(struct redirect *r, const char *path)
{
    CHECK(dup2(r->saved, STDERR_FILENO) >= 0);
    close(r->saved);
    close(r->fd);
    char *text = test_read_file(path, NULL);
    CHECK(text != NULL);
    return text;
}

int main(void)
{
    char dir[256];
    char path[512];
    char err_path[512];
    char color_path[512];
    char async_err_path[512];
    test_make_tmpdir(dir, sizeof(dir));

    tl_logger *log = NULL;
    tl_config bad = TL_CONFIG_DEFAULT_INIT;
    bad.path = "/tmp/tinylog-unused.log";
    bad.flags = 0x80000000u;
    CHECK(tl_open(&log, &bad) == -EINVAL);
    CHECK(log == NULL);

    /* Callback + console (plain) + file, synchronous. */
    snprintf(path, sizeof(path), "%s/sink.log", dir);
    snprintf(err_path, sizeof(err_path), "%s/stderr.txt", dir);
    capture cap;
    memset(&cap, 0, sizeof(cap));

    tl_config cfg = TL_CONFIG_DEFAULT_INIT;
    cfg.path = path;
    cfg.level = TL_INFO;
    cfg.flags = TL_FLAG_CONSOLE;
    cfg.callback = on_record;
    cfg.userdata = &cap;
    CHECK(tl_open(&log, &cfg) == 0);

    struct redirect redir;
    redirect_begin(&redir, err_path);
    CHECK(tl_debug(log, "hidden") == 0);
    CHECK(tl_info(log, "console info") == 0);
    CHECK(tl_warn(log, "console warn %d", 7) == 0);
    CHECK(tl_flush(log) == 0);
    char *err_text = redirect_end(&redir, err_path);

    char *file_text = test_read_file(path, NULL);
    CHECK(file_text != NULL);
    CHECK(test_count_lines(file_text) == 2);
    CHECK(test_count_lines(err_text) == 2);
    CHECK(strstr(err_text, "console info\n") != NULL);
    CHECK(strstr(err_text, "console warn 7\n") != NULL);
    CHECK(strstr(err_text, "\x1b[") == NULL);
    free(file_text);
    free(err_text);

    CHECK(cap.total == 2);
    CHECK(cap.infos == 1);
    CHECK(cap.warns == 1);
    CHECK(cap.bad_len == 0);
    CHECK(strstr(cap.log, "console info\n") != NULL);
    CHECK(strstr(cap.log, "console warn 7\n") != NULL);
    tl_close(log);

    /* Colored console output. */
    snprintf(path, sizeof(path), "%s/color.log", dir);
    snprintf(color_path, sizeof(color_path), "%s/color.txt", dir);
    tl_config ccfg = TL_CONFIG_DEFAULT_INIT;
    ccfg.path = path;
    ccfg.level = TL_INFO;
    ccfg.flags = TL_FLAG_CONSOLE | TL_FLAG_CONSOLE_COLOR;
    CHECK(tl_open(&log, &ccfg) == 0);
    redirect_begin(&redir, color_path);
    CHECK(tl_error(log, "color error") == 0);
    char *color_text = redirect_end(&redir, color_path);
    CHECK(strncmp(color_text, "\x1b[31m[", 6) == 0);
    CHECK(strstr(color_text, "[ERROR]") != NULL);
    CHECK(strstr(color_text, "color error\n\x1b[0m") != NULL);
    free(color_text);
    tl_close(log);

    /* Async pipeline must carry level through to console and callback. */
    snprintf(path, sizeof(path), "%s/async-sink.log", dir);
    snprintf(async_err_path, sizeof(async_err_path), "%s/async-stderr.txt", dir);
    memset(&cap, 0, sizeof(cap));
    tl_config acfg = TL_CONFIG_DEFAULT_INIT;
    acfg.path = path;
    acfg.level = TL_INFO;
    acfg.queue_bytes = 16 * 1024;
    acfg.block_timeout_ms = 2000;
    acfg.flags = TL_FLAG_CONSOLE;
    acfg.callback = on_record;
    acfg.userdata = &cap;
    CHECK(tl_open(&log, &acfg) == 0);
    redirect_begin(&redir, async_err_path);
    for (int i = 0; i < 20; ++i) {
        CHECK(tl_info(log, "async line %d", i) == 0);
    }
    CHECK(tl_flush(log) == 0);
    tl_close(log);
    char *async_err = redirect_end(&redir, async_err_path);
    CHECK(test_count_lines(async_err) == 20);
    free(async_err);
    CHECK(cap.total == 20);
    CHECK(cap.infos == 20);
    CHECK(cap.bad_len == 0);
    file_text = test_read_file(path, NULL);
    CHECK(file_text != NULL);
    CHECK(test_count_lines(file_text) == 20);
    free(file_text);

    /* TL_FLAG_PROCESS_SUFFIX writes to "<path>.<pid>". */
    snprintf(path, sizeof(path), "%s/proc.log", dir);
    char expected[640];
    snprintf(expected, sizeof(expected), "%s.%ld", path, (long)getpid());
    tl_config pcfg = TL_CONFIG_DEFAULT_INIT;
    pcfg.path = path;
    pcfg.flags = TL_FLAG_PROCESS_SUFFIX;
    CHECK(tl_open(&log, &pcfg) == 0);
    CHECK(tl_info(log, "suffixed line") == 0);
    tl_close(log);
    file_text = test_read_file(expected, NULL);
    CHECK(file_text != NULL);
    CHECK(test_count_lines(file_text) == 1);
    free(file_text);
    CHECK(access(path, F_OK) != 0);

    test_remove_tree(dir);
    puts("test_sink: ok");
    return 0;
}
