#define _POSIX_C_SOURCE 200809L

#include <tinylog/tlog.h>
#include "test_util.h"

#include <errno.h>

int main(void)
{
    char dir[256];
    char path[512];
    test_make_tmpdir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/filter.log", dir);

    tl_config cfg = TL_CONFIG_DEFAULT_INIT;
    cfg.path = path;
    cfg.level = TL_WARN;

    tl_logger *log = NULL;
    CHECK(tl_open(&log, &cfg) == 0);
    CHECK(tl_get_level(log) == TL_WARN);

    CHECK(tl_debug(log, "d1") == 0);
    CHECK(tl_info(log, "i1") == 0);
    CHECK(tl_warn(log, "w1") == 0);
    CHECK(tl_error(log, "e1") == 0);
    CHECK(tl_fatal(log, "f1") == 0);

    CHECK(tl_enabled(log, TL_INFO) == 0);
    CHECK(tl_enabled(log, TL_WARN) == 1);

    CHECK(tl_set_level(log, TL_DEBUG) == 0);
    CHECK(tl_get_level(log) == TL_DEBUG);
    CHECK(tl_enabled(log, TL_DEBUG) == 1);
    CHECK(tl_debug(log, "d2") == 0);
    CHECK(tl_set_level(log, TL_FATAL) == 0);
    CHECK(tl_error(log, "e2") == 0);
    CHECK(tl_fatal(log, "f2") == 0);
    CHECK(tl_set_level(log, (tl_level)99) == -EINVAL);
    CHECK(tl_get_level(log) == TL_FATAL);
    tl_close(log);

    char *content = test_read_file(path, NULL);
    CHECK(content != NULL);
    CHECK(test_count_lines(content) == 5);
    CHECK(strstr(content, "] w1\n") != NULL);
    CHECK(strstr(content, "] e1\n") != NULL);
    CHECK(strstr(content, "] f1\n") != NULL);
    CHECK(strstr(content, "] d2\n") != NULL);
    CHECK(strstr(content, "] f2\n") != NULL);
    CHECK(strstr(content, "] d1\n") == NULL);
    CHECK(strstr(content, "] i1\n") == NULL);
    CHECK(strstr(content, "] e2\n") == NULL);

    free(content);
    test_remove_tree(dir);
    puts("test_filter: ok");
    return 0;
}
