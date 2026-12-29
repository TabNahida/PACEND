# HTTP/2 多流转发复测 · PACE 1.3.7

**同样关闭代理缓冲时，PACEND 在 TLS 下转发 1 MiB、1 KiB 分别比 lite-nginx 低 13.8%、9.8%。** 独立 PACE 也出现了差距。多流下的 DATA 批次切分能解释大包差距的一部分。小包在这一改动下几乎没有变化。明文 HTTP/2 另有一处可复用的优化。两处均已报上游，PACEND 仍链接 tab-repo 的原版 PACE 1.3.7。

[逐轮吞吐、p99 和内存记录](http2-1.3.7-rounds.txt) · [系统调用入口计数](http2-1.3.7-perf.csv) · [系统调用返回值摘要](http2-1.3.7-exits.csv)

## 三方基线

每格是 **req/s 和 p99 毫秒** 的独立中位数。每个尺寸预热 1 秒，轮换顺序测 3 轮，每轮 2 秒。按闭环并发压测，不能当作固定到达率的延迟对比。

| 下游协议和响应 | PACEND | 独立 PACE | lite-nginx |
| --- | ---: | ---: | ---: |
| TLS 1.3，1 MiB | 8,688.5 / 21.746 | 8,373 / 19.351 | 10,077.5 / 21.296 |
| TLS 1.3，1 KiB | 413,209.5 / 2.019 | 415,882.5 / 1.837 | 458,071.5 / 1.621 |
| h2c，1 MiB | 12,444.5 / 14.572 | 12,166.5 / 14.828 | 17,728.5 / 13.510 |
| h2c，1 KiB | 428,032.5 / 2.773 | 439,000 / 2.877 | 476,358.5 / 2.342 |

TLS 使用原版 lite-nginx。**h2c 列只用于诊断**。原版明文入口默认走 HTTP/1.1，临时对照版仅在 `apps/lite_nginx/src/runtime/ServerLauncher.cpp` 将 `options.allow_http1` 设为 `listener.tls`，在测试端口强制明文 HTTP/2。去掉 TLS 后大包差距仍在，两种协议的 PACE 驱动也不同，不能用两行相减估算加密成本。

另起进程以同样并发测 4 秒，从代理进程组的用户态和内核态时间增量估算每请求 CPU，客户端和源站不计入。1 MiB 下 PACEND、独立 PACE、lite-nginx 分别为 **417.13、416.08、343.43 µs**，1 KiB 为 **9.04、9.05、8.20 µs**。这两组负载没有显示出明显的 PACEND 额外 CPU 开销。

## PACEND 现有配置能改善多少

同一份 PACEND 二进制，`before` 保留 `proxy_buffering off`，`pacend` 改为 `on`，其他配置相同。**lite-nginx 仍为 off**，用来观察与原基线的距离。以下每轮 3 秒，共 3 轮。

| 响应 | PACEND off | PACEND on | 同程序改善 | lite-nginx off |
| --- | ---: | ---: | ---: | ---: |
| 1 KiB | 427,618 / 1.773 | 481,827.7 / 1.741 | +12.7% | 461,133.7 / 1.800 |
| 1 MiB | 8,656.3 / 19.291 | 9,338.7 / 19.060 | +7.9% | 10,018 / 21.418 |

两轮独立实验方向一致，先前四轮每轮 2 秒的 `buff` 组分别提升 12.4% 和 11.8%。[配置编译器](../src/config.cpp)会为 on 选择 PACE 的完整缓冲处理，避免持续交接流式正文。1 MiB 下每请求 epoll_ctl 从 11.73 降到 2.04，sendto 却从 27.62 升到 33.02，仅靠写入次数无法预测吞吐。

单独测 5 秒，1 MiB 的每请求 CPU 从 413.46 降至 370.35 µs，代理进程组 PSS 中位数从 **53.83 增至 194.90 MiB**。缓冲还可能延迟首字节，本次只测完整请求延迟。对于已知响应较小、可以等到整个响应收完的接口，可在对应 location 评估 `proxy_buffering on;`。PACEND 缓冲代理响应上限为 8 MiB。流式下载、SSE 或内存敏感的路径不建议据此切换。未修改默认行为。

