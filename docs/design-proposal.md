# 自己的 TinyLog 设计建议（参考 pymumu/tinylog）

> 结论先行：不要做「功能更多的 tinylog」，而是做「面向嵌入式 Linux / 交叉编译、零外部进程依赖、内存预算可预测、可测试的异步 C 日志库」。
> 代码行号均指 2026 年抓取到的 pymumu/tinylog master（`tlog.c` 54759 字节，`tlog.h` 8682 字节）。

## 1. 原版做对了什么

- 单文件实现，接入成本低：`tlog.c` + `tlog.h` 即可，CMake/Makefile 各一份。
- 能力覆盖完整：异步写、多线程/多进程写同一文件、按大小轮转归档、压缩归档、C `printf` 风格 + C++ `<<` 风格、自定义格式/输出回调、屏幕颜色输出、独立 log stream。
- 这些卖点都能在代码里找到对应实现，不是空话。

## 2. 原版的具体短板（可作为改进靶子）

| 问题 | 证据（位置） | 后果 |
| --- | --- | --- |
| 归档压缩依赖外部 `gzip` 进程 | `_tlog_get_gzip_cmd_path()` 扫 PATH（tlog.c:1932），找不到就 `nocompress=1`（tlog.c:2155）；归档走 `vfork + execl`（tlog.c:1206-1209） | 嵌入式 rootfs 常常没有 gzip；每次归档起一个进程，且有 fork 开销 |
| 硬绑定 Linux 内部细节 | 子进程关 fd 用 `SYS_getdents64` 读 `/proc/self/fd/`（tlog.c:1122-1168），仅 `__linux__` | 无 procfs / 非 Linux 环境的可移植性差 |
| 一个全局后台线程 + 全局互斥锁/条件变量 | tlog.c:101-112、2106 | 所有 log stream 共用一个消费者，一个慢 sink（慢盘、NFS、串口）可能顶住全部日志；热点路径上有全局锁 + 自旋锁（tlog.c:179-189） |
| 单行默认上限 1024 字节，超出直接截断成 `...` | `TLOG_MAX_LINE_LEN`（tlog.h）；tlog.c:604-616 修改缓冲区末尾；early print 用 1KB 栈缓冲（tlog.c:752） | 堆栈/长 JSON/长 URL 日志会被截断 |
| 多进程写同一文件靠约定 | README：所有进程的 `maxlogsize` 必须相同 | 容易写错；各进程独立判断轮转 |
| 头文件暴露 GNU 扩展 | `__attribute__((packed/format/nonnull))`、`##__VA_ARGS__`、`__builtin_strrchr` | 严格 C99、MSVC、部分交叉编译器不友好 |
| API 是 5 个位置参数 + 位掩码 flags | `tlog_init(logfile, maxlogsize, maxlogcount, buffsize, flag)` | 加能力只能加参数/加宏；老用户依赖导致 5 年多接口难以演进 |
| C++ 封装每次日志构造 `std::ostringstream` | tlog.h `class Tlog` 含 `std::ostringstream msg_` | 每次调用有堆分配；宏中级别判断与写入不是一体的 |
| 工程化偏弱 | 仓库树里无 `.github/`、无 CI；测试只有 `test/test.c`（1.4KB）；`CMakeLists.txt`（323B）只 `add_library(tlog SHARED)` + install，无 export/pkg-config/测试；`cmake_minimum_required(VERSION 2.8.12)` | 没有并发/轮转/回归测试，贡献者不好验证改动 |
| 文档小毛病 | README 里链接/文件名是损坏的 i18n 占位符 `README_zh-CN.md`、`zh-CN`；GitHub 上 license 识别为 NOASSERTION | 细节扣分 |

## 3. 定位：三个能写进 README 首行的差异化

1. **零外部进程、零 /proc 依赖**：轮转与压缩都在库内（或可选），musl / uClibc / 无 procfs / 容器 / 嵌入式 rootfs 直接可用。
2. **内存全程可控**：在有界队列基础上，提供「静态缓冲 / 零 malloc」配置，队列满时有明确策略并计数；适合 MCU+RTOS 和资源紧张的板子。
3. **工程化与可验证的性能**：单测 + 并发/多进程压力测试 + ASan/TSan + CI 矩阵 + 与 pymumu/tinylog 的基准对比表。这正是原仓库缺的，也是 GitHub 上最容易被认可的部分。

备选方向（只选一个做主线，别混）：A) 保持 `tlog_*` 命名，做原版的可迁移替代；B) 重新设计 API，彻底摆脱历史包袱。推荐 B，然后用可选的 `tlog.h` shim 承载 A 的迁移需求。

## 4. 功能优先级

### P0（v0.1，先把正确性做出来）
- 配置用结构体而不是位置参数，便于演进：
  ```c
  typedef struct {
      const char *path;          /* NULL 表示不落盘 */
      size_t      max_size;      /* 单文件上限，0 = 不轮转 */
      size_t      max_files;     /* 归档保留份数，0 = 不限 */
      unsigned    max_age_days;  /* 归档保留天数，0 = 不限 */
      size_t      queue_bytes;   /* 队列内存预算 */
      unsigned    flags;         /* TL_NONBLOCK | TL_NOCOMPRESS | TL_SCREEN | ... */
      unsigned    file_perm;
  } tl_sink_cfg;
  ```
