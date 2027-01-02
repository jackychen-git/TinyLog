#include <stdio.h>

#include <tinylog/tlog.h>

int main(void)
{
    tl_config cfg = TL_CONFIG_DEFAULT_INIT;
    cfg.path = "example.log";
    cfg.max_size = 64 * 1024;
    cfg.max_files = 3;

    tl_logger *log = NULL;
    if (tl_open(&log, &cfg) != 0) {
        fprintf(stderr, "TinyLog: cannot open %s\n", cfg.path);
        return 1;
    }

    tl_info(log, "TinyLog %s started", TL_VERSION_STRING);
    tl_debug(log, "this debug line is filtered out at INFO level");
    tl_warn(log, "disk usage is at %d%%", 81);
    tl_error(log, "sample error code=%d", 5);
    tl_close(log);
    return 0;
}
