# Linux 反向代理性能分析

本文记录 PACE 1.3.4 的问题定位和临时实验。三个上游 issue 均已关闭，新版实测请看 [PACE 1.3.5 升级复测](pace-1.3.5.md)。

在新的 Lima 实例上复测了[上一轮三方基线](linux.md)中差距最大的几项。原始记录见[逐轮吞吐和延迟](profile-rounds.txt)及[系统调用与 CPU 采样](profile-linux.csv)。本轮只跑 1 KiB、1 MiB 两档 GET，响应有明确的 Content-Length。所有正式成绩均使用 TabNahida/repo-xmake 的原版 PACE 1.3.4。

## 同一台机器上的结果

表内为 **请求数/秒和 p99 毫秒**，分别取四轮中位数。每个代理逐一运行，每轮轮换顺序。上游 Host 均固定成 `benchmark-backend`，与客户端发来的值不同。这一组需要实际改写 Host。

| 下游协议 | 响应 | 改前 PACEND | 当前 PACEND | lite-nginx | OpenResty |
| --- | ---: | ---: | ---: | ---: | ---: |
| HTTP/1.1 明文 | 1 KiB | 345,504 / 4.133 | 351,133 / 3.892 | 340,435 / 4.576 | 442,691 / 4.433 |
| HTTP/1.1 明文 | 1 MiB | 8,226 / 20.992 | 8,366 / 22.437 | 19,970 / 15.054 | 7,437 / 88.879 |
| HTTP/2 + TLS | 1 KiB | 345,493 / 3.604 | 343,578 / 3.308 | 408,025 / 2.996 | 347,064 / 2.713 |
| HTTP/2 + TLS | 1 MiB | 6,259 / 25.880 | 6,206 / 26.854 | 8,847 / 24.530 | 3,941 / 181.722 |

需要实际改写 Host 的四项，PACEND 的吞吐变化在 −0.9% 到 +1.8% 之间，低于轮次波动。HTTP/2 小包和大包吞吐分别比 lite-nginx 低 15.8% 和 29.9%。HTTP/1.1 大包和 HTTP/2 大包的 p99 较改前上升，不能宣称全面提速。可重复的应用层收益出现在无需真正改写的配置中。

## HTTP/1.1 小包与固定 Host

相同的池参数下，去掉固定 Host 改写，1 KiB 的三轮中位数为 PACEND 492,007、独立 PACE 486,565、OpenResty 497,427 req/s，PACEND 与 OpenResty 差 1.1%。保留改写时，四轮复测相差 20.7%。两组测试分时运行，不能直接相减来计算一次改写的成本。

