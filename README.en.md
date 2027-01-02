# TinyLog

[![CI](https://github.com/jackychen-git/TinyLog/actions/workflows/ci.yml/badge.svg)](https://github.com/jackychen-git/TinyLog/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

A small, predictable C99 logging library for POSIX / embedded Linux: predictable memory use, no external processes, and no silent truncation of long records.
Inspired by [pymumu/tinylog](https://github.com/pymumu/tinylog); the 2.x line is a
clean API rewrite (the old 1.x implementation is kept at tag `v1.0.0`).

> Status: `2.0.0` (M4 release). Sync/async file sink, size-based rotation,
> bounded queue with backpressure, statistics, fork safety, multi-sink
> (console/callback), optional gzip archive compression, multi-process file
> modes, a benchmark report and the 1.x `tlog_*` compatibility shim are available.

## Features (2.0.0)

- C99 + POSIX (`pthread`, `open/write`, `fsync`), no mandatory third-party
  dependency; optional zlib is auto-detected by CMake.
- Thread-safe sync or async file sink: `O_APPEND` writes, `tl_flush()` calls `fsync`.
- Bounded async queue (`queue_bytes` memory budget, single consumer thread):
  - `TL_QUEUE_BLOCK`: wait for space, optionally bounded by `block_timeout_ms`;
  - `TL_QUEUE_DROP`: drop the new record when the queue is full;
  - `TL_QUEUE_OVERWRITE`: drop the oldest queued records to make room;
  - a record larger than `queue_bytes` itself is dropped whole in every mode.
- Multi-sink (`tl_config.flags` / `callback`):
  - file (primary sink, always on);
  - console `TL_FLAG_CONSOLE` (stderr), with ANSI level colors via `TL_FLAG_CONSOLE_COLOR`;
  - callback `callback`: receives the full NUL-terminated record and its level
    (runs on the writing thread; must be fast and must not re-enter the logger).
  Sync mode dispatches on the calling thread, async mode on the worker; sinks of
  one logger always see records in the same order.
- Optional gzip archive compression `TL_FLAG_COMPRESS`: rotation writes standard
  `.gz` archives (`path.1.gz`, readable by `zcat`) in-process via zlib, with no
  external process. Without zlib at build time, enabling the flag returns `-ENOTSUP`.
- Multi-process semantics:
  - `TL_FLAG_PROCESS_SUFFIX`: per-process file `path.<pid>` (recommended default,
    no sharing contention);
  - `TL_FLAG_SHARED_FILE`: explicit shared file coordinated with `flock` on
    `path.lock`, inode-change detection and automatic reopen; all processes must
    use identical `max_size`/`max_files`/`compress` settings.
- `tl_get_stats()`: written records/bytes, dropped, errors, flushes, queue usage
  and high-water mark.
- Fork safe: a forked child does not reuse the parent's worker; it discards its
  copy of the queued records and switches the logger to synchronous writes; the
  shared-file lock fd is reopened in the child.
- Creates parent directories automatically; configurable file mode (default `0640`).
- Size-based rotation: archives are `app.log.1` (newest) ... `app.log.N` (oldest);
  `max_files` controls retention, `0` keeps all archives.
- Long records are never truncated: records that do not fit the internal 640-byte
  stack buffer are allocated on the heap.
- Runtime level filtering (`tl_set_level`) with a fast `tl_enabled()` check.
- Fixed, parseable record format:
  `[YYYY-MM-DD HH:MM:SS.mmm][LEVEL][file.c:line func] message`.
- Native instantiated API (`tl_open`/`tl_log`/`tl_close`) plus a 1.x `tlog_*`
  compatibility shim (`<tlog.h>`; see [docs/compat-1x.md](docs/compat-1x.md)).
- CMake install/export (`find_package(TinyLog)`, `TinyLog::tinylog`) and a
  pkg-config file.
- Eleven unit tests, an example, a benchmark program and report, and CI
  (gcc/clang + ASan/UBSan + TSan).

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
    cfg.queue_bytes = 64 * 1024; /* optional 64 KiB bounded async queue; 0 = sync */
    cfg.queue_mode = TL_QUEUE_BLOCK;
    cfg.block_timeout_ms = 100;   /* full queue waits up to 100 ms, then drops */
    cfg.flags = TL_FLAG_CONSOLE | TL_FLAG_PROCESS_SUFFIX; /* optional stderr + per-pid file */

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
| `tl_get_stats(log, &stats)` | Written/dropped/error/flush counters plus queue usage and high-water mark |
| `TL_FLAG_*` / `callback` / `userdata` | Multi-sink (console/color/callback), gzip compression, multi-process file modes |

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

- Synchronous mode (`queue_bytes == 0`): records are formatted and written under
  the file lock, so concurrent lines never interleave.
- Asynchronous mode (`queue_bytes > 0`): formatting still happens on the calling
  thread; the record is copied into a bounded queue and a single worker writes
  batches of up to 64 records / 64 KiB (one batch may be in flight beyond the
  queue budget). Full-queue behavior follows `queue_mode`; dropped records are
  counted in `stats.dropped` and the enqueue call returns `-EAGAIN`. `tl_flush()`
  waits until the queue is drained and then calls `fsync`; `tl_close()` drains
  and joins the worker.
- Fork: `pthread_atfork` freezes and reinitializes each logger's locks. On first
  use in a child process the logger discards its inherited queue copy and
  switches to synchronous writes; `tl_close()` never joins a missing worker.
- Rotation closes the active file, renames archives, then reopens a fresh file.
- A single record larger than `max_size` is written whole; rotation happens when
  the next record arrives.
- Archive numbering: smaller index means newer. With `max_files > 0`, archives
  beyond the limit are deleted.
- With `TL_FLAG_COMPRESS`, the active file is gzip-compressed to `path.1.gz` via
  zlib before being unlinked; existing archives shift up keeping their `.gz`
  suffix. Compression runs on the writing thread (the async worker, not callers).
- With `TL_FLAG_SHARED_FILE`, each write batch holds `flock` on `path.lock`,
  checks the active path's inode and reopens it if another process rotated, and
  performs rotation under the same lock.
- Benchmark results are in [docs/benchmark.md](docs/benchmark.md) (generated by
  `bench/bench.c`, CMake option `-DTINYLOG_BUILD_BENCH=ON`).

See [docs/design-proposal.md](docs/design-proposal.md) (Chinese) for the design
rationale and the comparison with pymumu/tinylog.

## Roadmap

## 1.x compatibility shim

Existing code keeps `#include <tlog.h>` and links the same `libtinylog`; the
1.x functions (`tlog_init`, `tlog_open`, `tlog_printf`, `tlog_info`, ...) and
the C++ stream macros work unchanged. Mapping highlights: `TLOG_NONBLOCK` maps
to the drop queue policy, `TLOG_MULTI_WRITE` to shared-file mode, `TLOG_SCREEN*`
to the stderr console, default level is `TLOG_INFO`, and gzip archives are on by
default (silently disabled when built without zlib).

Known differences (full table in [docs/compat-1x.md](docs/compat-1x.md)):
- `TLOG_NOTICE` is recorded as `INFO`; console output goes to stderr instead of
  stdout; `TLOG_SEGMENT` and `TLOG_FORMAT_NO_PREFIX` are ignored;
  `tlog_set_early_printf` only stores its arguments.
- Output callbacks (`tlog_reg_output_func` / `tlog_reg_log_output_func`)
  replace the file sink for the records they handle; `tlog_reg_format_func`
  only applies on the callback path.
- `tlog_set_logfile`, `tlog_setlogscreen`, `tlog_logcount` and
  `tlog_set_permission` flush and reopen the underlying 2.x logger (do not call
  them concurrently with logging); archive permission arguments are ignored.
- New code should use the native 2.x API for the full feature set.

## Roadmap

- **M1**: repository skeleton, public header, sync file sink, size-based
  rotation, unit tests and CI.
- **M2**: bounded async queue, backpressure/drop/overwrite policies,
  statistics, fork safety, and concurrency/queue/fork tests.
- **M3**: multi-sink (console/color/callback), optional zlib gzip archive
  compression, multi-process file semantics, benchmark report.
- **M4 (done, v2.0.0)**: 1.x `tlog_*` compatibility shim, documentation polish,
  version 2.0.0.

## License

[MIT](LICENSE)