## 为什么串行采样会漏掉问题

`--perf-requests` 保留压测的线程、连接和并发流数，同时固定完成数。使用 perf stat 统计整个代理进程组两端的调用入口，除以完成数。每组包含建连和上游请求。写入这里合计 sendto 和 sendmsg，等待合计 epoll_pwait 和 epoll_pwait2。详细 CSV 也保留其他调用。

| TLS，1 MiB，16 连接 × 8 流，8,192 请求 | recvfrom | 写入 | epoll 等待 | epoll_ctl |
| --- | ---: | ---: | ---: | ---: |
| PACEND | 22.80 | 27.64 | 6.74 | 12.44 |
| 独立 PACE | 23.14 | 27.70 | 6.71 | 13.68 |
| lite-nginx | 18.71 | 19.47 | 0.16 | 0.45 |

单连接单流的 256 个请求里，原版和限制批次版各有 5,126 和 5,127 次成功写入。切到 16 × 8 后，独立采集系统调用返回值，得到下表。返回长度是应用写入内核的长度，不能等同于 TCP 分包或逐条 TLS 记录。

| 8,192 个 1 MiB 请求 | 成功写入 | 其中 58 B | 其中 65,624 B |
| --- | ---: | ---: | ---: |
| 独立 PACE | 225,694 | 28,639 | 118,802 |
| 限制批次版 | 139,808 | 0 | 130,475 |
| lite-nginx | 157,082 | 3,556 | 125,298 |

