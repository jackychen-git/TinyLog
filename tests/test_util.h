#ifndef TINYLOG_TEST_UTIL_H
#define TINYLOG_TEST_UTIL_H

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

static inline void test_make_tmpdir(char *buf, size_t size)
{
    snprintf(buf, size, "/tmp/tinylog-test-XXXXXX");
    CHECK(mkdtemp(buf) != NULL);
}

static inline void test_remove_tree(const char *path)
{
    struct stat st;
    if (lstat(path, &st) != 0) return;
    if (S_ISDIR(st.st_mode)) {
        DIR *dir = opendir(path);
        if (dir != NULL) {
            struct dirent *ent;
            while ((ent = readdir(dir)) != NULL) {
                if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
                size_t plen = strlen(path);
                size_t nlen = strlen(ent->d_name);
                char *child = (char *)malloc(plen + 1 + nlen + 1);
                if (child != NULL) {
                    memcpy(child, path, plen);
                    child[plen] = '/';
                    memcpy(child + plen + 1, ent->d_name, nlen + 1);
                    test_remove_tree(child);
                    free(child);
                }
            }
            closedir(dir);
        }
        rmdir(path);
    } else {
        unlink(path);
    }
}

static inline char *test_read_file(const char *path, size_t *out_len)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long size = ftell(f);
    if (size < 0) {
        fclose(f);
        return NULL;
    }
    rewind(f);
    char *buf = (char *)malloc((size_t)size + 1);
    if (buf == NULL) {
        fclose(f);
        return NULL;
    }
    size_t got = fread(buf, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) {
        free(buf);
        return NULL;
    }
    buf[got] = '\0';
    if (out_len != NULL) *out_len = got;
    return buf;
}

static inline size_t test_count_lines(const char *buf)
{
    size_t count = 0;
    for (const char *p = buf; *p != '\0'; ++p) {
        if (*p == '\n') ++count;
    }
    return count;
}

/* Checks "[YYYY-MM-DD HH:MM:SS.mmm][LEVEL]" at the start of a record. */
static inline void test_check_head(const char *line, const char *level_label)
{
    CHECK(line[0] == '[');
    CHECK(line[5] == '-' && line[8] == '-' && line[11] == ' ' &&
          line[14] == ':' && line[17] == ':' && line[20] == '.' && line[24] == ']');
    for (int i = 1; i < 24; ++i) {
        if (i == 5 || i == 8 || i == 11 || i == 14 || i == 17 || i == 20) continue;
        CHECK(line[i] >= '0' && line[i] <= '9');
    }
    CHECK(strncmp(line + 25, level_label, 7) == 0);
}

#endif /* TINYLOG_TEST_UTIL_H */
