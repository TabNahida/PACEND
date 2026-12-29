# PACE 1.3.8 升级复测

**同配置下，1 MiB TLS 的吞吐差距从 16.0% 缩到 10.8%，h2c 从 31.0% 缩到 16.5%。** 本次只升级 PACE，未改 PACEND 的转发逻辑或缓冲默认值。1 KiB TLS 的版本间差异小，4 MiB TLS 的两组结果见下。

[逐轮记录](pace-1.3.8-rounds.txt) · [写入长度分布](pace-1.3.8-writes.csv) · [系统调用计数](pace-1.3.8-perf.csv) · [宿主机负载摘要](pace-1.3.8-load.csv)

## 同配置对比

三方都用 `proxy_buffering off`。每格为 **req/s 和 p99 毫秒**。升级变化以 1.3.7 为分母，最后一列以 lite-nginx 为分母。下表使用每轮 2 秒、轮换 3 轮的复测，TLS 的 lite-nginx 为原版。

| 下游与响应 | PACEND + 1.3.7 | PACEND + 1.3.8 | 升级变化 | lite-nginx | 新版相对 lite |
| --- | ---: | ---: | ---: | ---: | ---: |
| TLS 1.3，1 KiB | 392,137.5 / 4.185 | 396,376.5 / 4.125 | +1.1% | 426,368.5 / 3.344 | −7.0% |
| TLS 1.3，1 MiB | 7,891.5 / 24.087 | 8,380 / 24.605 | +6.2% | 9,399.5 / 24.699 | −10.8% |
| TLS 1.3，4 MiB | 2,131.5 / 50.208 | 2,260.5 / 45.513 | +6.1% | 2,238.5 / 50.949 | +1.0% |
| h2c，1 KiB | 412,871.5 / 4.232 | 427,741.5 / 3.656 | +3.6% | 466,777.5 / 2.770 | −8.4% |
| h2c，1 MiB | 11,627 / 17.221 | 14,071.5 / 15.782 | +21.0% | 16,854.5 / 15.586 | −16.5% |

1 MiB TLS 三轮新版均比旧版快，但 p99 没有同步改善。1 KiB 只有一轮新版吞吐高于旧版，版本间的中位数差异不足以说明小包稳定提速。

**4 MiB 跑了两组。** 2 秒组中，新版的 2,134 至 2,306 req/s 与 lite-nginx 的 2,143 至 2,324.5 req/s 重叠。每轮加长到 3 秒，1.3.7、1.3.8 和 lite-nginx 分别为 2,041.3 / 42.190、2,107 / 40.771 和 2,189.7 / 44.889。新版相对旧版提高 3.2%，相对 lite-nginx 低 3.8%。两次都比旧版快，和 lite-nginx 的排名发生互换。

