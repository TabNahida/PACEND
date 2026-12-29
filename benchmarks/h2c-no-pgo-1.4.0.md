# PACE 1.4.0 小包反代实测，双方均关闭 PGO 和 LTO

[逐轮数据](h2c-no-pgo-1.4.0-rounds.csv) · [系统调用与独立计时](h2c-no-pgo-1.4.0-counters.csv) · [上一台机器的 PGO 实验](h2c-linux-1.4.0.md)

**1 KiB h2c 反代，单 worker 绑核，普通 PACEND 相对 lite-nginx 的配对吞吐差为 −1.90%，P99 中位数低约 1.06 ms。** 20 轮里 PACEND 赢了 7 轮，吞吐差的第 25 至 75 百分位为 −6.16% 至 +2.57%。上次只有 PACEND 使用 PGO + ThinLTO 的结果不能用于判断常规 Release 性能。

## 同条件基线

双方关闭响应缓冲和请求缓冲，使用同一源站，32 个 h2c 连接 × 每连接 8 个流。相对吞吐差为同轮 `PACEND / lite − 1` 的中位数，绝对值为各列中位数。合并时仍按同一批次、同一轮次配对。

| 代理位置 | PACEND req/s | lite req/s | 配对差 | 胜出 | P99 ms，PACEND / lite |
| --- | ---: | ---: | ---: | ---: | ---: |
| vCPU 3 | 35,264 | 36,653 | −6.37% | 3/10 | 8.372 / 9.153 |
| vCPU 7 | 38,304 | 36,905 | −0.84% | 4/10 | 7.633 / 9.004 |
| 两组合并 | 35,728 | 36,905 | −1.90% | 7/20 | 7.944 / 9.004 |

- 只看最初三方同场的 12 轮，PACEND 对 lite 为 +1.27%（7/12），独立 PACE 为 +3.16%（9/12）。PACEND 对独立 PACE 为 +0.76%（7/12）。后续调优组的 8 轮也带了同配置普通版和 lite，普通版 8 轮都落后，因此上表保留了这 8 轮。重新启动和调度造成的变化足以改变排名。
- 20 轮逐轮相减，PACEND 每请求代理 CPU 多 0.565 µs，用户态多 1.506 µs，内核态少 1.185 µs。客户端少 3.412 µs，源站少 1.972 µs。代理用满一个核，其他核上节省的时间无法直接提高单 worker 的吞吐。分项中位数不具有可加性。
- 单独测的用户态指令数，PACEND 诊断对照为 37,344 条/请求，lite 为 44,850 条/请求，用户态周期分别为 37,580 和 31,864。单看系统调用数量或指令数量都不足以解释排名。

## PACEND 可用的调优

在同一份普通版上，`t3/t7` 各 4 轮与 lite 同场，`v3/v7` 各 3 轮重启进程、反转顺序后只测 PACEND。两种调优分别对照原配置，没有叠加。

| 改动 | 相对普通版 | 胜出 | 首批 8 轮 / 复测 6 轮 | P99 ms | 对 lite（仅首批 8 轮） |
| --- | ---: | ---: | ---: | ---: | ---: |
| `proxy_buffering on` | +5.47% | 13/14 | +4.58% / +7.50% | 7.149 | −1.27% |
| `MIMALLOC_PURGE_DELAY=250` | +3.98% | 10/14 | +3.98% / −0.18% | 7.316 | −1.90% |

**优先给允许完整缓冲的小响应接口显式设置 `proxy_buffering on;`**，保留 `proxy_request_buffering off;`。这会走 PACE 已有的缓冲代理路径。14 轮的普通版 P99 中位数为 7.944 ms，代理 CPU 配对减少 1.478 µs/请求。缓冲会改变首字节时机和内存占用，SSE、流式下载等需要及时交付的接口保留原配置。与 lite 同场的 8 轮里缓冲版赢了 4 轮。不能把 14 轮收益直接加到 20 轮基线差上。

将 mimalloc 的页回收延迟从 25 ms 增至 250 ms，反向复测时收益消失。另一次 vCPU 3 的 5 秒采样中，次缺页从每请求 0.0274 降至 0.0133，代理进程组 PSS 中位数从 12.12 MiB 变为 11.19 MiB。单次采样无法说明长期内存表现，保留原默认值。

## 两条路径各有多贵

在固定的 65,536 个请求里，代理两端的调用计数如下。省略探测只用于测量，在私有的健康回环源站上运行。保留注册只针对 h2c 内部唤醒、受管的持久只读等待，真实关闭和其他取消仍走原逻辑。

