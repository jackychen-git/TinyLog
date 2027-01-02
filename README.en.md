# TinyLog

[![CI](https://github.com/jackychen-git/TinyLog/actions/workflows/ci.yml/badge.svg)](https://github.com/jackychen-git/TinyLog/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

A small, predictable C99 logging library for POSIX / embedded Linux: predictable memory use, no external processes, and no silent truncation of long records.
Inspired by [pymumu/tinylog](https://github.com/pymumu/tinylog); the 2.x line is a
clean API rewrite (the old 1.x implementation is kept at tag `v1.0.0`).

> Status: `2.0.0-dev` (M1). Synchronous file sink and size-based rotation are
> available; async queue, compression and multi-sink are on the [roadmap](#roadmap).

## Features (M1)

- C99 + POSIX (`pthread`, `open/write`, `fsync`), no third-party dependencies.
- Thread-safe synchronous file sink: `O_APPEND` writes, `tl_flush()` calls `fsync`.
- Creates parent directories automatically; configurable file mode (default `0640`).
- Size-based rotation: archives are `app.log.1` (newest) ... `app.log.N` (oldest);
  `max_files` controls retention, `0` keeps all archives.
- Long records are never truncated: records that do not fit the internal 640-byte
  stack buffer are allocated on the heap.
- Runtime level filtering (`tl_set_level`) with a fast `tl_enabled()` check.
- Fixed, parseable record format:
  `[YYYY-MM-DD HH:MM:SS.mmm][LEVEL][file.c:line func] message`.
- CMake install/export (`find_package(TinyLog)`, `TinyLog::tinylog`) and a
  pkg-config file.
- Four unit tests, an example, and CI (gcc/clang + ASan/UBSan + TSan).

## Quick start

```c
#include <tinylog/tlog.h>

int main(void)
{
    tl_config cfg = TL_CONFIG_DEFAULT_INIT;
    cfg.path = "app.log";
    cfg.max_size = 64 * 1024;  /* rotate above 64 KiB */
    cfg.max_files = 3;         /* keep app.log.1 .. app.log.3 */
    cfg.level = TL_INFO;

    tl_logger *log = NULL;
    if (tl_open(&log, &cfg) != 0)
        return 1;

    tl_info(log, "server started on port %d", 8080);
    tl_warn(log, "disk usage is at %d%%", 81);
    tl_error(log, "code=%d msg=%s", 5, "sample error");
    tl_debug(log, "filtered out at INFO level");

    tl_close(log);
    return 0;
}
```

Sample output:

```text
[2026-01-02 15:44:00.123][INFO ][main.c:14 main] server started on port 8080
[2026-01-02 15:44:00.124][WARN ][main.c:15 main] disk usage is at 81%
[2026-01-02 15:44:00.124][ERROR][main.c:16 main] code=5 msg=sample error
```

Compile directly with gcc:

```sh
cc -std=c99 -Iinclude examples/basic/main.c src/tlog.c -lpthread -o demo && ./demo
```

## API overview

| Function | Description |
| --- | --- |
| `tl_open(&log, &cfg)` | Open a logger; returns a negative errno value on failure |
| `tl_close(log)` | `fsync`, close and free; `tl_close(NULL)` is safe |
| `tl_log(...)` / `tl_vlog(...)` | Write one record; returns 0 on success (including filtered) |
| `tl_debug()` ... `tl_fatal()` | Convenience macros that add file, line and function |
| `tl_flush(log)` | `fsync` the log file |
| `tl_set_level()` / `tl_get_level()` | Change/query the minimum level (thread-safe) |
| `tl_enabled(log, level)` | Whether a level would be written |
| `tl_level_name(level)` | Level name string |

See the comments in [`include/tinylog/tlog.h`](include/tinylog/tlog.h) for the
full field and return-value semantics.

## Build and test

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Install (library, headers, CMake package config and `tinylog.pc`):

```sh
cmake --install build --prefix /usr/local
```

Use it from another CMake project:

```cmake
find_package(TinyLog 2 REQUIRED)
target_link_libraries(app PRIVATE TinyLog::tinylog)
```

## Design notes

- Records are formatted on the calling thread and serialized under a mutex, so
  concurrent lines never interleave.
- Rotation closes the active file, renames archives, then reopens a fresh file.
- A single record larger than `max_size` is written whole; rotation happens when
  the next record arrives.
- Archive numbering: smaller index means newer. With `max_files > 0`, archives
  beyond the limit are deleted.

See [docs/design-proposal.md](docs/design-proposal.md) (Chinese) for the design
rationale and the comparison with pymumu/tinylog.

## Roadmap

- **M1 (current)**: repository skeleton, public header, sync file sink, size-based
  rotation, unit tests and CI.
- **M2**: bounded async queue, backpressure/drop policies, statistics, fork safety.
- **M3**: multiple sinks, optional built-in compression, explicit multi-process
  semantics, benchmark report.
- **M4**: 1.x `tlog_*` compatibility shim, documentation polish, v2.0.0 release.

## License

[MIT](LICENSE)
