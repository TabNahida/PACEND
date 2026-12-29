# 1 MiB 明文 HTTP/1.1 中继，关闭访问日志

**在 Linux 专用机上没有复现稳定的迁移回退。** 在 8 个长连接、单 worker、1 MiB 的分核长测中，PACEND 12 轮全部略快，吞吐配对中位数为 +0.85%。换核并反转首轮顺序后为 +1.86%，8 轮赢了 5 轮。两个结果只适用于这台机器。

[逐轮数据](linux-relay.csv) · [独立计数](linux-relay-calls.csv) · [原 macOS 结果](README.md) · [三 worker 示例](relay.toml)

## 之前的 −4.35% 怎么理解

旧的 [macOS 八轮数据](macos-arm64.csv)每轮只传 1,536 个响应，约 0.3 秒。逐对吞吐变化从 −8.74% 到 +3.27%，排序后取中间两个值的平均得到 −4.35%。若对八对数据有放回抽样 10,000 次，配对中位数的 95% 百分位区间约为 −6.0% 到 +1.4%。轮次很少，该区间只说明估计有多不稳定。macOS 那次同时用了默认 LTO，测试没有固定 CPU，未记录各进程调度和内核时间，无法事后断定慢在何处。

本次用 GCC 14.2、C++23、`-O3 -ffunction-sections -fdata-sections -fno-lto` 和链接器 `--gc-sections -fno-lto`。检查了详细构建日志，应用和 PACE 均未启用 PGO 或 LTO。用临时 xmake 工程直接引入 [PACE 1.4.1 的模块目标](https://github.com/TabNahida/PACE/blob/bf7ff8c4e3d885476eb7c4645b813eb08d428f20/xmake/targets.lua)，两个可执行文件链接同一批静态库、系统 libcrypto 3.5.10 和 glibc。旧入口为该标签的 apps/paced 与 toml++ 3.4.0，PACEND 使用独立 full 入口与 Glaze 9.1.0。均启用 HTTP/1、TLS、HTTP/2、HTTP/3 和 DNS，本次流量只经过明文 HTTP/1.1。

Debian 13 x86-64，Linux 6.12，KVM，8 vCPU，Xeon E5-2683 v4。Go 1.27.4 客户端逐字节核对载荷。每组共用一个回环源站，轮内顺序交替。网关运行一个 worker，开启 `relay_threshold = 131072`，不启用缓存、监控和访问日志。每条连接预热一次。分核时源站占 CPU 3–4，客户端占 5–7。

| 组别 | 网关 CPU | 每轮请求 | 轮数 | 吞吐 req/s | 配对变化 | p99 µs |
|---|---|---:|---:|---:|---:|---:|
| short | 不绑核，三方共享 | 1,536 | 12 | 1,770 → 1,765 | −1.08% | 5,865 → 5,715 |
| pin | 2 | 1,536 | 12 | 1,690 → 1,683 | −1.36% | 5,650 → 5,974 |
| same，PACEND 自对照 | 2 | 1,536 | 10 | 1,727 → 1,720 | −0.35% | 5,217 → 5,274 |
| long | 2 | 8,192 | 12 | 1,714 → 1,745 | +0.85% | 5,172 → 5,109 |
| reverse，首轮 PACEND 先跑 | 1 | 6,144 | 8 | 1,771 → 1,805 | +1.86% | 5,085 → 5,021 |

除自对照外，表中均为 paced → PACEND。吞吐、尾延迟分别取各组中位数，变化率先逐轮相除再取中位数。自对照用同一个可执行文件启动两次，单轮变化 −3.9% 到 +3.8%，双方各赢 5 轮。不能把短测中任意一轮的差距当成实现开销。

## 开销在哪

Glaze 或 toml++ 只在启动时读取配置。没有 `[observability]` 时，两者都不安装请求观察器。满足条件的 GET 都走 [response_relay::send](https://github.com/TabNahida/PACE/blob/bf7ff8c4e3d885476eb7c4645b813eb08d428f20/src/http1/http1.cpp#L2977-L3052)。long 组每请求网关 CPU 时间约 585 → 574 µs，其中内核态 529 → 524 µs，用户态 52 → 52 µs。源站约 418 → 422 µs，客户端约 660 → 656 µs，二者可跨核并行。各项独立取中位数。网关占满一个核，约九成时间在内核态。

独立计数组用链接器 `--wrap` 统计套接字调用的次数、返回长度和 EAGAIN。每个程序两次，每次 8 × (256 + 1) 个请求，含预热，不用于计时。包含上下游两个方向，`recvmsg` 均为零。两者每请求都读取 1,048,807 字节，写出 1,048,880 字节。调用数量也很接近。

| 程序与窗口 | recv | send + sendmsg | epoll_ctl | epoll_wait |
|---|---:|---:|---:|---:|
| paced 64 KiB | 18.515 | 18.007 | 2.026 | 0.773 |
| PACEND 64 KiB | 18.477 | 18.004 | 2.027 | 0.771 |
| PACEND 128 KiB | 10.487 | 10.004 | 2.027 | 0.775 |
| PACEND 256 KiB | 6.482 | 6.006 | 2.026 | 0.783 |

## 可以直接采用的配置

[示例](relay.toml)保持阈值和传输方式不变，使用 PACE 现有的多 worker 调度。网关进程可用 CPU 0–2，其他角色的 CPU 集合保持不变。同一 PACEND 程序前后只调 workers，每组 8 对，每轮 3,072 个请求。

| worker 数 | 吞吐 req/s | 配对变化 | p99 µs | 每请求网关 CPU µs |
|---|---:|---:|---:|---:|
| 1 → 2 | 1,761 → 3,457 | +97.22% | 5,661 → 4,965 | 571 → 560 |
| 1 → 3 | 1,760 → 4,237 | +139.49% | 5,413 → 4,713 | 572 → 573 |

两组均 8 轮全胜。收益来自并行使用更多核。单请求 CPU 基本持平。多 worker 也会增加各自的上游连接池预算，实际部署要结合可用核数、长连接分布和上游容量选择，保留默认单 worker。

## 单 worker 的优化机会

已提交 [PACE #153](https://github.com/TabNahida/PACE/issues/153)。在临时构建的 `response_relay::send` 中只改 `window` 常量，保留长度校验、背压、超时与原有的让出执行权检查。每组都和 64 KiB 原版配对。前两组在 CPU 2 上独立链接替换的 HTTP/1 目标文件，每轮 8 × 384 个请求。复核时在静态库副本中替换同名目标文件，网关改绑 CPU 1，首轮先跑大窗口，每轮 8 × 512 个请求。最后一组用 CPU 2 和 32 × 128 个请求。

| 组别 | 改动 | 胜出 | 吞吐配对变化 | p99 配对变化 | 网关 CPU/请求变化 | 峰值 RSS KiB |
|---|---|---:|---:|---:|---:|---:|
| w128 | PACEND 128 KiB | 6/6 | +9.26% | −6.46% | −8.42% | 9,396 → 9,986 |
| w256 | PACEND 256 KiB | 6/6 | +12.67% | −8.65% | −11.16% | 9,378 → 10,986 |
| paced-verify | paced 256 KiB | 6/6 | +11.73% | −8.14% | −10.36% | 9,414 → 11,016 |
| pacend-verify | PACEND 256 KiB | 6/6 | +10.10% | −5.05% | −9.11% | 9,332 → 10,994 |
| many | PACEND 256 KiB，32 连接 | 5/5 | +13.35% | −6.04% | −11.73% | 11,688 → 16,448 |

这项改进两边都能受益，无法解释旧 macOS 两程序之间的差异。256 KiB 窗口每条活跃大响应最多额外分配 192 KiB。增大单次读写量也可能影响混合负载的调度公平性。本次验证了中继、日志和断开连接处理，尚未覆盖生产规模的慢读客户端。正式 PACEND 继续使用 PACE 1.4.1 的默认窗口。`relay_threshold` 只是进入中继路径的最小响应长度，调高它不会扩大窗口。

## 复现

在 PACEND 源码根目录执行以下命令，按实际路径设置两个程序。未传 `--pin` 时使用系统调度。重新跑自对照时两次传入同一份 PACEND 并指定不同的 `--labels`。

```sh
old=/path/to/paced
new=/path/to/pacend
bench=benchmarks/run_gateway_matrix.sh
"$bench" "$old" "$new" --size 1048576 --logging off --rounds 12 --diagnostics > short.csv
"$bench" "$old" "$new" --size 1048576 --logging off --rounds 12 --diagnostics \
    --requests 1024 --pin 2 3-4 5-7 > long.csv
"$bench" "$new" "$old" --size 1048576 --logging off --rounds 8 --diagnostics \
    --requests 768 --pin 1 3-4 5-7 --labels pacend paced > reverse.csv
"$bench" "$new" "$new" --size 1048576 --logging off --rounds 8 --diagnostics \
    --requests 384 --pin 0-2 3-4 5-7 --workers 1 3 --labels single w3 > worker3.csv
```

CSV 按执行顺序记录，按 case、round 配对。网关 CPU 和切换次数来自 wait4，含启动和退出。源站 CPU 使用客户端启动前后 /proc 的时钟滴答差，客户端 CPU 使用子进程资源差。Linux 退出前读取网关自身的 VmHWM。最初四组使用的 wait4 峰值包含 Python 启动器的内存，已将这四组的 RSS 列留空。本文中的配对区间用 Python `random.seed(2031)`，每次抽取与原轮数等量的轮次并求变化率中位数，对排序后的 10,000 个中位数取第 250 和第 9,750 个。