| 模式 | recvfrom | MSG_PEEK | EAGAIN | epoll_ctl | ADD / DEL |
| --- | ---: | ---: | ---: | ---: | ---: |
| 对照 | 156,527 | 65,536 | 81,935 | 16,442 | 8,205 / 8,237 |
| 保留读注册 | 156,780 | 65,536 | 81,933 | 13,900 | 6,924 / 6,976 |
| 省略空闲探测 | 90,991 | 0 | 16,399 | 16,442 | 8,205 / 8,237 |
| 两项同时切换 | 91,248 | 0 | 16,401 | 12,923 | 6,437 / 6,486 |
| lite-nginx | 139,364 | 0 | 65,501 | 96 | 32 / 32 |

独立计时扣除空读钟的估算值，`MSG_PEEK` 约 **1.034 µs/请求**，`epoll_ctl` 总计 **0.543 µs/请求**。其中 ADD 约 0.302 µs，由读唤醒触发的 DEL 约 0.238 µs。一次 epoll 操作比一次探测贵，但本场景中的频率低得多。

再关掉所有计时探针，在同一 PACEND 进程里轮换四种模式。下表是与 `control` 的配对差，负的 CPU 差表示每个完成请求用时更少。

| 模式 | 吞吐差 | 胜出 | 第 25 至 75 百分位 | 代理 CPU 差 µs |
| --- | ---: | ---: | ---: | ---: |
| `keep` 保留读注册 | +0.18% | 9/16 | −0.90% 至 +1.49% | −0.063 |
| `skip` 省略探测 | +2.83% | 14/16 | +1.05% 至 +5.54% | −0.757 |
| `both` 同时切换 | +3.26% | 14/16 | +1.66% 至 +4.89% | −0.947 |

### 空闲上游连接检查

