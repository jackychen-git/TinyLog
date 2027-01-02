#define _POSIX_C_SOURCE 200809L

#include <tinylog/tlog.h>
#include "test_util.h"

#include <errno.h>
#include <sys/stat.h>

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

int main(void)
{
    char dir[256];
    char path[512];
    test_make_tmpdir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/nested/logs/app.log", dir);

    tl_config cfg = TL_CONFIG_DEFAULT_INIT;
    CHECK(cfg.level == TL_INFO);
    cfg.path = path;
    cfg.file_perm = 0640;

    tl_logger *log = NULL;
    CHECK(tl_open(NULL, &cfg) == -EINVAL);
    CHECK(tl_open(&log, NULL) == -EINVAL);

    tl_config bad = cfg;
    bad.path = NULL;
    CHECK(tl_open(&log, &bad) == -EINVAL);
    bad = cfg;
    bad.level = (tl_level)99;
    CHECK(tl_open(&log, &bad) == -EINVAL);
    bad = cfg;
    bad.file_perm = 07777;
    CHECK(tl_open(&log, &bad) == -EINVAL);
    CHECK(log == NULL);

    CHECK(tl_open(&log, &cfg) == 0);
    CHECK(log != NULL);
    CHECK(tl_get_level(log) == TL_INFO);
    CHECK(tl_enabled(log, TL_DEBUG) == 0);
    CHECK(tl_enabled(log, TL_INFO) == 1);
    CHECK(tl_enabled(log, TL_FATAL) == 1);
    CHECK(tl_set_level(log, (tl_level)-1) == -EINVAL);
    CHECK(tl_set_level(log, TL_LEVEL_COUNT) == -EINVAL);
    CHECK(tl_get_level(log) == TL_INFO);
    CHECK(strcmp(tl_level_name(TL_WARN), "WARN") == 0);
    CHECK(strcmp(tl_level_name(TL_FATAL), "FATAL") == 0);
    CHECK(strcmp(tl_level_name((tl_level)77), "UNKNOWN") == 0);

    CHECK(tl_debug(log, "hidden %d", 1) == 0);
    CHECK(tl_info(log, "hello %s %d", "world", 42) == 0);
    CHECK(tl_log(log, TL_ERROR, "unit.c", 7, "do_work", "boom %s", "now") == 0);
    CHECK(tl_log(log, TL_FATAL, "unit.c", 11, "die", "fatal %d", 9) == 0);
    CHECK(tl_log(log, (tl_level)77, "unit.c", 8, "do_work", "bad level") == -EINVAL);
    CHECK(tl_log(NULL, TL_INFO, "unit.c", 8, "do_work", "no logger") == -EINVAL);

    char big[3001];
    memset(big, 'A', 3000);
    big[3000] = '\0';
    CHECK(tl_warn(log, "%s", big) == 0);
    CHECK(tl_flush(log) == 0);
    CHECK(tl_flush(NULL) == -EINVAL);
    tl_close(log);
    tl_close(NULL);

    struct stat st;
    CHECK(stat(path, &st) == 0);
    CHECK((st.st_mode & 0777) == 0640);

    char *content = test_read_file(path, NULL);
    CHECK(content != NULL);
    CHECK(test_count_lines(content) == 4);
    CHECK(count_occurrences(content, "hidden") == 0);
    CHECK(count_occurrences(content, "hello world 42\n") == 1);
    CHECK(count_occurrences(content, "boom now\n") == 1);
    CHECK(strstr(content, big) != NULL); /* 3000-byte message kept intact */

    const char *expected_levels[4] = { "[INFO ]", "[ERROR]", "[FATAL]", "[WARN ]" };
    int index = 0;
    char *cursor = content;
    while (*cursor != '\0') {
        char *nl = strchr(cursor, '\n');
        CHECK(nl != NULL);
        *nl = '\0';
        CHECK(index < 4);
        test_check_head(cursor, expected_levels[index]);
        if (index == 0) {
            CHECK(strstr(cursor, "][test_file.c:") != NULL);
            CHECK(strstr(cursor, "] hello world 42") != NULL);
        }
        if (index == 1) {
            CHECK(strstr(cursor, "][unit.c:7 do_work]") != NULL);
            CHECK(strstr(cursor, "] boom now") != NULL);
        }
        if (index == 2) {
            CHECK(strstr(cursor, "][unit.c:11 die]") != NULL);
            CHECK(strstr(cursor, "] fatal 9") != NULL);
        }
        if (index == 3) {
            CHECK(strstr(cursor, "][test_file.c:") != NULL);
            CHECK(strlen(cursor) >= 3000);
        }
        ++index;
        cursor = nl + 1;
    }
    CHECK(index == 4);

    free(content);
    test_remove_tree(dir);
    puts("test_file: ok");
    return 0;
}
