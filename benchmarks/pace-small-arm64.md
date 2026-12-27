# ARM64 小响应与代理内存占用

基线为 PACEND 0.2.0 加 PACE `a70067d9`，新版同时使用本轮 PACE 和 PACEND 工作树。旧版二进制与[上次的优化版](pace-tls-arm64.md)校验值一致，lite-nginx 和源站也保持一致。两组 PACEND 的版本输出都仍为 PACE 1.3.9。

[逐轮数据、进程内存分项和二进制 SHA-256](pace-small-arm64-rounds.txt)

## 同机轮换对照

表格分别取吞吐量（req/s）和 P99（ms）的中位数。吞吐变化的分母分别为基线和 lite-nginx。三方都关闭 `proxy_buffering`。

| 协议与正文 | 基线 | 新版 | 吞吐变化 | lite-nginx | 新版相对 lite |
| --- | ---: | ---: | ---: | ---: | ---: |
| TLS，1 KiB | 433,342.7 / 1.634 | 472,448.7 / 1.589 | +9.0% | 473,831.3 / 1.563 | -0.3% |
| TLS，1 MiB | 9,771.3 / 17.329 | 9,595.0 / 17.364 | -1.8% | 9,869.7 / 21.780 | -2.8% |
| TLS，4 MiB | 2,456.0 / 45.745 | 2,436.3 / 45.999 | -0.8% | 2,119.7 / 56.857 | +14.9% |
| h2c，1 KiB | 443,598.0 / 2.636 | 493,595.0 / 2.369 | +11.3% | 485,942.5 / 2.111 | +1.6% |
| h2c，1 MiB | 16,796.0 / 15.160 | 16,590.5 / 14.746 | -1.2% | 17,361.5 / 14.041 | -4.4% |

新版 1 KiB TLS 吞吐比基线高 9.0%，比 lite-nginx 低 0.3%。较短的 `trial` 轮次中 PACEND 领先 4.7%，两次复测的排名不同，按接近持平解读。h2c 的小响应吞吐提高 11.3%，P99 比 lite-nginx 高 0.258 ms。

1 MiB 和 4 MiB TLS 吞吐比基线低 1.8% 和 0.8%。短测和加长测试中 1 MiB TLS 均略低于基线，仍需留意。4 MiB TLS 吞吐比 lite-nginx 高 14.9%。

HTTP/1 上游一次读全的定长正文可以随待发送的 HTTP/2 响应头交给流持有，减少生产者等待写入和再次唤醒的开销。仅对正文不超过 4 KiB、字符串容量不超过 8 KiB 的响应启用。最后一帧 DATA 带 END_STREAM，仍由连接和流两级窗口限制发送。分段响应、分块编码、缓存填充和隧道沿用原处理。

## 为什么内存差距大

每个尺寸单独启动三组代理，测量 4 秒。每约 100 ms 汇总代理进程组的 `/proc/PID/smaps_rollup`。内存单位为 MiB，负载期间各列分别取中位数，空闲值在压测结束 3 秒后采集。匿名大页列为 `AnonHugePages` 的 RSS，和匿名 PSS 有重叠，不能相加。每请求 CPU 时间取代理进程组用户态和内核态时间增量除以完成请求数。未计入客户端、源站和内核套接字缓冲。

| TLS 正文 | 代理 | PSS | 匿名 PSS | 文件 PSS | 匿名大页 RSS | 空闲 PSS | CPU µs/请求 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 KiB | 基线 | 32.89 | 24.83 | 8.07 | 18.00 | 33.17 | 8.93 |
| 1 KiB | 新版 | 22.56 | 14.48 | 8.07 | 0.00 | 22.81 | 8.06 |
| 1 KiB | lite-nginx | 12.02 | 8.24 | 3.78 | 0.00 | 12.03 | 7.79 |
| 1 MiB | 基线 | 54.98 | 46.92 | 8.07 | 40.00 | 55.27 | 363.00 |
| 1 MiB | 新版 | 31.65 | 23.59 | 8.06 | 0.00 | 32.33 | 370.30 |
| 1 MiB | lite-nginx | 13.07 | 9.30 | 3.78 | 0.00 | 12.24 | 345.14 |