[PACE 的 HTTP/1.1 连接池](https://github.com/TabNahida/PACE/blob/v1.4.0/src/gateway/services.cpp#L2184-L2194) 每次取出空闲连接都要检查[是否可复用](https://github.com/TabNahida/PACE/blob/v1.4.0/src/gateway/services.cpp#L1747-L1753)。明文连接会 [peek 一个字节](https://github.com/TabNahida/PACE/blob/v1.4.0/src/gateway/services.cpp#L45-L70)。健康连接通常读不到数据，返回 EAGAIN。热池中省略此检查后，EAGAIN 总数恰好少了 65,536 次。这条路径属于上游连接复用，与客户端 h2c 读等待是两件事。

直接用独立 PACE 复测，省略探测的配对收益为 **+4.71%**（10/12，四分位 +2.94% 至 +7.80%），每请求代理 CPU 减少 1.291 µs。与 PACEND 的测量区间重叠，不能把两组中位数的差值视作兼容层固定损耗。已向上游提交 [PACE #94](https://github.com/TabNahida/PACE/issues/94)。探测可以识别 FIN、未消费的上游数据和连接错误。省略探测不能保证原语义，不能直接用于部署。

压测脚本的 `--readiness` 表新增 `connect`，记录代理进程组尝试建立连接的次数。在同一批进程中先跑 32,768 次 64 B，再跑 32,768 次 1 KiB，普通 PACEND 和独立 PACE 的首轮都为 242 次 connect、32,526 次 peek，次轮均为 0 次 connect、32,768 次 peek。lite 次轮两者均为 0。这里计数之和恰好等于请求数只适用于这组健康源站的 PACE 实测。

### 为什么减少 DEL 未必会减少同样多的系统调用

[响应完成](https://github.com/TabNahida/PACE/blob/v1.4.0/src/http2/http2.cpp#L2150-L2165) 会通过 [wake_driver](https://github.com/TabNahida/PACE/blob/v1.4.0/src/http2/http2.cpp#L535-L546) 唤醒挂起的读协程。[io_context::cancel](https://github.com/TabNahida/PACE/blob/v1.4.0/src/runtime/io_context_io.cpp#L220-L242) 删除订阅和描述符记录，下次等待读就绪时需要重新 ADD。1.4.0 已优化正常唤醒的异常开销，这里的注册操作仍然存在。

临时实验在唤醒只读等待时复用 PACE 的 `finish`，保留订阅和 token，其他情况仍用原处理。此时[事件循环](https://github.com/TabNahida/PACE/blob/v1.4.0/src/runtime/io_context.cpp#L736-L755)仍可能在没有等待者时收到就绪事件并撤销订阅。8 流下，独立计时的唤醒 DEL 从 8,192 次降到 0，但其他 DEL 从 45 次升到 5,670 次。全部 epoll_ctl 耗时从 0.543 降到 0.328 µs/请求。独立 PACE 同进程 A/B 的吞吐差也只有 +0.45%（8/12，四分位 −0.71% 至 +1.09%）。

### 固定 256 个并发请求，改变连接与流的比例

下表的调用数取独立计时的三轮中位数，每轮 65,536 个请求。时间为每个请求的微秒数。最后一列用同一工作进程切换读注册处理，未省略连接探测，也不带计时探针。

| 连接 × 流 | MSG_PEEK µs | 唤醒 DEL 次数 | 全部 epoll_ctl 次数 | epoll_ctl µs，原始 / 保留 | 保留注册后的吞吐差 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 256 × 1 | 0.974 | 65,536 | 251,480 | 5.942 / 5.846 | +3.21%（5/6） |
| 32 × 8 | 1.034 | 8,192 | 16,442 | 0.543 / 0.328 | +0.18%（9/16） |
| 8 × 32 | 1.013 | 2,048 | 4,110 | 0.177 / 0.120 | +2.67%（4/6） |

`e3` 与 `f3` 这两个补充吞吐组只使用 vCPU 3。8 流结果汇总两组绑核。每连接流数、下游连接数、调度和批量处理都随之变化，不能将全部吞吐变化归因于某一个系统调用。另一次带 perf 跟踪点的运行与本表的唤醒时序不同，故注册总数也有差异。

为确认方向，将**未改源码的独立 PACE** 重新链接到抽样包装器，每种并发各跑一次 65,536 个请求。每 97 次 ADD 和每 97 次 DEL 分别获取一次调用栈，按套接字本地端口与监听端口是否相同区分上下游。下表是[抽样记录](h2c-no-pgo-1.4.0-stacks.txt)，零样本不代表零调用。

| 连接 × 流 | 下游 ADD / DEL 样本 | 上游 ADD / DEL 样本 |
| --- | ---: | ---: |
| 256 × 1 | 668 / 690 | 642 / 621 |
| 32 × 8 | 85 / 85 | 0 / 0 |
| 8 × 32 | 21 / 21 | 0 / 0 |

单流下，690 个下游删除样本里有 685 个经过 `stream_exchange::invoke → io_context::cancel`。621 个上游删除样本全部经过 `run_loop → implementation::update`。8 流下的 85 个下游删除样本都经过 `io_context::cancel`。这解释了只改变下游唤醒仍留下大量注册操作的原因。已向上游提交 [PACE #95](https://github.com/TabNahida/PACE/issues/95)。

## 复现方法与限制

### 相同编译条件

专用机为 Debian 13、Linux 6.12.107+deb13-amd64、KVM、8 vCPU、Xeon E5-2683 v4、约 8 GiB。编译器、静态库和 perf 解压在临时目录，使用私有挂载空间，测试后移除。双方都用 Clang 22.1.8、C++23、LLD、静态 libc++、Release `-O3 -DNDEBUG`，编译和链接均无 PGO 或 LTO。保留各自正常的分配器和事件循环。PACEND 0.2.0 用 tab-repo 的 PACE 1.4.0、mimalloc 3.7.2 和 LuaJIT。lite-nginx 和 HTTP/1.1 源站来自 [6097888](https://github.com/fiber-net-gateway/fiber-gateway-cpp/tree/609788856a902aabda1f510707fbd7569eedacd5)，CMake 使用 `FIBER_ENABLE_LTO=OFF`，仅在明文监听处设置 `options.allow_http1 = listener.tls;` 以支持 h2c prior knowledge。

nghttp2 h2load 1.69.0，loopback，代理 1 worker，源站 4 worker。代理在 vCPU 3 时源站在 4–7，代理在 7 时源站在 3–6。客户端固定在 0–2，4 线程。亲和性已用 `/proc` 核对，无法控制物理宿主的调度。服务端和客户端的 CPU 时间分别按进程组的 `/proc/PID/stat` 增量和子进程资源计数计算，包含 h2load 启停。`cores` 是三者合计耗用的核数，TCP 和 ticks 是虚拟机全局增量。以 curl 核对 HTTP/2、200 状态和响应体，h2load 核验完成数、状态码、错误、超时和数据量。

在独立的 Linux 工作目录下，使用以下 Bash 命令重跑普通版对照。需要提前准备同版本的 h2load、源站和 lite-nginx，传入三个可执行文件的绝对路径。

```bash
set -e
ulimit -n 8192
xmake f -c -y -m release --toolchain=clang --runtimes=c++_static --nginx_compat=y
xmake build -r pacend
xmake build -r pace_proxy
bin="$PWD/build/linux/x86_64/release"
export MIMALLOC_ALLOW_THP=0 MIMALLOC_PURGE_DELAY=25
run=(python3 -B benchmarks/proxy.py --origin "$BACKEND" --h2load "$H2LOAD"
     --lite-nginx "$LITE_H2C" --pacend "$bin/nginx" --pace "$bin/pace_proxy"
     --profile article --h2c --sizes 1 --connections 32 --streams 8 --threads 4
     --workers 1 --origin-workers 4 --warmup 1 --rounds 3 --seconds 2)
"${run[@]}" --affinity 3 4-7 0-2 --only pacend pace lite
"${run[@]}" --affinity 3 4-7 0-2 --only lite pace pacend
"${run[@]}" --affinity 7 3-6 0-2 --only pace pacend lite
"${run[@]}" --affinity 7 3-6 0-2 --only lite pacend pace
"${run[@]}" --affinity 3 4-7 0-2 --only pacend pace lite --sizes 64b 1 \
  --readiness "$(mktemp -d)" --perf-requests 32768
```

### 逐轮数据

- `p3a/p3b/p7a/p7b` 用正式包。每批重启，分别预热 1 秒，每项 2 秒，轮换起始程序。`t3/t7` 同时比较原版、两种调优和 lite。只用 `stock` 行计算普通版对 lite 的差距。
- `m3a/m3b/m7a/m7b` 各 4 轮，分别用**同一个常驻 PACEND worker** 跑四种模式，每批内复用原有连接池。临时源码里使用一个共享映射字节，切换发生在两次负载之间，分别控制连接探测和唤醒处理。每次 h2load 都重建客户端连接。使用同一诊断二进制做对照，避免把重链接带来的布局变化当作收益。它的绝对吞吐不与普通版或 lite 横比。
- `s3/s7` 与 `d3/d7` 用独立 PACE 的 `app.proxy`，同进程分别对照保留注册与省略探测，各 6 轮。每轮内按 `test`、`round` 配对，先求比值或时间差再取中位数。绝对值列分别取中位数。四分位使用包含端点的线性插值。
- 诊断使用 PACE 正式包同一份源码及编译参数，只重编 `services.cpp`、`http2.cpp`、`io_context_io.cpp` 并重新链接。实验开关、计时包装和探测省略均未进入项目构建。

### 独立计数

`calls` 为 Linux perf 系统调用跟踪点，进程组包含两条链路，每种模式两次，每次 65,536 个请求。第一轮含连接池建立，第二轮各组 `connect=0`。`peek` 来自入口 flags，`eagain` 来自出口返回值，两者未经逐条关联。

`clock`、`clock1`、`clock32` 用独立程序在链接时包装 `recv` 和 `epoll_ctl`。先跑 8,192 个请求，再分别测 3 次、每次 65,536 个请求。只记录带 `MSG_PEEK` 的 recv。以线程标记识别 `wake_driver → io.cancel` 同步调用期间的删除。使用 `CLOCK_MONOTONIC_RAW`，原始 `*_ns` 包含读钟开销。每轮估计值为 `(累计 ns − 调用数 × empty_ns / empty_n) / 完成请求数`，再取中位数。墙钟时间包括可能的抢占和包装开销，不能直接视为可收回的 CPU 时间。各分项的中位数之和也不一定等于总计中位数。

`pmu` 用独立的 perf stat 进程组计数，预热与固定请求数同上。运行在虚拟机中，只作辅助验证。所有带探针或 perf 的轮次均排除在吞吐对比之外。

## 校验

222 条计时记录共完成 16,441,684 个请求，无 h2load 请求失败、TCP 内存压力、接收队列丢包或 TCP 超时。计时段全机重传计数增加 243，steal 为 12 / 372,557 ticks。未观察到换页或 OOM。普通版 xmake 测试 4/4，普通版与保留读注册的临时版通过 HTTP 集成测试。所有吞吐结论仅针对本机的明文 HTTP/2 小响应反代。

| 文件 | SHA-256 |
| --- | --- |
| PACE 1.4.0 源码包 | `9c7bc5f71f8b85565881974ad7fcaa89a2a1ef3d06ab0dc536ba811eefea206c` |
| PACEND 普通版 | `6bc1ea2149dbf73d05ad807fec4bbf20e0729841f3ee9d12a6b8afcbf8a2a7e6` |
| 独立 PACE 普通版 | `c73ff6d79948c7754a7f6b31b57c53a7ed4fe52ead15f5cbba5525675a21d44f` |
| lite-nginx h2c | `ea823261965d41c9579c63b3b681877465666e93cb5df1788d2dc2eb0530bee3` |
