#define _POSIX_C_SOURCE 200809L

#include <tinylog/tlog.h>
#include "test_util.h"

#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>

#ifdef TINYLOG_HAVE_ZLIB
#include <zlib.h>

static char *read_gz(const char *path, size_t *out_len)
{
    gzFile gz = gzopen(path, "rb");
    if (gz == NULL) return NULL;
    size_t cap = 4096;
    size_t len = 0;
    char *buf = (char *)malloc(cap);
    CHECK(buf != NULL);
    for (;;) {
        if (len + 2048 > cap) {
            cap *= 2;
            char *grown = (char *)realloc(buf, cap);
            CHECK(grown != NULL);
            buf = grown;
        }
        int n = gzread(gz, buf + len, 2047);
        if (n < 0) {
            free(buf);
            gzclose(gz);
            return NULL;
        }
        if (n == 0) break;
        len += (size_t)n;
    }
    gzclose(gz);
    buf[len] = '\0';
    if (out_len != NULL) *out_len = len;
    return buf;
}
#endif

#ifdef TINYLOG_HAVE_ZLIB
/* 1f 8b: standard gzip header magic. */
static void check_gzip_magic(const char *path)
{
    unsigned char magic[2] = { 0, 0 };
    int fd = open(path, O_RDONLY);
    CHECK(fd >= 0);
    CHECK(read(fd, magic, 2) == 2);
    close(fd);
    CHECK(magic[0] == 0x1f && magic[1] == 0x8b);
}
#endif

int main(void)
{
    char dir[256];
    char path[512];
    test_make_tmpdir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/app.log", dir);

    tl_logger *log = NULL;

#ifndef TINYLOG_HAVE_ZLIB
    tl_config ncfg = TL_CONFIG_DEFAULT_INIT;
    ncfg.path = path;
    ncfg.flags = TL_FLAG_COMPRESS;
    CHECK(tl_open(&log, &ncfg) == -ENOTSUP);
    CHECK(log == NULL);
    test_remove_tree(dir);
    puts("test_compress: ok (built without zlib)");
    return 0;
#else
    char arch[640];
    /* Case A: sync, keep all archives, every archive is valid gzip. */
    tl_config cfg = TL_CONFIG_DEFAULT_INIT;
    cfg.path = path;
    cfg.max_size = 300;
    cfg.max_files = 0;
    cfg.level = TL_DEBUG;
    cfg.flags = TL_FLAG_COMPRESS;
    CHECK(tl_open(&log, &cfg) == 0);
    for (int i = 0; i < 12; ++i) {
        CHECK(tl_info(log, "compress sync message %02d payload-abcdefghij", i) == 0);
    }
    CHECK(tl_flush(log) == 0);
    tl_close(log);

    char *active = test_read_file(path, NULL);
    CHECK(active != NULL);
    size_t total_lines = test_count_lines(active);
    free(active);
    int archives = 0;
    for (unsigned i = 1; i <= 12; ++i) {
        snprintf(arch, sizeof(arch), "%s.%u.gz", path, i);
        if (access(arch, F_OK) != 0) break;
        check_gzip_magic(arch);
        size_t len = 0;
        char *content = read_gz(arch, &len);
        CHECK(content != NULL);
        CHECK(len > 0 && content[len - 1] == '\n');
        total_lines += test_count_lines(content);
        free(content);
        ++archives;
    }
    CHECK(archives >= 1);
    CHECK(total_lines == 12);
    /* No plain ".1" archive should be left behind. */
    snprintf(arch, sizeof(arch), "%s.1", path);
    CHECK(access(arch, F_OK) != 0);

    /* Case B: max_files trims old compressed archives. */
    snprintf(path, sizeof(path), "%s/bounded.log", dir);
    tl_config bcfg = TL_CONFIG_DEFAULT_INIT;
    bcfg.path = path;
    bcfg.max_size = 300;
    bcfg.max_files = 2;
    bcfg.level = TL_DEBUG;
    bcfg.flags = TL_FLAG_COMPRESS;
    CHECK(tl_open(&log, &bcfg) == 0);
    for (int i = 0; i < 30; ++i) {
        CHECK(tl_info(log, "compress bounded message %02d payload-abcdefghij", i) == 0);
    }
    tl_close(log);
    snprintf(arch, sizeof(arch), "%s.1.gz", path);
    check_gzip_magic(arch);
    snprintf(arch, sizeof(arch), "%s.2.gz", path);
    check_gzip_magic(arch);
    snprintf(arch, sizeof(arch), "%s.3.gz", path);
    CHECK(access(arch, F_OK) != 0);

    /* Case C: async worker performs the compression; flush waits for it. */
    snprintf(path, sizeof(path), "%s/async.log", dir);
    tl_config acfg = TL_CONFIG_DEFAULT_INIT;
    acfg.path = path;
    acfg.max_size = 300;
    acfg.max_files = 0;
    acfg.level = TL_DEBUG;
    acfg.queue_bytes = 32 * 1024;
    acfg.block_timeout_ms = 5000;
    acfg.flags = TL_FLAG_COMPRESS;
    CHECK(tl_open(&log, &acfg) == 0);
    for (int i = 0; i < 12; ++i) {
        CHECK(tl_info(log, "compress async message %02d payload-abcdefghij", i) == 0);
    }
    CHECK(tl_flush(log) == 0);
    tl_close(log);

    active = test_read_file(path, NULL);
    CHECK(active != NULL);
    total_lines = test_count_lines(active);
    free(active);
    archives = 0;
    for (unsigned i = 1; i <= 12; ++i) {
        snprintf(arch, sizeof(arch), "%s.%u.gz", path, i);
        if (access(arch, F_OK) != 0) break;
        check_gzip_magic(arch);
        size_t len = 0;
        char *content = read_gz(arch, &len);
        CHECK(content != NULL);
        CHECK(len > 0 && content[len - 1] == '\n');
        total_lines += test_count_lines(content);
        free(content);
        ++archives;
    }
    CHECK(archives >= 1);
    CHECK(total_lines == 12);

    test_remove_tree(dir);
    puts("test_compress: ok");
    return 0;
#endif
}
