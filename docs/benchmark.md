# TinyLog 基准报告（M3）

## 测试方法

- 基准程序：[`bench/bench.c`](../bench/bench.c)，通过 CMake `-DTINYLOG_BUILD_BENCH=ON` 或直接 gcc 编译。
- 每个场景先预热 1000 条/线程，再记录每条 `tl_info()` 调用的耗时（`CLOCK_MONOTONIC`），最后统计总吞吐与 p50/p99 延迟。
- 计时区间包含线程启动、全部日志调用、`pthread_join` 以及结束时的 `tl_flush()`（异步模式下这会等待队列排空）。
- 日志行约 121 字节；`max_size = 0` 表示不轮转，`async-4-rotate` 使用 `max_size = 4 MiB`、`max_files = 3`。
- 异步场景使用 256 KiB 有界队列、`TL_QUEUE_BLOCK`（无限等待）。
- 数据落盘但不逐条 `fsync`（库语义如此：`tl_flush()` 才 `fsync`）；Linux 页缓存使写入非常快，因此吞吐主要反映格式化和互斥/队列开销。

## 环境

- WSL2，Linux x86_64，gcc 13.3，`-O2`
- 命令：`gcc -std=c99 -O2 -DTINYLOG_HAVE_ZLIB=1 -Iinclude src/tlog.c bench/bench.c -lpthread -lz -o tinylog_bench && ./tinylog_bench 400000`

## 结果（单次运行，400000 条/线程基准）

| 场景 | 线程 | records/s | 耗时 (s) | p50 (ns) | p99 (ns) | 平均字节/条 |
|---|---:|---:|---:|---:|---:|---:|
| sync-1 | 1 | 909107 | 0.4 | 743 | 2884 | 121 |
| sync-4 | 4 | 423497 | 1.9 | 1777 | 86445 | 122 |
| async-1 | 1 | 781075 | 0.5 | 786 | 9920 | 121 |
| async-4 | 4 | 713107 | 1.1 | 877 | 80133 | 122 |
| async-4-rotate | 4 | 783628 | 1.0 | 889 | 76849 | 122 |

## 解读

- **单线程**：同步写已足够快（约 0.9M 条/s），格式化和一次 `write()` 的开销远大于互斥锁；异步多一次拷贝和入队，单线程略慢属预期。
- **多线程**：在 WSL2 上同步写会因文件锁 + 系统调用竞争明显退化（吞吐约减半、p50 翻倍）；异步模式把磁盘写移出调用线程，4 线程吞吐与单线程接近，p50 从 1777 ns 降到 877 ns，尾部延迟仍受单一 worker 与队列锁影响。
- **轮转**：开启 4 MiB 轮转后多线程吞吐没有下降（压缩未开启时轮转只是 `rename` + `open`）。
- 这是单机单次运行数据，仅用于观察量级与相对变化；正式对比应在目标硬件（含嵌入式 ARM 板）上重复多次取中位数。

## 复现

```sh
cmake -S . -B build -DTINYLOG_BUILD_BENCH=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/tinylog_bench 400000
```
