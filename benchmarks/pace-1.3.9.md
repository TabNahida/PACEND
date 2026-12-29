# PACE 1.3.9 升级复测

**[PACE #87](https://github.com/TabNahida/PACE/issues/87) 大幅减少了重复监听，1 MiB TLS 吞吐只增加约 1%。** 两次 4 MiB TLS 测试的吞吐都比 1.3.8 低，p99 都有所改善。另在独立 PACE 程序上定位到明文 HTTP/2 的反复读空，已提交 [PACE #88](https://github.com/TabNahida/PACE/issues/88)。本次没有改 PACEND 运行时或配置默认值。

[逐轮数据](pace-1.3.9-rounds.txt) · [系统调用](pace-1.3.9-perf.csv) · [监听和读空计数](pace-1.3.9-readiness.csv) · [按连接方向统计](pace-1.3.9-directions.csv) · [宿主机负载](pace-1.3.9-load.csv)

## 同配置三方对照

三方均使用 `proxy_buffering off`。表中各格是 **请求数/秒和 p99 毫秒** 的中位数。升级变化以 1.3.8 为分母，与 lite-nginx 的差距以 lite-nginx 为分母。用同一台虚拟机、同一时段重新编译并轮换对照，避免跨批次比较绝对吞吐。

| 下游与响应 | PACEND + 1.3.8 | PACEND + 1.3.9 | 升级变化 | lite-nginx | 新版相对 lite |
| --- | ---: | ---: | ---: | ---: | ---: |
| TLS，1 KiB | 421,315 / 2.134 | 424,605 / 2.315 | +0.8% | 463,583.5 / 1.985 | −8.4% |
| TLS，1 MiB | 8,762.5 / 19.828 | 8,872 / 19.723 | +1.2% | 10,087 / 20.469 | −12.0% |
| TLS，4 MiB | 2,342.5 / 47.481 | 2,305.5 / 45.766 | −1.6% | 2,184 / 54.057 | +5.6% |
| h2c，1 KiB | 430,370.5 / 2.957 | 440,509.5 / 2.693 | +2.4% | 492,259.5 / 2.005 | −10.5% |
| h2c，1 MiB | 14,670 / 13.063 | 15,031 / 13.439 | +2.5% | 17,906 / 14.189 | −16.1% |

上表每轮 2 秒。TLS 使用原版 lite-nginx。**h2c 只作明文诊断**，原版在明文端口默认选择 HTTP/1.1，另编译一份仅在 `apps/lite_nginx/src/runtime/ServerLauncher.cpp` 设置 `options.allow_http1 = listener.tls;` 的对照版，强制测试端口走 HTTP/2。

TLS 大包另做 3 轮、每轮 3 秒的复核，先测 4 MiB，再测 1 MiB。

| 响应 | PACEND + 1.3.8 | PACEND + 1.3.9 | 升级变化 | lite-nginx | 新版相对 lite |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1 MiB | 8,627.7 / 19.864 | 8,715 / 18.116 | +1.0% | 9,646.7 / 21.525 | −9.7% |
| 4 MiB | 2,297.3 / 47.338 | 2,185.3 / 41.334 | −4.9% | 2,214.7 / 46.650 | −1.3% |

4 MiB 的 6 轮里 1.3.9 吞吐均低于 1.3.8。与 lite-nginx 的排名在两组间发生互换。1 MiB 的提升小于部分逐轮波动，不宜据此预期所有场景都能稳定提速。

## #87 解决了多少重复注册

[1.3.9 的读取逻辑](https://github.com/TabNahida/PACE/blob/v1.3.9/src/http1/http1.cpp#L2495-L2508)针对 Linux epoll 下从明文 HTTP/1.1 上游转发定长响应的 HTTP/2 代理。上一段正文交给下游后，下次需要更多数据时先尝试一次非阻塞读取，读空时仍按正常路径等待读就绪。

新加的 `--readiness` 用 perf stat 的 tracepoint 过滤器统计 epoll_ctl 调用类型和 recvfrom 返回 EAGAIN 的次数。计数覆盖代理进程组的两端，包含建连、清理和失败调用。下表为 TLS、1 MiB、16 连接 × 8 流、8,192 个成功请求的独立采样。总数等于新增、删除和修改之和。

| 程序 | epoll_ctl 总数 | 新增 | 删除 | 修改 | recvfrom | EAGAIN |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1.3.8 | 109,258 | 54,563 | 54,550 | 145 | 188,438 | 8,205 |
| 1.3.9 | 16,609 | 8,209 | 8,241 | 159 | 189,545 | 8,206 |
| lite-nginx | 554 | 270 | 143 | 141 | 152,637 | 5,674 |

- TLS 多流的 epoll_ctl 减少 **84.8%**，主要来自新增和删除。另一轮 `--perf-dir` 的入口总数从 98,347 降到 16,623（−83.1%）。相同响应在 256 个串行请求下，两版均为 521 次，串行测不出这项改善。
- 4 MiB、16 连接 × 4 流、2,048 个请求时，epoll_ctl 从 5,553 降到 4,505，平均每请求从 2.71 降至 2.20。旧版本身在这个负载下的重复注册较少。没有证据能把 4 MiB 吞吐下降直接归因于某一次系统调用。
- 单独测 4 秒，使用进程组用户态和内核态时间增量估计每请求 CPU。1 MiB 正序和反序分别为旧版 399.30 / 399.62 µs，新版 401.37 / 391.43 µs，lite-nginx 354.56 / 354.66 µs。新版与旧版非常接近，比 lite-nginx 高约 10% 至 13%。4 MiB 分别为 1,552.07、1,540.02、1,530.40 µs。系统调用降幅没有等比例转化为 CPU 节省。

## 明文 HTTP/2 仍有大量读空

1 MiB h2c 下，新版 epoll_ctl 从 81,315 降到 16,630，但 recvfrom 读空只从 120,850 变为 120,658，lite-nginx 明文对照为 8,129。为定位这些读空，另用只链接 PACE 的 [pace_proxy](pace_proxy.cpp) 测量。每组仍是 8,192 个请求和 16 条客户端连接。下表只看代理从客户端读取的方向。

| 独立 PACE 1.3.9 | recvfrom | EAGAIN | 每请求读空 |
| --- | ---: | ---: | ---: |
| h2c | 120,308 | 112,019 | 13.67 |
| h2c 复核 | 120,036 | 111,710 | 13.64 |
| TLS | 7,856 | 15 | 0.002 |

在独立程序上用 perf record 跟踪 accept/accept4 成功返回的描述符和 connect 的目标描述符，close 时移除映射，按线程匹配 recvfrom 入口和返回值。采样前已存在、方向不明的描述符单列 unknown，未摊入客户端。原始事件随虚拟机清理，只保留汇总。

[明文驱动](https://github.com/TabNahida/PACE/blob/v1.3.9/src/http2/http2.cpp#L69-L72)允许每次检查输入，[连接循环](https://github.com/TabNahida/PACE/blob/v1.3.9/src/http2/http2.cpp#L1612-L1638)在只推进输出时也可能继续尝试读取。后续可对照测试读空后短暂跳过重复探测的策略，同时保证及时处理流控、重置及新请求。这组数据只适用于明文路径，无法用来解释 TLS 的剩余差距。

## 缓冲配置

`buf139` 中 before 和 pacend 使用同一个 1.3.9 二进制，分别关闭和开启 `proxy_buffering`。lite-nginx 保持关闭。1 KiB 下开启后从 426,828 升至 481,226 req/s，1 MiB 从 9,388.5 升至 9,633.5 req/s。同组 lite-nginx 分别为 466,459.5 和 10,032 req/s。缓冲会改变响应交付时机，内存开销可参考[此前的独立测试](http2-1.3.7.md)，未调整默认行为。

其他各组 before 为 1.3.8，pacend 为 1.3.9。主表来自 tls139 和 clear139，加长组来自 repeat139。约每两秒采样宿主机 clang 和虚拟机的 CPU 占用（100% 为一个逻辑核），本轮各组均未观察到宿主机并行编译占用。

## 环境与复现

临时 Lima Debian 13 arm64，8 vCPU、8 GiB，Apple M6 宿主机。客户端、代理和源站共享虚拟机 CPU，IPv4 回环，未绑核。两个 PACEND 都是 0.2.0，从 tab-repo 取正式发布包，源码目录逐文件一致，只有 xmake 指定的 PACE 版本不同。xmake 3.1.2、Clang 22、LLD、静态 libc++、mimalloc 3.7.2、OpenSSL 3.5.7，Release 构建，开启 nginx 兼容和 LuaJIT，关闭 PGO 和 LTO。[lite-nginx 和 http_benchmark_backend](https://github.com/fiber-net-gateway/fiber-gateway-cpp/tree/609788856a902aabda1f510707fbd7569eedacd5) 使用 Clang 22、libc++、CMake Release、BoringSSL，关闭 LTO。

[压测脚本](proxy.py)使用固定上游 Host、HTTP/1.1 上游连接池 256、空闲超时 60 秒、关闭日志和缓存。代理和源站各 4 worker，h2load 1.69.0 使用 4 线程。1 KiB、1 MiB、4 MiB 分别使用 32 × 8、16 × 8、16 × 4 个连接和流。每个程序每个尺寸预热 1 秒，正式测 3 轮，每轮 2 秒，加长组每轮 3 秒，轮换顺序。每次压测前单独核对 HTTP 版本、200 和完整响应内容，压测时校验成功数、状态码和字节数。表格分别取吞吐和 p99 的中位数。并发固定，闭环请求速率随代理变化。短测不代表不同网络或业务下的稳定差距。

在两份独立源码目录中分别指定 `tab-repo@pace 1.3.8` 和 `tab-repo@pace 1.3.9`，各自运行以下命令。

```bash
xmake repo -u tab-repo
xmake f -c -y -m release --nginx_compat=y --toolchain=clang --runtimes=c++_static
xmake build -r pacend
```

以下 Bash 命令在新版目录执行。BEFORE 指向旧版构建的 nginx 软链接，LITE 为原版 lite-nginx，ORIGIN 和 H2LOAD 分别指向公共源站和 h2load。LITE_H2C 仅用于明文诊断，构建差异见上文。perf 需要代理进程组的跟踪权限。

```bash
bin=build/linux/arm64/release
bench=(python3 benchmarks/proxy.py --pacend "$bin/nginx" --before "$BEFORE"
       --lite-nginx "$LITE" --origin "$ORIGIN" --h2load "$H2LOAD"
       --article --profile article --workers 4 --origin-workers 4
       --only before pacend lite --warmup 1 --seconds 2 --rounds 3)
"${bench[@]}" --sizes 1024 1 4096
"${bench[@]}" --sizes 1024 1 --h2c --lite-nginx "$LITE_H2C"
"${bench[@]}" --sizes 4096 1024 --seconds 3
"${bench[@]}" --sizes 1024 --readiness results/serial
"${bench[@]}" --sizes 1024 --readiness results/multi --perf-requests 8192
"${bench[@]}" --sizes 1024 --readiness results/multi --perf-requests 8192 --h2c --lite-nginx "$LITE_H2C"
"${bench[@]}" --sizes 4096 --readiness results/multi --perf-requests 2048
"${bench[@]}" --sizes 4096 --memory --seconds 4
"${bench[@]}" --sizes 1024 --perf-dir results/perf --perf-requests 8192
"${bench[@]}" --sizes 1024 --memory --seconds 4
"${bench[@]}" --only lite pacend before --sizes 1024 --memory --seconds 4
"${bench[@]}" --sizes 1 1024 --before "$bin/nginx" --pacend-buffering
```
