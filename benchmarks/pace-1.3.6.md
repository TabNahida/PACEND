# PACE 1.3.6 升级复测

本轮使用 [TabNahida/repo-xmake](https://github.com/TabNahida/repo-xmake/tree/0fe705f314fc6f6ee70bb08874308270de8de241) 的正式包。两个 PACEND 都开启 nginx 兼容和 mimalloc，都没有修改 PACE。基线保留升级前的 PACEND + PACE 1.3.5，新版使用 1.3.6 并启用定长响应转发。与 [1.3.5 临时原型](speed.md) 的数据分开比较。

## 同一源站的反向代理

每格为 **请求数/秒和 p99 毫秒**，各取三轮中位数。变化列只比较吞吐，分别以旧版和 lite-nginx 为分母。逐轮结果见[测试记录](pace-1.3.6-rounds.txt)。

| 下游 | 响应 | 1.3.5 | 1.3.6 | 相对旧版 | lite-nginx | 相对 lite |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| HTTP/1.1 | 1 KiB | 467,333.5 / 2.940 | 467,813.5 / 3.313 | +0.1% | 386,045.5 / 3.088 | +21.2% |
| HTTP/1.1 | 256 KiB | 80,938.5 / 4.424 | 82,361.5 / 4.622 | +1.8% | 78,870.0 / 4.990 | +4.4% |
| HTTP/1.1 | 1 MiB | 15,801.5 / 14.206 | 20,432.5 / 13.651 | +29.3% | 21,259.5 / 13.571 | -3.9% |
| HTTP/1.1 | 4 MiB | 2,458.0 / 50.870 | 3,636.5 / 38.261 | +47.9% | 3,424.5 / 41.392 | +6.2% |
| HTTP/2 TLS | 1 KiB | 419,415.0 / 2.023 | 418,838.0 / 2.155 | -0.1% | 459,255.5 / 1.748 | -8.8% |
| HTTP/2 TLS | 1 MiB | 8,191.5 / 21.790 | 8,492.5 / 20.462 | +3.7% | 9,975.0 / 21.306 | -14.9% |
| HTTP/2 TLS | 4 MiB | 2,216.0 / 46.179 | 2,260.0 / 48.420 | +2.0% | 2,107.0 / 58.758 | +7.3% |

- 明文 HTTP/1.1 的主要收益集中在大响应。1 MiB 的吞吐差距从 25.7% 收窄到 3.9%，4 MiB 的吞吐和 p99 均好于 lite-nginx。1 KiB 的吞吐几乎没变，p99 却高于旧版和 lite-nginx。
- HTTP/2 的 1 MiB 仍是最大吞吐差距，尽管这组 PACEND 的 p99 较低。4 MiB 下 PACEND 的吞吐领先，但 p99 高于旧版。不同大小使用的并发不同，不能单凭这两行推断响应大小的因果作用。
- 压测采用闭环并发，各程序承受的实际请求速率不同。短轮次、小幅波动和虚拟机调度都会影响排名，不能当作同到达速率的延迟保证。

## 版本变化和实测成本

[PACE #78](https://github.com/TabNahida/PACE/issues/78) 增加了[定长响应转发](https://github.com/TabNahida/PACE/blob/v1.3.6/src/http1/http1.cpp#L2826-L2895)。[PACEND](../src/config.cpp) 只给显式配置或继承 `proxy_buffering off` 且无缓冲要求的路由设置 `relay_threshold = 128 * 1024`。阈值沿用上次实验，未针对每个响应尺寸调整。对于直接代理、两端明文 HTTP/1.1、无正文 GET、上游定长 200，达到阈值后可以先发响应头和首段数据，再用至多 64 KiB 的缓冲交替读写。上游中途断开时已提交的 200 无法换成 502，只能断开下游。未设置开关时保留原来的错误处理。`proxy_buffering on`、缓存、需要缓冲的过滤等不启用这条路径。8 MiB 的响应限制仍然生效。

[PACE #79](https://github.com/TabNahida/PACE/issues/79) 在 [HTTP/2 写入预算](https://github.com/TabNahida/PACE/blob/v1.3.6/src/http2/native.hpp#L149-L155)里给四个 DATA 帧头预留 36 字节，建议的有效载荷为 65,500 字节。单连接单流串行请求 256 次，每次响应 1 MiB，[写入分布](pace-1.3.6-writes.csv)显示以下变化。计数涵盖代理的两端，包含控制消息。

- HTTP/1.1 的 1,024 次 256 KiB 写入消失，新版有 4,093 次 64 KiB 写入。成功写入总数从 1,536 增到 4,611，吞吐仍明显提升。
- HTTP/2 的 58 字节写入从 3,840 次降为零，总成功写入从 8,966 次降至 5,126 次。lite-nginx 也有 4,093 次 58 字节写入。消除尾部小写入只解决了部分开销。

### 内存与 CPU

另起代理进程测量，1 MiB 压 5 秒，1 KiB 压 4 秒。约每 100 毫秒汇总代理进程组 `smaps_rollup` 的 PSS。CPU 为进程组 `/proc/PID/stat` 的用户和内核时间增量除以完成数。每组一次，不含源站、客户端或内核套接字缓冲区的内存。

| 下游与大小 | 代理 | PSS 中位 MiB | 采样最大 MiB | 空闲 3 秒 MiB | CPU µs/请求 |
| --- | --- | ---: | ---: | ---: | ---: |
| HTTP/1.1 1 MiB | 1.3.5 | 167.50 | 167.51 | 159.64 | 257.69 |
| | 1.3.6 | 27.33 | 29.54 | 29.56 | 181.66 |
| | lite-nginx | 8.25 | 8.47 | 8.22 | 174.35 |
| HTTP/2 TLS 1 MiB | 1.3.5 | 58.91 | 58.93 | 52.75 | 420.60 |
| | 1.3.6 | 54.99 | 55.00 | 53.02 | 424.82 |
| | lite-nginx | 12.68 | 14.11 | 10.71 | 352.74 |
| HTTP/2 TLS 1 KiB | 1.3.5 | 32.96 | 33.16 | 33.17 | 12.60 |
| | 1.3.6 | 32.92 | 33.12 | 33.12 | 9.06 |
| | lite-nginx | 12.33 | 12.38 | 12.32 | 8.14 |

1 MiB 明文的 PSS 中位数降低 83.7%，每请求 CPU 降低 29.5%。HTTP/2 的两档 CPU 仍比 lite-nginx 高 20.4% 和 11.3%。小包旧版在单次采样时只完成约 29.5 万请求/秒，明显偏离主表，不据此推断版本间的 CPU 收益。

## PACEND 配置层的影响

同一版本下，用 [独立程序](pace_proxy.cpp) 直接调用 `app.proxy`，保留同一 Host、连接池、转发阈值和分配器。每组轮换两份程序，各跑四轮。

| 下游 | 响应 | PACEND | 独立 PACE |
| --- | ---: | ---: | ---: |
| HTTP/1.1 | 1 MiB | 20,326.8 / 13.845 | 20,435.0 / 13.744 |
| HTTP/1.1 | 4 MiB | 3,473.5 / 38.557 | 3,541.5 / 37.902 |
| HTTP/2 TLS | 1 KiB | 417,156.0 / 2.023 | 415,300.2 / 2.142 |
| HTTP/2 TLS | 1 MiB | 8,073.2 / 22.756 | 7,920.0 / 24.490 |

这四组的吞吐差异都在 2% 以内。简单代理没有明显的 PACEND 额外开销。

[add_header](../src/routes.cpp) 和 [access_log](../src/access_log.cpp) 会包装处理函数。用同一份链接 PACE 1.3.6 的 PACEND 二进制，在主表配置上只改变一项，测 HTTP/1.1 明文 1 MiB，四轮中位数如下。各行基线单独轮换。

| 改动 | 本组基线 | 改动后 | 吞吐变化 |
| --- | ---: | ---: | ---: |
| 删除 `proxy_buffering off` | 19,893.0 / 14.951 | 15,374.8 / 15.811 | -22.7% |
| 增加 `add_header X-Test enabled` | 18,835.0 / 15.904 | 13,891.8 / 15.407 | -26.2% |
| 换成 `access_log logs/access.log combined` | 20,248.8 / 14.419 | 15,031.5 / 13.079 | -25.8% |
| 独立 PACE 注册同一 GET，增加空包装函数 | 20,690.5 / 13.947 | 15,415.2 / 13.728 | -25.5% |

四行改动后均出现 1,024 次 256 KiB 写入。第一行是有意保留的缓冲语义。后两种 PACEND 配置虽然仍设为 `off`，但包装后的函数无法通过 [PACE 对原生代理类型的检查](https://github.com/TabNahida/PACE/blob/v1.3.6/src/http1/http1.cpp#L3250-L3276)。空包装只转调原处理函数，也复现了同样的切换。无法把吞吐降幅都算作日志 I/O 或响应头处理的代价。已向上游提交 [PACE #80](https://github.com/TabNahida/PACE/issues/80)，包含独立复现代码和保留分段转发的接口建议。当前保留用户配置的响应头和日志。

## HTTP/2 还差在哪里

固定总并发为 128，分别测试 128 个连接各 1 流、16 个连接各 8 流。两种布局单独运行，每种交替四轮。1 KiB 的总并发低于主表。

| 响应 | 连接 × 流 | PACEND + 1.3.6 | lite-nginx | 相对 lite 吞吐 |
| --- | ---: | ---: | ---: | ---: |
| 1 KiB | 128 × 1 | 250,417.2 / 1.456 | 280,305.2 / 1.769 | -10.7% |
| 1 KiB | 16 × 8 | 386,002.2 / 1.029 | 407,818.8 / 1.090 | -5.3% |
| 1 MiB | 128 × 1 | 8,324.2 / 29.909 | 9,334.2 / 24.676 | -10.8% |
| 1 MiB | 16 × 8 | 8,086.2 / 22.381 | 9,665.8 / 21.751 | -16.3% |

单流仍有差距，多路复用对两个尺寸的影响不同。下面是后续值得分别验证的两项，采样占比不能直接换算成可提升的百分比。

1. **1 MiB 的数据复制与事件循环。** [并发 CPU 采样](pace-1.3.6-cpu.txt)中 PACEND 的 AES-GCM 内核占 28.55%，lite-nginx 占 32.47%。PACEND 的字节向量插入占 5.13%。另一次用户态调用栈采样中，3,988 个样本里有 371 个落在这类插入函数，直接调用者都是 [TLS 的 append_sealed](https://github.com/TabNahida/PACE/blob/v1.3.6/src/tls/record.cpp#L253-L286)。该轮 perf 有符号展开警告，仅使用能辨认的直接调用者。[HTTP/2 流式 DATA](https://github.com/TabNahida/PACE/blob/v1.3.6/src/http2/native.hpp#L1849-L1864) 也会进入帧队列。可先在 PACE 里独立验证减少中间拷贝的收益。另测 256 个串行请求，PACEND 调用 `epoll_pwait` 5,898 次，lite-nginx 调用 `epoll_pwait2` 831 次。需进一步区分轮询和实际等待，串行计数不能解释并发下的全部差距。
2. **1 KiB 的每请求开销。** [串行调用统计](pace-1.3.6-perf.csv)里 PACEND 与 lite-nginx 的 socket 发送次数分别为 774 和 771，接收次数为 775 和 774。两种 epoll 等待调用分别为 1,290 和 518 次。并发下 PACEND 的请求对象移动占 1.68%，取消定时器占 1.41%，检查取消状态占 1.31%。小包开销分散，下一步可单独对照调度、定时器与请求对象传递，保留超时和取消行为。

## 环境和复现

- Apple M6 宿主机，临时 Lima Debian 13 arm64，Linux 6.12.115，8 vCPU、8 GiB。客户端、代理和源站同机走 IPv4 回环，共享 CPU，未绑核或独占宿主机。沿用文章对应的 GET 并发设置，不与文章的绝对分数横比。
- xmake 3.1.2，Clang 22.1.8，LLD，静态 libc++、mimalloc 3.7.2，OpenSSL 3.5.7，Linux release 无 PGO 或 LTO。[lite-nginx 和源站](https://github.com/fiber-net-gateway/fiber-gateway-cpp/tree/609788856a902aabda1f510707fbd7569eedacd5) 用 CMake Release，lite-nginx 使用 BoringSSL。
- 代理及源站各 4 个 worker，固定上游 Host 为 `benchmark-backend`，连接池 256、空闲超时 60 秒。主表关闭访问日志、缓存和代理缓冲。h2load 1.69.0，4 线程，HTTP/2 使用 TLS 1.3，指定 AES-128-GCM。HTTP/1.1 由小到大分别为 256、128、128、64 个连接，各 1 流。HTTP/2 依次为 32 × 8、16 × 8、16 × 4。每个尺寸、每份程序预热 1 秒，每轮 2 秒，轮换顺序。脚本单独验证协议与响应内容，检查计时段的完成、状态和错误计数。
- 先保留升级前同参数编译的 1.3.5 版 `pacend` 和指向它的 `nginx` 链接。环境变量 `BEFORE` 指向该链接，`LITE`、`ORIGIN`、`H2LOAD` 分别指向 lite_nginx、http_benchmark_backend 和 h2load。已有工作区可先运行 `xmake repo -u tab-repo`。

```bash
xmake f -c -y -m release --nginx_compat=y --toolchain=clang --runtimes=c++_static
xmake build -r pacend
xmake build -r pace_proxy
bin=build/linux/arm64/release
bench=(python3 benchmarks/proxy.py --pacend "$bin/nginx" --before "$BEFORE"
       --lite-nginx "$LITE" --origin "$ORIGIN" --h2load "$H2LOAD"
       --profile article --workers 4 --origin-workers 4 --warmup 1 --seconds 2)
main=("${bench[@]}" --article --rounds 3 --only before pacend lite)
"${main[@]}" --h1 --sizes 1024 4096 256 1
"${main[@]}" --sizes 1024 1 4096
control=("${bench[@]}" --article --rounds 4 --only pacend pace --pace "$bin/pace_proxy")
"${control[@]}" --h1 --sizes 1024 4096
"${control[@]}" --sizes 1024 1
for n in 1 8; do
    "${bench[@]}" --rounds 4 --only pacend lite --connections $((128/n)) --streams "$n" --sizes 1024 1
done
```

分别加 `--memory --seconds 5`、`--write-sizes DIR` 或 `--perf-dir DIR` 做独立诊断。perf 统计代理进程组，串行计数使用一个连接一个流。并发采样使用 cpu-clock 997 Hz、3 秒，PACEND 用相同目标文件去掉链接时的 `-s`，核实 `.text` 一致。补充调用栈使用 cpu-clock:u 697 Hz、DWARF 4096 字节。

记录中 `upgrade136`、`memory136` 和 `writes136` 的 `before` 是 1.3.5。`filter136` 和 `fw136` 的 `before` 是 1.3.6 简单代理，`pacend` 分别删除缓冲指令、添加响应头或开启日志。`noop136` 和 `noopwrites136` 使用 #80 中的临时独立程序，`pace_before` 直接注册处理函数，`pace` 使用空包装。