1 KiB TLS 每请求 CPU 时间从 8.93 降到 8.06 µs，PSS 降低 31.4%。1 MiB TLS 的 PSS 降低 42.4%，仍是 lite-nginx 的 2.42 倍。剩余差距主要是约 14.3 MiB 匿名 PSS 和约 4.3 MiB 文件映射 PSS。1 MiB 每请求 CPU 时间增加约 2.0%，次缺页从 0.0091 增至 0.2341。内存策略改变了页复用与归还的平衡，单次采样不能精确分离各因素对吞吐的贡献。

- 该虚拟机的透明大页策略为 `always`，每页 2 MiB。旧版用 mimalloc 管理多个 worker 的分配区，只访问其中一部分也可能让整张大页驻留。同一旧版进程先测 1 KiB 再测 1 MiB，用不同环境变量分别重启做对照。1 MiB 负载下 PSS 从 57.63 MiB 降到只禁用透明大页时的 40.39 MiB，再把回收延迟降到 10 ms、倍率设为 1 后为 35.38 MiB。这组诊断顺序与上表的独立进程不同。
- 在单独的诊断构建中，每约 450 ms 在 HTTP/2 循环内通过 `mi_theap_visit_blocks` 采样，按分配大小类别乘以在用块数。1 MiB 阶段四个 worker 同序号的样本合计约 7.6–8.3 MiB。这只统计四个工作线程的当前分配，采样时刻也不完全同步，不能据此把 PSS 的其余部分全部归因于分配器。PSS 还包含分配区内的空闲空间、其他线程和文件映射。
- 新版仅在 Linux 启用 mimalloc 的 PACEND 进程中默认关闭透明大页，把 `purge_delay` 从 1,000 ms 调到 25 ms，保留默认倍率。更激进的回收参数没有显示稳定的额外收益。可在启动前设置 `MIMALLOC_ALLOW_THP=2 MIMALLOC_PURGE_DELAY=1000` 使用旧策略。回收仍依赖后续分配活动，空闲不保证立即归还内存。主机大页策略和分配器不同会影响收益。

## 复现

按[前次构建方法](pace-tls-arm64.md#环境与复现)重建 Lima Debian 13 ARM64，8 vCPU、8 GiB，Linux 6.12.115。Clang 22.1.8、静态 libc++、OpenSSL 3.5.7、mimalloc 3.7.2、h2load 1.69.0。[lite-nginx 和源站](https://github.com/fiber-net-gateway/fiber-gateway-cpp/tree/609788856a902aabda1f510707fbd7569eedacd5)使用 BoringSSL。TLS 使用原版 lite-nginx，h2c 仅在对照版设置 `options.allow_http1 = listener.tls;`。两个版本都通过临时构建目录链接本地 PACE。新版在临时 pacend 目标上增加 `add_defines("PACEND_MIMALLOC")`，与本项目 Linux release 配置一致。

IPv4 回环，代理和源站各 4 worker，h2load 使用 4 线程。1 KiB、1 MiB、4 MiB 分别为 32 × 8、16 × 8、16 × 4 个连接和流。每组预热 1 秒，正式压测轮换顺序。使用固定 Host、HTTP/1.1 上游连接池 256、空闲超时 60 秒，关闭日志和缓存。闭环压测的请求到达速率随吞吐变化。短测结果只代表这台机器。

```bash
bench=(python3 benchmarks/proxy.py --pacend "$AFTER" --before "$BEFORE"
       --lite-nginx "$LITE" --origin "$ORIGIN" --h2load "$H2LOAD"
       --article --profile article --workers 4 --origin-workers 4
       --only before pacend lite --warmup 1 --rounds 3)
"${bench[@]}" --sizes 1 1024 4096 --seconds 3
"${bench[@]}" --sizes 1 1024 --seconds 2 --h2c --lite-nginx "$LITE_H2C"
"${bench[@]}" --sizes 1024 --memory --seconds 4
"${bench[@]}" --sizes 1 --memory --seconds 4
```

逐轮文件中 `full`、`clear`、`mem1024`、`mem1` 用于正式结果。`trial` 为早期 2 秒短测，`smalltest` 只修改 PACE。`adjust` 和 `override` 分别测试新版默认设置和环境变量覆盖。`base.mem`、`small.mem` 和 `purge.mem` 依次为旧版原设置、只关闭透明大页、再缩短回收延迟的实验。

工作线程采样表按行列出采样序号、线程数、在用块估算总量（MiB）和前七个分配类别（块大小字节数、各类别合计 KiB）。序号 1–4 对应 1 KiB，6–9 对应 1 MiB，过渡期和线程不全的样本没有用于估算。
