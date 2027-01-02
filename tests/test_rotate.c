#define _POSIX_C_SOURCE 200809L

#include <tinylog/tlog.h>
#include "test_util.h"

#include <errno.h>

typedef struct {
    unsigned count;
    unsigned highest;
} archive_info;

static archive_info scan_archives(const char *dir, const char *base)
{
    archive_info info = { 0, 0 };
    size_t base_len = strlen(base);
    DIR *d = opendir(dir);
    CHECK(d != NULL);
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
        CHECK(errno == 0 && end != digits && *end == '\0');
        CHECK(value <= 0xFFFFFFFFUL);
        info.count++;
        if ((unsigned)value > info.highest) info.highest = (unsigned)value;
    }
    closedir(d);
    return info;
}

static void make_path(char *buf, size_t size, const char *dir, unsigned index)
{
    if (index == 0) {
        snprintf(buf, size, "%s/app.log", dir);
    } else {
        snprintf(buf, size, "%s/app.log.%u", dir, index);
    }
}

static void expect_line_suffix(const char *line, unsigned i)
{
    char expected[64];
    snprintf(expected, sizeof(expected), "line-%03u abcdefghijklmnopqrstuvwxyz", i);
    size_t elen = strlen(expected);
    size_t llen = strlen(line);
    CHECK(llen > elen);
    CHECK(strcmp(line + llen - elen, expected) == 0);
}

static void test_keep_all(void)
{
    char dir[256];
    char path[512];
    test_make_tmpdir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/app.log", dir);

    tl_config cfg = TL_CONFIG_DEFAULT_INIT;
    cfg.path = path;
    cfg.max_size = 200;
    cfg.max_files = 0;

    tl_logger *log = NULL;
    CHECK(tl_open(&log, &cfg) == 0);
    for (unsigned i = 0; i < 100; ++i) {
        CHECK(tl_info(log, "line-%03u %s", i, "abcdefghijklmnopqrstuvwxyz") == 0);
    }
    tl_close(log);

    archive_info info = scan_archives(dir, "app.log");
    CHECK(info.count >= 10);
    CHECK(info.highest == info.count);

    unsigned expected = 0;
    for (unsigned idx = info.highest; idx >= 1; --idx) {
        char file[512];
        make_path(file, sizeof(file), dir, idx);
        char *content = test_read_file(file, NULL);
        CHECK(content != NULL);
        char *cursor = content;
        while (*cursor != '\0') {
            char *nl = strchr(cursor, '\n');
            CHECK(nl != NULL);
            *nl = '\0';
            expect_line_suffix(cursor, expected);
            ++expected;
            cursor = nl + 1;
        }
        free(content);
    }
    {
        char *content = test_read_file(path, NULL);
        CHECK(content != NULL);
        char *cursor = content;
        while (*cursor != '\0') {
            char *nl = strchr(cursor, '\n');
            CHECK(nl != NULL);
            *nl = '\0';
            expect_line_suffix(cursor, expected);
            ++expected;
            cursor = nl + 1;
        }
        free(content);
    }
    CHECK(expected == 100);
    test_remove_tree(dir);
    puts("  keep-all: ok");
}

static unsigned parse_line_number(const char *line)
{
    const char *p = strstr(line, "line-");
    unsigned value = 0;
    CHECK(p != NULL);
    CHECK(sscanf(p, "line-%u", &value) == 1);
    return value;
}

static void test_retain(void)
{
    char dir[256];
    char path[512];
    test_make_tmpdir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/app.log", dir);

    tl_config cfg = TL_CONFIG_DEFAULT_INIT;
    cfg.path = path;
    cfg.max_size = 200;
    cfg.max_files = 2;

    tl_logger *log = NULL;
    CHECK(tl_open(&log, &cfg) == 0);
    for (unsigned i = 0; i < 60; ++i) {
        CHECK(tl_info(log, "line-%03u %s", i, "abcdefghijklmnopqrstuvwxyz") == 0);
    }
    tl_close(log);

    archive_info info = scan_archives(dir, "app.log");
    CHECK(info.count == 2);
    CHECK(info.highest == 2);

    int first = 1;
    int have_prev = 0;
    unsigned prev = 0;
    unsigned start = 0;
    unsigned total = 0;
    for (unsigned idx = 2; idx >= 1; --idx) {
        char file[512];
        make_path(file, sizeof(file), dir, idx);
        char *content = test_read_file(file, NULL);
        CHECK(content != NULL);
        char *cursor = content;
        while (*cursor != '\0') {
            char *nl = strchr(cursor, '\n');
            CHECK(nl != NULL);
            *nl = '\0';
            unsigned value = parse_line_number(cursor);
            expect_line_suffix(cursor, value);
            if (first) {
                start = value;
                first = 0;
            }
            if (have_prev) CHECK(value == prev + 1);
            prev = value;
            have_prev = 1;
            ++total;
            cursor = nl + 1;
        }
        free(content);
    }
    {
        char *content = test_read_file(path, NULL);
        CHECK(content != NULL);
        char *cursor = content;
        while (*cursor != '\0') {
            char *nl = strchr(cursor, '\n');
            CHECK(nl != NULL);
            *nl = '\0';
            unsigned value = parse_line_number(cursor);
            expect_line_suffix(cursor, value);
            if (first) {
                start = value;
                first = 0;
            }
            if (have_prev) CHECK(value == prev + 1);
            prev = value;
            have_prev = 1;
            ++total;
            cursor = nl + 1;
        }
        free(content);
    }
    CHECK(total > 0);
    CHECK(prev == 59);
    CHECK(start > 0);
    test_remove_tree(dir);
    puts("  retain: ok");
}

static void test_oversized_record(void)
{
    char dir[256];
    char path[512];
    test_make_tmpdir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/app.log", dir);

    tl_config cfg = TL_CONFIG_DEFAULT_INIT;
    cfg.path = path;
    cfg.max_size = 100;
    cfg.max_files = 1;

    tl_logger *log = NULL;
    CHECK(tl_open(&log, &cfg) == 0);
    char first[301];
    char second[301];
    memset(first, 'x', 300);
    first[300] = '\0';
    memset(second, 'y', 300);
    second[300] = '\0';
    CHECK(tl_info(log, "FIRST %s", first) == 0);
    CHECK(tl_info(log, "SECOND %s", second) == 0);
    tl_close(log);

    archive_info info = scan_archives(dir, "app.log");
    CHECK(info.count == 1);
    CHECK(info.highest == 1);

    char archive[512];
    make_path(archive, sizeof(archive), dir, 1);
    char *c1 = test_read_file(archive, NULL);
    CHECK(c1 != NULL);
    CHECK(strstr(c1, "FIRST ") != NULL);
    CHECK(strstr(c1, "SECOND ") == NULL);
    free(c1);

    char *c2 = test_read_file(path, NULL);
    CHECK(c2 != NULL);
    CHECK(strstr(c2, "SECOND ") != NULL);
    CHECK(strstr(c2, "FIRST ") == NULL);
    free(c2);

    test_remove_tree(dir);
    puts("  oversized: ok");
}

int main(void)
{
    test_keep_all();
    test_retain();
    test_oversized_record();
    puts("test_rotate: ok");
    return 0;
}