**h2c 仅用于诊断。** 原版 lite-nginx 在明文入口默认选择 HTTP/1.1。明文对照沿用前次方法，仅在 `apps/lite_nginx/src/runtime/ServerLauncher.cpp` 设置 `options.allow_http1 = listener.tls;`，强制测试端口使用 HTTP/2。[PACE #82](https://github.com/TabNahida/PACE/issues/82) 在 h2c 上复用了较大正文片段的借用机制，减少中间复制和交接，帧队列在写协程恢复前取得数据所有权。此项收益不能直接套用到 HTTPS。

## 多流短写变化

[上次诊断](http2-1.3.7.md)发现，多条流交错时，单独限制源站一次读取的长度仍无法保证整个 DATA 批次落在 64 KiB 之内。[1.3.8 的组帧循环](https://github.com/TabNahida/PACE/blob/v1.3.8/src/http2/native.hpp#L1915-L1927)把已经排队的控制帧、正文和新帧头都计入剩余空间。只有 DATA 的有效负载消耗流控额度。

用 4 线程、16 连接、每连接 8 个并发流，固定完成 8,192 个 1 MiB 请求。perf 统计代理进程组两端成功的 sendto、sendmsg、write 和 writev，包含上游请求、下游响应和少量其他写入。长度是系统调用返回值，不能当作 TCP 包长。

| TLS | 成功写入总数 | 58 字节 | 65,624 字节 |
| --- | ---: | ---: | ---: |
| PACEND + 1.3.7 | 222,395 | 34,529 | 119,864 |
| PACEND + 1.3.8 | 141,648 | 0 | 128,568 |
| lite-nginx | 160,703 | 5,236 | 126,965 |

**[PACE #81](https://github.com/TabNahida/PACE/issues/81) 的 58 字节短写在本次采样中消失，总写入减少 36.3%。** 单独用 perf stat 再跑一轮相同请求数，按完成数归一化。send 合计 sendto 和 sendmsg，epoll 等待合计 epoll_pwait 和 epoll_pwait2。入口计数包含未成功的调用，所以两表不完全对应。

| 每请求调用次数 | recvfrom | send | epoll 等待 | epoll_ctl |
| --- | ---: | ---: | ---: | ---: |
| PACEND + 1.3.7 | 22.97 | 27.67 | 6.80 | 13.02 |
| PACEND + 1.3.8 | 23.24 | 17.18 | 4.30 | 14.44 |
| lite-nginx | 18.67 | 19.05 | 0.16 | 0.07 |

新版每请求发送调用已经少于 lite-nginx。读取和事件注册仍然更多，特别是 epoll_ctl 没有随短写减少。两端共用一份计数，无法据此断言具体哪个套接字或函数占了多少时间。后续分析应按上下游区分读取和事件订阅，再看每请求 CPU 时间。

第二次采集同样的 8,192 个请求，旧版有 27,152 次 58 字节写入，新版仍为零。总写入分别为 226,816 和 139,894 次。写入 CSV 中 `wt138` 对应首轮，`check138` 对应复核。

另起代理单独压测 3 秒（`cpu138`），按进程组用户态和内核态 CPU 时间增量除以完成请求数。1 MiB 下，旧版、新版、lite-nginx 每请求 CPU 分别为 **424.31、402.53、343.48 µs**。新版比旧版少 5.1%，比 lite-nginx 多 17.2%。三者 PSS 中位数分别为 54.95、54.91、13.26 MiB。此处只测关闭缓冲的情况。

## 现有响应缓冲选项

同一份 1.3.8 PACEND 分别开启和关闭缓冲，其他配置不变，每轮 3 秒。**lite-nginx 保留 off**。此处只评估修改 PACEND 配置能得到什么收益，不能用来替代上面的同配置结论。

| TLS 响应 | PACEND off | PACEND on | 开启后变化 | lite-nginx off |
| --- | ---: | ---: | ---: | ---: |
| 1 KiB | 396,041.7 / 4.506 | 452,208.3 / 3.319 | +14.2% | 432,622.3 / 3.341 |
| 1 MiB | 8,894.7 / 24.464 | 9,620.3 / 23.540 | +8.2% | 9,296.3 / 25.615 |

开启缓冲的中位数分别比关闭缓冲的 lite-nginx 高 4.5% 和 3.5%。这会改变响应交付时机，并可能显著增加内存占用，参见[前次开关对照](http2-1.3.7.md)。仅适合可以等待完整响应、大小受控的接口。

## 如何核对数据

- `before` 是 1.3.7，`pacend` 是 1.3.8，`lite` 是 lite-nginx。仅 `buf138` 将 before 换为与 pacend 同一份 1.3.8 二进制，分别关闭和开启缓冲。
- 约每 2 秒采样宿主机 clang 及虚拟机的 CPU 使用率，100% 约为一个逻辑核。首批 `tls138`、`clear138` 和 `mem138` 期间宿主机并行编译，clang 峰值达 549% 至 646%。4 MiB 一轮甚至只有 1.3 req/s，p99 超过 7 秒。保留这三批记录，不用于结论。
- 主表取 `clean138`、`h2c138` 和 `smallclear138` 的全部轮次，4 MiB 加长复核取 `large138`。这些时段 clang 采样均为零，虚拟机 CPU 中位数为 704% 左右至 727%。其他后台任务和调度波动仍可能影响结果。吞吐、系统调用和 CPU/PSS 分开测量。
- macOS 和 Linux 的 4 项 xmake 测试均通过。HTTPS 集成在 Debian 及 macOS Homebrew Python 上均通过 HTTP/1.1、HTTP/2、HTTP/3。macOS 系统 Python 3.9 自带 LibreSSL 2.8.3 在 TLS 1.2 会话票据用例握手失败，两版均可复现。性能测试使用 TLS 1.3。

## 环境与复现

临时 Lima Debian 13 arm64，8 vCPU、8 GiB，Apple M6 宿主机。客户端、代理和源站共享虚拟机 CPU，IPv4 回环，未绑核。两个 PACEND 都是 0.2.0，从 tab-repo 取正式发布包，源码目录逐文件一致，只有 xmake 指定的 PACE 版本不同。xmake 3.1.2、Clang 22、LLD、静态 libc++、mimalloc 3.7.2、OpenSSL 3.5.7，Release、nginx 兼容和 LuaJIT 开启，关闭 PGO 和 LTO。[lite-nginx 和 http_benchmark_backend](https://github.com/fiber-net-gateway/fiber-gateway-cpp/tree/609788856a902aabda1f510707fbd7569eedacd5) 使用 Clang 22、libc++、CMake Release、BoringSSL，关闭 LTO。

[压测脚本](proxy.py)使用固定上游 Host、HTTP/1.1 上游连接池 256、空闲超时 60 秒、关闭日志和缓存。代理和源站各 4 worker，h2load 1.69.0 使用 4 线程。1 KiB、1 MiB、4 MiB 分别使用 32 × 8、16 × 8、16 × 4 个连接和流。每个程序每个尺寸预热 1 秒，正式测 3 轮，每轮 3 秒，轮换顺序。每次压测前单独核对 HTTP 版本、200 和完整响应内容，压测时校验成功数、状态码和字节数。表格分别取吞吐和 p99 的中位数。并发固定，闭环请求速率随代理变化。短测不代表不同网络或业务下的稳定差距。

在两份独立源码目录中分别指定 `tab-repo@pace 1.3.7` 和 `tab-repo@pace 1.3.8`，各自运行以下命令。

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
       --only before pacend lite --warmup 1 --seconds 3 --rounds 3)
"${bench[@]}" --sizes 1024 1 4096 --seconds 2
"${bench[@]}" --sizes 4096
for size in 1024 1; do
    "${bench[@]}" --sizes "$size" --h2c --lite-nginx "$LITE_H2C" --seconds 2
done
"${bench[@]}" --sizes 1024 --write-sizes results/writes --perf-requests 8192
"${bench[@]}" --sizes 1024 --perf-dir results/perf --perf-requests 8192
"${bench[@]}" --sizes 1024 --memory --seconds 3
"${bench[@]}" --sizes 1 1024 --before "$bin/nginx" --pacend-buffering
```