[PACE #81](https://github.com/TabNahida/PACE/issues/81) 记录了复现步骤。单次上游读取已经给四个帧头留出了 36 字节，但多个流可以从不同偏移开始填同一个批次。[组帧循环](https://github.com/TabNahida/PACE/blob/v1.3.7/src/http2/native.hpp#L1886-L1915)在添加 DATA 之前检查当前用量，下一帧仍可越过 64 KiB。[TLS 写入端](https://github.com/TabNahida/PACE/blob/v1.3.7/src/http2/http2.cpp#L336-L350)再按预算切开。实验版只在剩余空间超过帧头时继续组帧，提供给 DATA 的容量同时受剩余空间减帧头的限制。

| 独立 PACE，四轮交替 | 原版 | 限制批次版 | 吞吐变化 |
| --- | ---: | ---: | ---: |
| 1 MiB，2 秒 | 8,124.8 / 21.537 | 8,506.2 / 19.964 | +4.7% |
| 1 MiB，3 秒复核 | 8,382.8 / 20.973 | 8,613.2 / 20.829 | +2.7% |
| 4 MiB，3 秒 | 2,114.5 / 39.024 | 2,208.7 / 39.580 | +4.5% |
| 1 KiB，2 秒 | 420,963.2 / 2.102 | 421,606.2 / 1.995 | +0.2% |

写入减少 38%，吞吐只改善几个百分点。第二次采集返回值时，等不到事件的 epoll 调用从 7,528 降到 899 次，但独立的入口计数里 epoll_ctl 仍有每请求 14.65 次，读调用也没有明显减少。1 KiB 的多流测试中两边每请求发送次数接近（PACE 1.75，lite-nginx 1.78），仅去掉 TLS 写协程主动让出执行权，1 KiB 吞吐增加 2.2%，1 MiB 反而降低 1.5%。现有数据无法将剩余差距归因于某一个函数。下一步值得按连接方向区分事件注册、上游读取和下游处理耗时。

## 明文 HTTP/2

[PACE #82](https://github.com/TabNahida/PACE/issues/82) 涉及另一条路径。[流式转发](https://github.com/TabNahida/PACE/blob/v1.3.7/src/http2/http2.cpp#L962-L967)只在安全连接上开启借用输出和较大的读取提示。明文路径每次最多交接 16 KiB，还会复制到中间缓冲。临时实验只去掉这两项设置的 secure 条件，保留连接检查和 CONNECT 排除条件。1 MiB 响应，四轮中位数如下。

| 每轮时长 | 原版 | 复用借用路径 | 吞吐变化 |
| --- | ---: | ---: | ---: |
| 2 秒 | 11,982.2 / 14.943 | 13,917.8 / 13.658 | +16.2% |
| 3 秒 | 12,446.5 / 14.444 | 14,538.3 / 13.124 | +16.8% |

独立采样中 recvfrom 返回 EAGAIN 的次数从 124,268 降到 119,937，同负载的 lite-nginx 明文诊断版为 7,864 次。该计数混合上下游，仍需按套接字区分。所有改动 PACE 的实验均仅用于定位，未验证慢客户端、取消、流控、公平性和对象生命周期，未引入 PACEND。

## 复现

临时 Lima Debian 13 arm64，8 vCPU、8 GiB。Clang 22、libc++、xmake 3.1.2，Linux release，静态 mimalloc 3.7.2，关闭 PGO 和 LTO。PACEND 使用 OpenSSL 3.5.7，[lite-nginx 和公共源站](https://github.com/fiber-net-gateway/fiber-gateway-cpp/tree/609788856a902aabda1f510707fbd7569eedacd5) 使用 CMake Release，lite-nginx 使用 BoringSSL。客户端、代理和源站共享同一台虚拟机的 CPU，未绑核。IPv4 回环，HTTP/1.1 上游连接池 256，固定 Host，关闭日志和缓存。h2load 1.69.0 使用 4 线程，TLS 1.3 指定 AES-128-GCM。1 KiB、1 MiB、4 MiB 分别为 32 × 8、16 × 8、16 × 4 个连接和流。短测存在调度波动，避免跨组相减估算单项收益。

按[构建说明](pace-1.3.7.md)生成 nginx 兼容入口并额外执行 `xmake build -r pace_proxy`。将 LITE、ORIGIN、H2LOAD 分别设为对照程序、http_benchmark_backend 和 h2load 的绝对路径。使用 Bash 执行，perf 需要访问代理进程组和相应 tracepoint 的权限。

```bash
bin=build/linux/arm64/release
bench=(python3 benchmarks/proxy.py --pacend "$bin/nginx" --pace "$bin/pace_proxy"
       --lite-nginx "$LITE" --origin "$ORIGIN" --h2load "$H2LOAD" --article
       --profile article --workers 4 --origin-workers 4 --warmup 1 --seconds 2 --rounds 3)
"${bench[@]}" --only pacend pace lite --sizes 1024 1
"${bench[@]}" --only pacend pace lite --sizes 1024 --perf-dir results/ct --perf-requests 8192
"${bench[@]}" --only pacend pace lite --sizes 1 --perf-dir results/ct --perf-requests 131072
"${bench[@]}" --only pace lite --sizes 1024 --write-sizes results/wt --perf-requests 8192
"${bench[@]}" --only pace lite --sizes 1024 --write-sizes results/serial
"${bench[@]}" --only pacend pace --sizes 1024 1 --h2c
for size in 1024 1; do
    "${bench[@]}" --before "$bin/nginx" --pacend-buffering --only before pacend lite --seconds 3 --sizes "$size"
done
"${bench[@]}" --before "$bin/nginx" --pacend-buffering --only before pacend lite --memory --seconds 5 --sizes 1024
```

### 记录索引

- `tls-base`、`clear-base`、`tls-mem` 分别为 TLS、明文和 CPU/PSS 基线。`buff*` 为同一 PACEND 的缓冲对照。
- 独立 PACE 实验中 `pace_before` 为原版，`pace` 为临时版。`cap` 限制 DATA 的剩余空间，`stop` 在余量不足 16 KiB 时停止组帧，`clear` 复用借用路径。`writer` 去掉写协程让出，`step` 将有进展时的让出频率减半，`both` 同时做两项。`copy` 改为先调整输出长度再填充 TLS 记录，`all` 叠加 both 与 copy，`capstep` 叠加 cap 与 step。
- 入口统计的 `profile` 是串行基线，`ct` 是并发基线，`*-ctrl` 是对应实验。返回值摘要中 `wt`、`w-*`、`fixed`、`final-default` 仅统计正数写入，包含少量非网络 write。`counts` 使用临时扩展的 perf 采样记录 recvfrom、sendto、sendmsg 和 epoll 等待的所有返回值，其中 TLS 实验为 cap，h2c 实验为 clear。两种采集分开运行，计数会有波动。吞吐测量期间没有运行 perf。