[PACE HTTP/1 服务器](https://github.com/TabNahida/PACE/blob/v1.3.4/src/http1/http1.cpp#L3117-L3153)按实际处理函数类型选择 `forward_bodyless`。在普通、无请求体的 GET 中，额外的请求头处理会遮住原生代理，进入通用流式处理函数。PACE 的 `preserve_host` 只能选客户端或源站的地址。指定第三个固定值时，PACEND 需要修改请求再交给 PACE，后者还要解析和规范化 Host。

为区分这些因素，做了两类交替对照。

| 同一配置下的 1 KiB 明文 GET | 改前 req/s | 改后 req/s | 变化 | p99 毫秒，前 → 后 |
| --- | ---: | ---: | ---: | ---: |
| PACEND，客户端 Host 已等于指定值 | 377,611 | 446,512 | +18.2% | 4.195 → 4.163 |
| PACEND，`proxy_pass http://backend$request_uri` 且 URI 未变 | 369,191 | 441,107 | +19.5% | 4.110 → 4.312 |
| 临时 PACE 原型，需要改写 Host | 376,121 | 441,848 | +17.5% | 4.093 → 4.209 |

当时的 [routes.cpp](../src/routes.cpp) 通过判断请求是否需要修改来直接选用 PACE 代理。升级到 1.3.5 后，固定 Host 由 PACE 原生处理，带端口的 `$host`、内部重定向后需要还原的 URI 及其他过滤逻辑仍走原路径。另修复了 `rewrite ... break` 丢失原始 URI 的问题，复用 `try_files` 的保存逻辑。[集成测试](../tests/integration.py) 校验源站实际收到的 Host、编码路径、查询串、方法和二进制请求体。

第三项仅用于定位，临时让 PACE 在 `normalize_host` 内采用预先指定的 Host，保留原生代理。用回显源站检查两个版本都将 `client.local` 改成 `benchmark-backend`。该实验同时省去了额外处理函数和逐次解析，不能把收益完全归给其中某一项。第一批测试首轮明显变慢，表中用延长预热后的四轮复测。已向上游提交 [PACE #77](https://github.com/TabNahida/PACE/issues/77)。

串行采样还显示 PACEND 每请求约 3 次 `recvfrom`，OpenResty 约 2 次。跟踪独立 PACE 的四次连续 GET，复用连接时多的一次是 `MSG_PEEK` 检查空闲上游连接。普通透传也有这一步，保留该检查。

## HTTP/1.1 大响应

1 MiB 下，lite-nginx 吞吐是当前 PACEND 的 2.39 倍。两者的关键区别是收到一部分响应后如何处理。

- [lite-nginx 的代理](https://github.com/fiber-net-gateway/fiber-gateway-cpp/blob/609788856a902aabda1f510707fbd7569eedacd5/apps/lite_nginx/src/proxy/ProxyHandler.cpp#L414-L455)先发响应头，再通过 [HttpBodyPipe](https://github.com/fiber-net-gateway/fiber-gateway-cpp/blob/609788856a902aabda1f510707fbd7569eedacd5/src/http/HttpBodyPipe.cpp#L94-L178) 传递缓冲链。关闭缓冲时，读取后就交给下游写出。
- PACE 在有请求头处理的普通 GET 中，即使配置了 `proxy_buffering off`，也可能在[网关内部走完整响应读取](https://github.com/TabNahida/PACE/blob/v1.3.4/src/gateway/services.cpp#L3948-L3979)。若头和体没有一次读完，[通用读取路径](https://github.com/TabNahida/PACE/blob/v1.3.4/src/http1/http1.cpp#L1520-L1552)用 8 KiB 临时块追加到 `pending`，再复制到最终响应体。串行测量每请求约 131 次 `recvfrom`，lite-nginx 约 20 次。并发下代理 CPU 在 libc 拷贝函数地址范围内的采样占比分别为 23.26% 和 0.41%。
- 不需要改写时，PACE 的 [read_forwarded_body](https://github.com/TabNahida/PACE/blob/v1.3.4/src/http1/http1.cpp#L1314-L1377) 会分块直接读入目标字符串，读调用同样降至约 20 次。1 MiB 超过 PACE 64 KiB 的响应缓冲复用上限，字符串逐步扩容仍可能复制已收数据。独立 PACE 采样中，libc 拷贝占 7.51%。

以下均为临时 PACE 副本的单项实验，各行有各自的控制组，结果不可相加。实验保留原有长度限制。

| 1 MiB 明文 GET | 对照 req/s | 实验 req/s | 变化 |
| --- | ---: | ---: | ---: |
| 固定 Host，通用路径对已知长度的大响应复用 `read_forwarded_body` | 8,829 | 9,781 | +10.8% |
| 上一项基础上再调整扩容 | 9,623 | 10,985 | +14.2% |
| 独立 PACE 直接代理，仅调整扩容 | 10,132 | 12,128 | +19.7% |
| 固定 Host，改用现有 `stream_http1`，保留分块编码 | 8,054 | 14,414 | +79.0% |
| 固定 Host，改用现有 `stream_http1` 并保留已知长度 | 7,970 | 19,290 | +142.0% |

**收益最大的是复用 PACE 现有的流式响应路径。** 在临时 PACE 副本的 [gateway/services.cpp](https://github.com/TabNahida/PACE/blob/v1.3.4/src/gateway/services.cpp#L3948-L3979) 中让这类 HTTP/1.1 GET 也进入 `stream_http1`，再在[响应头处理](https://github.com/TabNahida/PACE/blob/v1.3.4/src/gateway/services.cpp#L2823-L2855)中保留无尾字段的已知长度。两处改动未引入其他缓冲区优化。每 256 个串行请求的 `recvfrom` 从 33,541 降至 5,122，另测的并发 libc 拷贝采样占比由 23.16% 降至 0.43%。p99 从 21.652 ms 降到 15.228 ms。

为避免跨组比较，另让同一份 PACEND 分别链接原版和上述保留长度的 PACE 原型，再与 lite-nginx 同组轮换三轮。

| HTTP/1.1 | 原版 PACE | 流式原型 | lite-nginx |
| --- | ---: | ---: | ---: |
| 1 MiB | 8,397 / 20.729 | 19,194 / 14.829 | 19,867 / 14.598 |
| 1 KiB | 365,825 / 3.553 | 330,526 / 3.218 | 355,857 / 4.161 |

大包吞吐差距缩至 3.4%，但小包吞吐下降 9.6%。[上游补充记录](https://github.com/TabNahida/PACE/issues/75#issuecomment-8107853418)建议保留小响应路径，并评估根据响应头选择流式转发。当前 PACE 的公开选项无法为这种普通 GET 直接指定响应读取方式。需要兼顾尾字段、错误响应、缓存和内存限制，本项目未内置这些试验改动。

扩容实验在已收到至少 64 KiB 且总长度不超过 1 MiB 时才按实际声明长度 `reserve`。独立 PACE 两次串行计数分别为 5,124 和 5,121 次 `recvfrom`，说明这一项收益并非来自减少读取次数。限制并发内存、处理慢源站以及未完整发送的响应仍需单独验证。已提交 [PACE #75](https://github.com/TabNahida/PACE/issues/75)。

## HTTP/2

1 MiB 下，在串行的 256 次请求中，PACEND 和独立 PACE 都出现 5,125 次 `recvfrom` 和 17,157 次 `sendto`，分别约为每请求 20 次和 67 次。lite-nginx 为 5,127 次 `recvfrom` 和 8,707 次 `sendmsg`，分别约 20 次和 34 次。这一组读取次数接近，差异集中在发送和用户态拷贝。

- PACE 的 [stream_exchange::write](https://github.com/TabNahida/PACE/blob/v1.3.4/src/http/stream_exchange.hpp#L192-L213) 每次交给消费者最多 16 KiB，随后等待释放。1 MiB 至少经过 64 次交接。[HTTP/2 输出](https://github.com/TabNahida/PACE/blob/v1.3.4/src/http2/http2.cpp#L1195-L1217)复制到帧缓冲后，[流式 DATA](https://github.com/TabNahida/PACE/blob/v1.3.4/src/http2/native.hpp#L1815-L1855) 还要排队发送，无法走完整缓冲响应的 `gather_data`。lite-nginx 的 [HTTP/2 流](https://github.com/fiber-net-gateway/fiber-gateway-cpp/blob/609788856a902aabda1f510707fbd7569eedacd5/src/http/Http2Connection.cpp#L2175-L2185)和 [TLS 写入](https://github.com/fiber-net-gateway/fiber-gateway-cpp/blob/609788856a902aabda1f510707fbd7569eedacd5/src/net/detail/TlsStreamFd.cpp#L936-L985)均支持按最高 64 KiB 合批。
- PACEND、独立 PACE、lite-nginx 的 libc 拷贝采样占比分别为 13.51%、13.56%、6.46%。AES-GCM 加密内核分别占 26.22%、26.00% 和 34.76%。这是各自 CPU 样本的比例，不能据此比较 OpenSSL 和 BoringSSL 的每字节开销。
- 仅把 PACE 内部交接上限由 16 KiB 调到 64 KiB，保持线上帧大小和流控不变。独立 PACE 串行测试的 `sendto` 从 17,157 降至 8,965，`epoll_pwait` 从 17,928 降至 9,737。并发下 TLS 中位吞吐从 7,302 到 7,672 req/s（+5.1%），链接同一实验库、固定 Host 的 PACEND 从 7,079 到 7,285（+2.9%）。独立 PACE 明文 h2c 从 12,021 到 11,921（−0.8%）。合批只解释部分差距，扩大所有流的缓冲区还会影响内存占用和公平性。已提交 [PACE #76](https://github.com/TabNahida/PACE/issues/76)。
- 1 KiB 只有一个内部块。此时两款代理每请求的主要网络收发调用都约 3 次。独立 PACE 的计时器取消、取消记录维护、请求移动各占约 1% 至 1.5% 的 CPU 样本。仅对已确认无请求体的 HTTP/2 GET 试用 PACE 的缓冲响应路径，四轮中位吞吐从 358,038 降至 354,323（−1.0%）。小包没有找到能解释全部差距的单一热点。

## 方法和复现

沿用[三方基线的构建版本和并发矩阵](linux.md#环境和范围)。Debian 13 arm64、Linux 6.12.115、8 vCPU、8 GiB 内存。xmake 3.1.2、Clang 22、libc++ 22、C++23 Release，PACEND 和独立 PACE 使用 OpenSSL 3.5.7，OpenResty 1.31.9.1 使用系统 OpenSSL 3.5.10，lite-nginx 60978885 使用 BoringSSL。代理和同一个 `http_benchmark_backend` 各 4 worker，h2load 1.69.0 使用 4 线程，走虚拟机 IPv4 回环，共享 CPU，未绑核。关闭访问日志、代理缓存和配置层面的请求与响应缓冲，池大小 256，空闲 60 秒。

1 KiB 和 1 MiB 的 HTTP/1.1 明文并发分别为 256 和 128 连接，每连接 1 请求。HTTP/2 使用 TLS 1.3、TLS_AES_128_GCM_SHA256，分别为 32 和 16 连接，每连接 8 流。每组单独预热 1 秒，固定 Host 原型复测和 HTTP/2 小包缓冲实验预热 2 秒。每轮 3 秒，正式版本跑 4 轮，诊断组跑 3 或 4 轮。每轮检查响应码、响应体、协议、成功数、超时和字节数。p99 来自闭环满载，短时测试受虚拟机调度影响，不同组之间的绝对吞吐不宜直接比较。

从 [linux.md 的复现步骤](linux.md#复现) 准备代理、公共源站和 `bin`。在更新代码前单独保存旧二进制，保留 `nginx` 文件名。以下命令用 Bash 执行。

```bash
ulimit -n 8192
common=(python3 -B benchmarks/proxy.py --pacend "$bin/nginx"
        --nginx /tmp/openresty/nginx/sbin/nginx
        --origin /tmp/lite/build/example/http_benchmark_backend
        --h2load /tmp/deps/h2/src/h2load --article --workers 4 --origin-workers 4
        --warmup 1 --seconds 3)
compare=("${common[@]}" --before /tmp/base/nginx --rounds 4)
for profile in same-host original; do
    "${compare[@]}" --only pacend before --profile "$profile" --h1 --sizes 1
done
article=(--profile article --lite-nginx /tmp/lite/build/apps/lite_nginx --sizes 1 1024)
"${compare[@]}" "${article[@]}" --h1
"${compare[@]}" "${article[@]}"
pool=(--profile pool --pace "$bin/pace_proxy" --sizes 1 1024)
"${common[@]}" "${pool[@]}" --h1
"${common[@]}" "${pool[@]}"
# Linux 下采样需要 perf 对代理进程和 syscall tracepoint 的访问权限。
"${common[@]}" "${article[@]}" --perf-dir /tmp/profile --h1
"${common[@]}" "${article[@]}" --perf-dir /tmp/profile
"${common[@]}" "${pool[@]}" --only pacend pace --perf-dir /tmp/profile --h1
"${common[@]}" "${pool[@]}" --only pacend pace --perf-dir /tmp/profile
perf report --stdio --no-children --sort dso,symbol -i /tmp/profile/article-h2-1024-pacend.data
```

`--perf-dir` 单独运行。用 `perf stat` 只统计代理进程组，负载为 `-t1 -c1 -m1 -n256`，含建连、两个方向以及未读到数据的系统调用。用 `perf record -e cpu-clock -F 997` 在上述并发下另采 3 秒。CSV 的系统调用列是串行总数，百分比是并发采样结果。前 20 行使用改动前的构建，PACEND 和独立 PACE 保留同一批目标文件的符号。最后 6 行来自临时实验，实验二进制未保留全部符号。libc 拷贝列按本机 `memcpy` 与下一函数的相对地址区间 `[0xa33c0, 0xa3500)` 归类，无法区分所有调用方。AES 列仅计两个可辨识的加密内核符号，0 不代表未加密。不同的库和机器需要重新确认符号。

[各轮日志](profile-rounds.txt) 中 `nginx` 是 OpenResty，`lite` 是 lite-nginx。`current-*`、`same-current`、`original-current` 对比最终版和改前的 `before`。`pool-*` 是改动前关闭固定 Host 的三方对照。`native-*` 和 `h2-small` 在[独立程序](pace_proxy.cpp)上用 `--only pace pace_before --pace <实验版> --pace-before <对照版>`，`native-h2c` 另加 `--h2c`。其余实验以 `pacend` 表示实验版，`before` 表示该组自己的对照。`same-host`、`original`、`final-h1`、`final-h2` 是优化过程中的三轮记录，当时还包含一个后来删除的固定字段适配器，四个代理未轮完所有顺序。所有 PACE 原型均只在临时实例中构建，未写入项目依赖。
