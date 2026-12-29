# PACE 1.3.5 转发路径和编译优化复测

本轮没有全面超过 lite-nginx。默认构建仍使用原版 PACE 1.3.5 与静态 mimalloc 3.7.2。新增可选的 Linux Clang PGO 构建，以及 [proxy.py](proxy.py) 的 `--write-sizes` 诊断。下文将可部署构建和修改 PACE 源码的隔离实验分开。可核对[逐轮结果](speed-rounds.txt)、[系统调用计数](speed-perf.csv)和[写入长度分布](speed-writes.csv)。

## 原版 PACE 的部署选项

每格为 **req/s 和 p99 毫秒**，两项分别取三轮中位数。每个尺寸先预热 1 秒，每轮 2 秒。PGO 组同时开启 ThinLTO。只在同一行内比较。

| 下游 | 响应 | 默认 | PGO + ThinLTO | lite-nginx | PGO 相对默认 |
| --- | ---: | ---: | ---: | ---: | ---: |
| HTTP/1.1 明文 | 1 KiB | 445,662 / 3.027 | 442,952 / 3.238 | 363,846 / 3.305 | −0.6% |
| HTTP/1.1 明文 | 256 KiB | 78,600 / 4.932 | 74,706 / 5.050 | 77,895 / 5.664 | −5.0% |
| HTTP/1.1 明文 | 1 MiB | 13,753 / 14.152 | 13,569 / 13.648 | 19,970 / 14.804 | −1.3% |
| HTTP/1.1 明文 | 4 MiB | 2,337 / 52.669 | 2,302 / 47.587 | 3,407 / 39.782 | −1.5% |
| HTTP/2 TLS | 1 KiB | 372,776 / 2.202 | 396,557 / 2.286 | 426,188 / 2.043 | +6.4% |
| HTTP/2 TLS | 1 MiB | 7,653 / 22.920 | 7,605 / 22.671 | 9,274 / 24.085 | −0.6% |
| HTTP/2 TLS | 4 MiB | 2,021 / 52.475 | 1,962 / 48.011 | 2,025 / 63.511 | −2.9% |

用 4、64、256 KiB 的 HTTP/1.1 和 HTTP/2 流量训练，同一份训练数据用于所有尺寸。256 KiB 属于训练尺寸。PGO 对流量分布敏感，大包收益不足以覆盖回退风险，所以保持可选。不要在生产环境部署采集用的二进制。

另做三轮、每轮 5 秒的 HTTP/2 1 KiB 复测。默认版 384,345 / 2.552，PGO 版 398,198 / 2.368，lite-nginx 420,425 / 2.429。PGO 吞吐提升 3.6%，仍低于 lite-nginx 5.3%。此前一组预热的 h2load 线程通知插入了 TLS 协议标签和值之间，脚本拒收该组。以上结果使用完整重跑数据。后续脚本会剔除该特定通知，仍要求 TLS 1.3 和 h2。

仅启用 ThinLTO 的独立对照中，1 KiB 的 HTTP/1.1 吞吐提高 2.0%，HTTP/2 两组分别提高 2.7% 和 1.4%。1 MiB 明文下降 3.6%，HTTP/2 两组分别变化 +3.0% 和 −0.4%。不同组的绝对吞吐不可直接相减，不能将 PGO 组的全部变化归因于训练数据。

## HTTP/1.1 的整包缓冲

[上一轮](allocator.md)定位到内存分配和整包缓冲。现在系统分配器已换成 mimalloc，但对于直连明文 GET，PACE 仍可能读完响应再写。用 Linux perf 观察 256 个串行 1 MiB 请求，默认版出现 1,024 次 256 KiB 写入。流式实验更多地使用接近 64 KiB 的写入。并发 CPU 采样中，默认版的内核 `__arch_copy_from_user` 和 `__arch_copy_to_user` 合计占 59.5%，实验版占 48.3%，lite-nginx 占 47.7%。采样比例不能直接换算成节省的 CPU 时间。大包场景下减少 syscall 次数本身不能保证更快。

