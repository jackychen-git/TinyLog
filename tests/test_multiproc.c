#define _POSIX_C_SOURCE 200809L

#include <tinylog/tlog.h>
#include "test_util.h"

#include <errno.h>
#include <signal.h>
#include <sys/wait.h>

#define CHILDREN 2
#define RECORDS 80

static void on_alarm(int sig)
{
    (void)sig;
    _exit(3);
}

struct child_result {
    pid_t pid;
    int status;
};

static void run_shared_children(const char *path)
{
    pid_t pids[CHILDREN];
    for (int c = 0; c < CHILDREN; ++c) {
        pid_t pid = fork();
        CHECK(pid >= 0);
        if (pid == 0) {
            alarm(15);
            tl_config cfg = TL_CONFIG_DEFAULT_INIT;
            cfg.path = path;
            cfg.max_size = 512;
            cfg.max_files = 0;
            cfg.level = TL_INFO;
            cfg.flags = TL_FLAG_SHARED_FILE;
            tl_logger *log = NULL;
            if (tl_open(&log, &cfg) != 0) _exit(10);
            for (int i = 0; i < RECORDS; ++i) {
                if (tl_info(log, "pid=%ld seq=%03d payload=xxxxxxxxxxxxxxxxxxxx",
                            (long)getpid(), i) != 0) {
                    _exit(11);
                }
            }
            if (tl_flush(log) != 0) _exit(12);
            tl_close(log);
            _exit(0);
        }
        pids[c] = pid;
    }
    for (int c = 0; c < CHILDREN; ++c) {
        int status = 0;
        CHECK(waitpid(pids[c], &status, 0) == pids[c]);
        CHECK(WIFEXITED(status));
        if (WEXITSTATUS(status) != 0) {
            fprintf(stderr, "child %ld exit %d\n", (long)pids[c], WEXITSTATUS(status));
            exit(1);
        }
    }

    /* Parse the directory: active file plus every archive. */
    static unsigned char seen[CHILDREN][RECORDS];
    memset(seen, 0, sizeof(seen));
    size_t total = 0;

    char *dir = strdup(path);
    CHECK(dir != NULL);
    char *slash = strrchr(dir, '/');
    CHECK(slash != NULL);
    *slash = '\0';
    const char *base = slash + 1;
    size_t base_len = strlen(base);

    DIR *d = opendir(dir);
    CHECK(d != NULL);
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        const char *name = ent->d_name;
        if (strncmp(name, base, base_len) != 0) continue;
        if (name[base_len] != '\0') {
            /* Only numeric archives (base.N); skip base.lock and friends. */
            if (name[base_len] != '.') continue;
            if (name[base_len + 1] < '0' || name[base_len + 1] > '9') continue;
        }
        size_t plen = strlen(dir) + 1 + strlen(name) + 1;
        char *full = (char *)malloc(plen);
        CHECK(full != NULL);
        snprintf(full, plen, "%s/%s", dir, name);
        char *content = test_read_file(full, NULL);
        CHECK(content != NULL);
        free(full);

        size_t lines = 0;
        char *cursor = content;
        while (*cursor != '\0') {
            char *nl = strchr(cursor, '\n');
            CHECK(nl != NULL);
            *nl = '\0';
            test_check_head(cursor, "[INFO ]");
            long pid = 0;
            int seq = -1;
            CHECK(sscanf(strstr(cursor, "] pid="), "] pid=%ld seq=%d", &pid, &seq) == 2);
            CHECK(strstr(cursor, "payload=xxxxxxxxxxxxxxxxxxxx") != NULL);
            int ci = -1;
            for (int c = 0; c < CHILDREN; ++c) {
                if (pids[c] == (pid_t)pid) ci = c;
            }
            CHECK(ci >= 0);
            CHECK(seq >= 0 && seq < RECORDS);
            CHECK(seen[ci][seq] == 0);
            seen[ci][seq] = 1;
            ++lines;
            ++total;
            cursor = nl + 1;
        }
        free(content);
        CHECK(lines > 0);
    }
    closedir(d);
    CHECK(total == (size_t)CHILDREN * RECORDS);
    for (int c = 0; c < CHILDREN; ++c) {
        for (int i = 0; i < RECORDS; ++i) {
            CHECK(seen[c][i] == 1);
        }
    }
    free(dir);
}

static void run_process_suffix(const char *dir)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/proc.log", dir);
    pid_t pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        alarm(10);
        tl_config cfg = TL_CONFIG_DEFAULT_INIT;
        cfg.path = path;
        cfg.flags = TL_FLAG_PROCESS_SUFFIX;
        tl_logger *log = NULL;
        if (tl_open(&log, &cfg) != 0) _exit(20);
        if (tl_info(log, "suffix line 1") != 0) _exit(21);
        if (tl_warn(log, "suffix line 2") != 0) _exit(22);
        tl_close(log);
        _exit(0);
    }
    int status = 0;
    CHECK(waitpid(pid, &status, 0) == pid);
    CHECK(WIFEXITED(status));
    CHECK(WEXITSTATUS(status) == 0);

    char expected[640];
    snprintf(expected, sizeof(expected), "%s.%ld", path, (long)pid);
    char *content = test_read_file(expected, NULL);
    CHECK(content != NULL);
    CHECK(test_count_lines(content) == 2);
    CHECK(strstr(content, "suffix line 1\n") != NULL);
    CHECK(strstr(content, "suffix line 2\n") != NULL);
    free(content);
    CHECK(access(path, F_OK) != 0);
}

int main(void)
{
    signal(SIGALRM, on_alarm);
    alarm(40);

    char dir[256];
    test_make_tmpdir(dir, sizeof(dir));

    char shared[512];
    snprintf(shared, sizeof(shared), "%s/shared.log", dir);
    run_shared_children(shared);
    run_process_suffix(dir);

    test_remove_tree(dir);
    puts("test_multiproc: ok");
    return 0;
}
