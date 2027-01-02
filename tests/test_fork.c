#define _POSIX_C_SOURCE 200809L

#include <tinylog/tlog.h>
#include "test_util.h"

#include <errno.h>
#include <signal.h>
#include <sys/wait.h>

static void on_alarm(int sig)
{
    (void)sig;
    _exit(3);
}

static size_t count_occurrences(const char *hay, const char *needle)
{
    size_t n = 0;
    size_t len = strlen(needle);
    const char *p = hay;
    while ((p = strstr(p, needle)) != NULL) {
        ++n;
        p += len;
    }
    return n;
}

static void check_file(const char *path)
{
    char *content = test_read_file(path, NULL);
    CHECK(content != NULL);
    CHECK(test_count_lines(content) == 200);
    CHECK(count_occurrences(content, "parent-pre ") == 50);
    CHECK(count_occurrences(content, "child ") == 100);
    CHECK(count_occurrences(content, "parent-post ") == 50);

    size_t lines = 0;
    char *cursor = content;
    while (*cursor != '\0') {
        char *nl = strchr(cursor, '\n');
        CHECK(nl != NULL);
        *nl = '\0';
        test_check_head(cursor, "[INFO ]");
        CHECK(strstr(cursor, "test_fork.c:") != NULL);
        ++lines;
        cursor = nl + 1;
    }
    CHECK(lines == 200);
    free(content);
}

int main(void)
{
    signal(SIGALRM, on_alarm);
    alarm(20);

    char dir[256];
    char async_path[512];
    char sync_path[512];
    test_make_tmpdir(dir, sizeof(dir));
    snprintf(async_path, sizeof(async_path), "%s/async.log", dir);
    snprintf(sync_path, sizeof(sync_path), "%s/sync.log", dir);

    tl_config acfg = TL_CONFIG_DEFAULT_INIT;
    acfg.path = async_path;
    acfg.queue_bytes = 64 * 1024;
    acfg.block_timeout_ms = 5000;
    tl_logger *alog = NULL;
    CHECK(tl_open(&alog, &acfg) == 0);

    tl_config scfg = TL_CONFIG_DEFAULT_INIT;
    scfg.path = sync_path;
    tl_logger *slog = NULL;
    CHECK(tl_open(&slog, &scfg) == 0);

    for (int i = 0; i < 50; ++i) {
        CHECK(tl_info(alog, "parent-pre %d", i) == 0);
        CHECK(tl_info(slog, "parent-pre %d", i) == 0);
    }

    pid_t pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        alarm(10);
        for (int i = 0; i < 100; ++i) {
            if (tl_info(alog, "child %d", i) != 0) _exit(10);
            if (tl_info(slog, "child %d", i) != 0) _exit(11);
        }
        if (tl_flush(alog) != 0) _exit(12);
        if (tl_flush(slog) != 0) _exit(13);
        _exit(0);
    }

    int status = 0;
    CHECK(waitpid(pid, &status, 0) == pid);
    CHECK(WIFEXITED(status));
    CHECK(WEXITSTATUS(status) == 0);

    for (int i = 0; i < 50; ++i) {
        CHECK(tl_info(alog, "parent-post %d", i) == 0);
        CHECK(tl_info(slog, "parent-post %d", i) == 0);
    }
    CHECK(tl_flush(alog) == 0);
    tl_close(alog);
    tl_close(slog);

    check_file(async_path);
    check_file(sync_path);

    test_remove_tree(dir);
    puts("test_fork: ok");
    return 0;
}