在[原型基础上](https://github.com/TabNahida/PACE/issues/78#issuecomment-8110384015)复用 PACE 已有的 `response_body_buffer`。达到 128 KiB 的定长 200 响应使用读取游标分段转发，长块用 65,500 字节的接收窗口，写完再归还缓冲。两边均使用 mimalloc，与主表独立轮换。实验同时改变转发策略和缓冲复用，不能据此单独估计复用的收益。

| 响应 | 默认 | PACE 流式实验 | lite-nginx |
| --- | ---: | ---: | ---: |
| 1 KiB | 448,679 / 2.916 | 447,517 / 3.205 | 364,060 / 3.404 |
| 256 KiB | 75,744 / 4.945 | 76,130 / 5.008 | 75,747 / 5.184 |
| 1 MiB | 14,255 / 12.509 | 19,597 / 14.205 | 19,853 / 13.924 |
| 4 MiB | 2,365 / 47.860 | 3,622 / 40.150 | 3,431 / 39.355 |

4 MiB 的实验吞吐中位数高出 5.6%，其中一轮仅 3,035 req/s，p99 达 88 毫秒。1 MiB 仍落后 1.3%，p99 高于默认版。原型验证了阈值边界、HEAD、分块、二进制响应、首块提前送达、连接复用、截断和超限。响应头一旦发出，源站中途断开只能终止响应，不能再用 502 替换。错误统计、超时和取消仍需要上游验证。没有将这些库内部改动编入产品。

## HTTP/2 的额外小写入

[PACE #79](https://github.com/TabNahida/PACE/issues/79) 记录了复现方法。1 MiB 定长源站响应在读满 65,536 字节时，4 个 16 KiB DATA 帧再加 36 字节帧头，超过 TLS 的 64 KiB 写入预算。剩余的 36 字节单独封装后产生 58 字节写入。

| 同一组 256 个串行请求 | 原版 | 实验 |
| --- | ---: | ---: |
| `recvfrom` 调用 | 5,127 | 5,128 |
| `sendto` 调用 | 8,966 | 5,127 |
| `epoll_pwait` 调用 | 9,664 | 5,884 |
| 另测成功写入 58 字节的次数 | 3,839 | 0 |

只将上游读取窗口减去 36 字节，吞吐从 7,373 到 7,626 req/s，p99 从 21.886 到 22.384 毫秒。三轮吞吐范围有重叠。lite-nginx 同样有 3,752 次 58 字节写入，该差异解释不了整体差距。仅在 HTTP/2 组帧时扣除帧头预算，串行两组 `sendto` 都有 8,965 次。

1 KiB 原版 CPU 样本中，移动请求对象、取消定时器、检查取消状态分别占约 1.83%、1.25%、1.24%。1 MiB 原版的 TLS 加密内核占 26.19%，字节向量插入函数占 5.05%。在复用实验上仅将 TLS 写入向量的区间参数从迭代器改为指针，吞吐从 7,673 降至 7,573 req/s，未采用。采样没有把差距归结到某一个函数。

## 复现

临时 Lima Debian 13 arm64，Linux 6.12，8 vCPU、8 GiB，Clang 22、静态 libc++、LLD、xmake 3.1.2。PACEND 0.2.0 通过 tab-repo 使用 PACE 1.3.5，OpenSSL 3.5.7。lite-nginx 和公共源站均来自 [60978885](https://github.com/fiber-net-gateway/fiber-gateway-cpp/tree/609788856a902aabda1f510707fbd7569eedacd5)，Clang 22、libc++、CMake Release，lite-nginx 使用 BoringSSL，关闭 LTO。代理和源站各 4 worker，IPv4 回环，客户端、代理和源站共享 CPU，未绑核。固定上游 Host，HTTP/1.1 上游连接复用，访问日志、缓存、请求和响应缓冲配置关闭。h2load 1.69.0 使用 4 线程，HTTP/2 使用 TLS 1.3 和 TLS_AES_128_GCM_SHA256。闭环测试轮换顺序，校验协议、响应样本、失败数和总字节数。短测结果受调度影响。

| 响应 | HTTP/1.1 连接 | HTTP/2 连接 × 流 |
| --- | ---: | ---: |
| 1、4、64 KiB | 256 | 32 × 8 |
| 256 KiB、1 MiB | 128 | 16 × 8 |
| 4 MiB | 64 | 16 × 4 |

Linux PGO 需要与 Clang 匹配的 LLVM 工具（含 llvm-ar、llvm-profdata）、LLD 和 compiler-rt。以下 Bash 示例假定工具已在 PATH 中。用新目录存放每次训练结果，避免复用指向旧数据的 xmake 包缓存。采集时用前台 `pacend` 运行，正常退出后合并计数。应用到自己的服务时，用代表实际业务的流量替换训练步骤。

```bash
set -e
ulimit -n 8192
work=$(mktemp -d)
mkdir "$work/raw"
bin="$PWD/build/linux/arm64/release"
cfg=(xmake f -c -y -m release --nginx_compat=y --toolchain=clang --runtimes=c++_static)
common=(python3 -B benchmarks/proxy.py --h2load /tmp/deps/h2/src/h2load
        --origin /tmp/lite/build/example/http_benchmark_backend
        --workers 4 --origin-workers 4 --article --profile article --warmup 1)
"${cfg[@]}"
xmake build -r pacend
cp -a "$bin/pacend" "$bin/nginx" "$work/"
"${cfg[@]}" --pgo_generate="$work/raw"
xmake build -r pacend
train=("${common[@]}" --pacend "$bin/pacend" --only pacend --sizes 4 64 256 --rounds 1 --seconds 1)
"${train[@]}" --h1
"${train[@]}"
llvm-profdata merge "$work"/raw/*.profraw -o "$work/trained.profdata"
"${cfg[@]}" --pgo_use="$work/trained.profdata"
xmake build -r pacend
bench=("${common[@]}" --pacend "$bin/nginx" --before "$work/nginx"
       --lite-nginx /tmp/lite/build/apps/lite_nginx --only before pacend lite --rounds 3)
"${bench[@]}" --seconds 2 --h1 --sizes 1 256 1024 4096
"${bench[@]}" --seconds 2 --sizes 1 1024 4096
"${bench[@]}" --seconds 5 --sizes 1
# 另测两条连接方向上代理进程组实际写入的字节数，需要 Linux perf 访问系统调用事件。
"${bench[@]}" --sizes 1 1024 --write-sizes "$work/writes"
```

`--write-sizes` 仅对 h2load 可用，独立发出 256 个串行请求。按 `sendto`、`sendmsg`、`write` 和 `writev` 的成功返回长度分组，包含协议头、建连、上游请求和下游响应，不保存响应内容。与 `--perf-dir` 的入口计数分开测量，因此总数可有少量偏差。复现后如需恢复常规构建，使用不含 PGO 参数的 `xmake f -c` 重新配置，再完整重编。

### 日志标记

- `before` 是默认 PACEND，`lite` 是 lite-nginx。`pgo-*` 的 `pacend` 是 PGO 版，`training-*` 仅列训练流量，不参与比较。重新通过项目选项生成的三份 PACEND 与实测各自对应的文件逐字节一致。
- `thin-*` 仅在 Linux 开启与 macOS release 相同的 PACE 和应用 LTO，Clang 使用 ThinLTO。`thin-repeat-h2` 为独立的第二组 TLS 数据，按实际协议记录。
- `frames-h2` 为扣除帧头预算的实验，`aligned-h2` 为调整读取窗口的实验，`relay-h1` 为分段转发及缓冲复用实验。`ptr-h2` 的 `before` 用复用原型，`pacend` 在此基础上改用指针区间。
- 系统调用表的 `wireperf`、`alignedperf`、`reuseperf` 分别对应以上组帧、读取窗口、分段转发实验。写入分布表的 `pacend` 在 H2 下是读取窗口实验，在 H1 下是分段转发实验。