- 异步核心：有界队列（多生产者单消费者）+ per-thread 前端暂存减少锁竞争 + 批量写；满队列策略三选一：阻塞（可带超时）/ 丢弃新消息 / 覆盖最旧，并累计 `dropped` 计数供观测。
- 格式化在调用线程完成，保留 `__FILE__/__LINE__/__func__`；支持 `%m`（errno 文本）、线程 id、ISO-8601 毫秒时间戳；长行不得静默截断（要么完整写入，要么返回/记录截断标志）。
- 文件 sink：`O_APPEND`、自动建目录、按大小轮转 + 保留 N 份、按天轮转；轮转用 `rename` + 重新打开。
- fork 安全：默认就安全（`pthread_atfork` 或检测 pid 变化后惰性重建 worker），而不是像原版那样要靠 flag 打开。
- `tl_flush()` / `tl_close()` 保证排空（带超时）；`atexit` 自动 flush 可选。
- 编译期级别裁剪（release 构建可把 debug 日志整个编掉）。

### P1（v0.2）
- 多 sink / 多 logger：一个 logger 可同时输出到文件 + 控制台（带色）+ 回调；慢 sink 不拖累快 sink（每 sink 独立队列/线程或独立丢弃策略）。
- 内置压缩：不依赖外部进程。可选 zlib（编译期探测，没有就不编译），归档仍是标准 `.gz`，外部 `zcat` 可读；压缩放在后台线程，不阻塞写入路径。
- 多进程写同一文件：推荐默认「每进程独立文件」（如 `app-%pid.log`）；共享同一文件做成显式模式并写清语义（文件锁 / 轮转加 `flock` 防重复轮转 / 要求一致配置），文档给出适用与不适用场景。
- 运行时统计：`tl_stats()` 返回 dropped、bytes、flush 次数、错误数、队列高水位。
- C++11 封装：保留 `tlog_info << ...` 的写法，但用线程局部固定缓冲区，不做每次 `ostringstream` 分配。
- 移植性：C99 + 条件化的 `format` attribute；不依赖 `__builtin_*`；覆盖 arm-linux-gnueabihf / aarch64（你的 Linaro 4.9.x 工具链）、musl、glibc。

### P2（v0.3+）
- 结构化日志（JSON lines）与可插拔 formatter；syslog / journald / UDP sink；按模块或 tag 设级别；限流/采样（每秒最多 N 条）；信号安全的最小崩溃日志路径；Windows 后端；环境变量/配置文件（`TINYLOG_LEVEL`）。

## 5. 工程与仓库

```text
include/tinylog/tlog.h        # 公共头，C99 与 C++11 均可用
src/tlog.c  src/ring.c  src/format.c  src/sink_file.c  src/sink_console.c
tests/                        # ctest：并发、轮转、fork、队列满、长行、关闭排空
bench/                        # 单线程/多线程吞吐 + p50/p99 延迟
examples/  docs/
CMakeLists.txt                # install + export + find_package + pkg-config；要求 CMake ≥ 3.16
.github/workflows/ci.yml
README.md  README.zh-CN.md  CHANGELOG.md  LICENSE
```

- CI 矩阵：ubuntu + gcc/clang、`-Wall -Wextra -Werror`、`-std=c99` / `-std=c++11`、ASan/UBSan、TSan（并发测试）、可选 aarch64 交叉编译（只验证编译）。
- 测试重点：多线程写不丢不乱（以入队顺序为准）、轮转不丢行不改名、fork 后子进程可继续写、队列满时计数准确、长行完整、`close` 后文件内容完整。
- 名称：GitHub 已有 `pymumu/tinylog`，另有 Java 的 tinylog（tinylog.org），直接用 `tinylog` 搜不到你。建库前在 GitHub 搜一下，建议换成带前缀/后缀且能读出用途的名字（`tlog-ng`、`tinyclog`、`ltlog`、`tinylogx` 等，均需自查是否被占）。
- 许可证：MIT，自己写代码；README 的 Acknowledgements 写明灵感来自 pymumu/tinylog。若引用它的任何代码片段，保留其 MIT 版权声明。
- 发布节奏：v0.1.0-alpha（核心可用）→ v0.2.0（多 sink/压缩/多进程）→ v1.0.0（API 冻结）；每个 release 带 CHANGELOG；建 2~3 个 `good first issue`。

## 6. 里程碑

- **M1（1~2 天）**：仓库骨架 + 公共头 + 同步文件 sink + 大小轮转 + 基础单测 + CI 全绿。
- **M2**：有界异步队列 + 背压策略 + flush/close + 并发/fork 测试 + 统计。
- **M3**：多 sink + 颜色/回调 + 可选 zlib 压缩 + 多进程语义 + 基准报告。
- **M4**：原版 `tlog_*` 兼容 shim + 中英文档 + v0.1.0 发布。

## 7. 在 GitHub 上建库：当前阻塞

本机实测（本次会话）：
- 无 `gh` CLI（WSL 与 Windows PATH 都没有）。
- Windows git 有身份（`chenyongchao <chenyongchao@sgepri.sgcc.com.cn>`）；WSL 里没有 `~/.gitconfig` 和 `~/.ssh`。
- Windows 的 `~/.ssh/id_ed25519` 未被 GitHub 接受：`git@github.com: Permission denied (publickey).`
- Bambao 未连接 GitHub connector，环境中也没有 `GITHUB_TOKEN`/`GH_TOKEN`。

因此我无法在这个会话里直接替你新建 GitHub 仓库。任选其一即可打通：
1. 你在 GitHub 网页新建一个空仓库（推荐），把地址给我，我在本地 `git init`、提交并 push（用你已配置的认证方式）。
2. 配置一个 Personal Access Token（`repo` 权限）或安装 `gh` 并 `gh auth login`。
3. 在 Bambao 设置 → Connectors 里连接 GitHub。
