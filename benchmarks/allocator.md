# Linux 分配器与流式转发实验

同一台临时 Lima 实例，PACEND 使用 [PACE 1.3.5](https://github.com/TabNahida/PACE/tree/v1.3.5) 的固定 Host 反向代理。默认 Linux release 构建改为静态链接 mimalloc 3.7.2。保留原有 PACE 配置、协议、响应上限和错误处理。原型只用于定位差距。[逐轮数据与独立采样](allocator-rounds.txt)。

## 正式构建

每格为 **req/s 和 p99 毫秒**，对两项分别取四轮中位数。吞吐变化相对于同组系统分配器。最后一列为新版吞吐除以 lite-nginx 吞吐后减一。

| 下游 | 响应 | 系统分配器 | mimalloc | 变化 | OpenResty | lite-nginx | 相对 lite |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| HTTP/1.1 明文 | 1 KiB | 474,283 / 2.633 | 475,811 / 2.613 | +0.3% | 483,451 / 2.637 | 391,668 / 2.598 | +21.5% |
| HTTP/1.1 明文 | 1 MiB | 10,177 / 17.989 | 14,816 / 12.887 | +45.6% | 8,019 / 82.950 | 21,097 / 13.653 | −29.8% |
| HTTP/2 + TLS | 1 KiB | 397,908 / 2.080 | 414,411 / 2.066 | +4.1% | 368,200 / 2.055 | 443,138 / 1.885 | −6.5% |
| HTTP/2 + TLS | 1 MiB | 7,791 / 22.826 | 8,020 / 21.165 | +2.9% | 3,447 / 204.457 | 9,896 / 21.983 | −19.0% |

1 MiB 明文四轮均明显提速，和 lite-nginx 的吞吐差距从 51.8% 降至 29.8%。其余三项新旧吞吐范围有重叠。闭环满载下各程序承受的实际请求速率不同，p99 不能直接当作同一到达速率下的延迟。

## 时间和内存花在哪里

[PACE 读定长响应体](https://github.com/TabNahida/PACE/blob/v1.3.5/src/http1/http1.cpp#L1310-L1386)会随读取进度扩容。普通明文 GET 走这条路径时，即使配置为 `proxy_buffering off`，仍要收完整个响应体再转发。[lite-nginx](https://github.com/fiber-net-gateway/fiber-gateway-cpp/blob/609788856a902aabda1f510707fbd7569eedacd5/apps/lite_nginx/src/proxy/ProxyHandler.cpp#L408-L463) 先发带长度的响应头，再用有容量限制的管道传输响应体。[独立 PACE 对照](pace-1.3.5.md#与独立-pace-135-对照)里，去掉 PACEND 配置层后的吞吐差异不到 2%。

用 1 MiB 响应单独跑 5 秒。通过 `/proc/PID/smaps_rollup` 每约 100 毫秒汇总代理进程组的 PSS，包含按比例分摊的共享页。每请求次缺页和 CPU 时间来自同组 `/proc/PID/stat` 的增量，除以完成请求数。只计代理进程，未计内核套接字缓冲、压测端和源站。每项仅一次采样，最大值取样本最大值。

| 协议与构建 | 负载中位 MiB | 采样最大 MiB | 空闲 3 秒 MiB | 次缺页/请求 | CPU µs/请求 |
| --- | ---: | ---: | ---: | ---: | ---: |
| H1 系统分配器 | 100.14 | 131.47 | 19.91 | 168.705 | 412.36 |
| H1 mimalloc | 167.49 | 167.49 | 154.98 | 0.023 | 254.11 |
| H1 流式原型，系统分配器 | 17.33 | 17.64 | 15.53 | 0.285 | 201.37 |
| H1 lite-nginx | 7.97 | 8.32 | 7.92 | 0.212 | 175.15 |
| H2 系统分配器 | 28.16 | 29.19 | 24.96 | 2.417 | 439.06 |
| H2 mimalloc | 57.00 | 57.02 | 56.97 | 0.016 | 431.14 |
| H2 lite-nginx | 12.75 | 14.17 | 11.32 | 29.046 | 354.39 |

明文大包分配和回收内存的代价很高。只换分配器就减少了次缺页，降低了每请求 CPU 时间，同时增加了进程保留的内存。空闲 3 秒的快照无法推断长期驻留量。内存受限的部署应按实际并发和响应尺寸测量，必要时用 `--mimalloc=n`。

作为交叉验证，还用同一组 PACEND 目标文件分别链接了 Debian 动态库。1 MiB 明文三轮中位吞吐在 mimalloc 3.0.1 组从 9,658 到 15,982，在 jemalloc 5.3.0 组从 10,028 到 15,069。两组基线独立。动态 mimalloc 的 HTTP/2 大包从 7,626 到 7,573，未见同等收益。

## 其他尺寸和协议

- **HTTP/1.1**。另用三轮、每轮 2 秒在 256 KiB 和 4 MiB 上复测。256 KiB 时从 61,362 提到 83,675 req/s，同组 lite-nginx 为 82,578，三轮结果接近。4 MiB 时从 2,311 提到 2,526 req/s，同组 lite-nginx 为 3,732，仍低 32.3%。仅靠分配器无法消除整包驻留和扩容拷贝。
- **HTTP/2**。PACE 已支持借用响应片段，但 [流式 DATA 仍进入帧队列](https://github.com/TabNahida/PACE/blob/v1.3.5/src/http2/native.hpp#L1845-L1860)，[TLS 编码](https://github.com/TabNahida/PACE/blob/v1.3.5/src/tls/record.cpp#L253-L286) 也会写入记录缓冲区。大包的 CPU 时间仍比 lite-nginx 高约 22%。为区分加密库的影响，在另一个构建目录仅将 PACE 的 `crypto` 改为 `aws-lc`，同样静态链接 mimalloc。三轮对比下，OpenSSL 3.5.7 换为 AWS-LC 5.12.0 后，1 KiB 从 411,264 到 409,800 req/s，1 MiB 从 8,262 到 8,535 req/s，同组 lite-nginx 为 9,799。更换后端解释不了大部分差距，现有测量也无法把剩余开销全部归因于帧排队或拷贝。保留默认 OpenSSL。

## 只在临时实例测试的 PACE 原型

在 [PACE #78](https://github.com/TabNahida/PACE/issues/78) 记录了做法和语义限制。基于 1.3.5，在解析并检查响应长度后，仅让直连明文 GET 的定长 200 响应在达到 128 KiB 时走分段转发，沿用 PACE 的读取游标、响应头和写入逻辑，等客户端写入完成再读下一块。这个阈值仅为验证假设。

| HTTP/1.1 | 未修改 PACE | 流式原型 | lite-nginx |
| --- | ---: | ---: | ---: |
| 1 KiB | 461,753 / 3.556 | 458,486 / 3.980 | 365,053 / 4.351 |
| 1 MiB | 9,041 / 19.808 | 20,000 / 14.443 | 21,546 / 13.498 |

两份 PACEND 均使用系统分配器，复用相同的应用目标文件。三轮独立对照中，1 MiB 吞吐距 lite-nginx 约 7.2%。1 KiB 的吞吐下降 0.7%，p99 升高。不能将这组收益与分配器的收益相加。

验证覆盖阈值上下各 1 字节、二进制正文、HEAD、分块、复用、超限、源站暂停和中途截断。原型能在源站发完前把首块交给客户端。但如果源站中途断开，已写出 200 后只能终止连接，正式版能在写出前改发 502。慢客户端、超时、取消和上游健康统计仍需验证。原型没有进入 PACEND 构建。

## 复现

临时 Lima Debian 13 arm64，8 vCPU、8 GiB，Linux 6.12.115、glibc 2.41、4 KiB 页，Clang 22、静态 libc++、xmake 3.1.2。沿用[上次复测的对照版本、并发数和 TLS 参数](pace-1.3.5.md#环境与复现)。IPv4 回环，代理和源站各 4 worker，h2load 1.69.0 使用 4 线程。256 KiB 明文用 128 连接，4 MiB 用 64 连接。关闭缓存、访问日志和配置层的请求及响应缓冲。逐轮轮换代理顺序，逐个校验响应体样本、协议、成功数、超时及字节数。

在 Linux 上准备[对照程序](linux.md#复现)，以下为 Bash 命令。已确认 `--mimalloc=n` 重新构建的程序与改前留存的二进制完全一致。

```bash
set -e
bin="$PWD/build/linux/arm64/release"
baseline=$(mktemp -d)
for allocator in n y; do
    xmake f -c -y -m release --nginx_compat=y --toolchain=clang --runtimes=c++_static --mimalloc="$allocator"
    xmake build -r pacend
    nm -D "$bin/pacend" | grep -E ' (malloc|free)(@|$)'
    if [[ $allocator == n ]]; then cp -a "$bin/pacend" "$bin/nginx" "$baseline/"; fi
done
ulimit -n 8192
bench=(python3 -B benchmarks/proxy.py --pacend "$bin/nginx" --before "$baseline/nginx"
       --nginx /tmp/openresty/nginx/sbin/nginx --lite-nginx /tmp/lite/build/apps/lite_nginx
       --origin /tmp/lite/build/example/http_benchmark_backend --h2load /tmp/deps/h2/src/h2load
       --article --profile article --workers 4 --origin-workers 4 --warmup 1)
for protocol in h1 h2; do
    flags=()
    if [[ $protocol == h1 ]]; then flags+=(--h1); fi
    "${bench[@]}" "${flags[@]}" --rounds 4 --seconds 3 --sizes 1 1024
    "${bench[@]}" "${flags[@]}" --memory --seconds 5 --sizes 1024 --only before pacend lite
done
"${bench[@]}" --h1 --rounds 3 --seconds 2 --sizes 256 4096 --only before pacend lite
```

[记录](allocator-rounds.txt)中 `nginx` 是 OpenResty 1.31.9.1，`lite` 是 lite-nginx 60978885。`final-*`、`more-h1`、`mem-h1`、`mem-h2` 和内存复测 `steady-h1` 中，`before` 是系统分配器，`pacend` 是静态 mimalloc。`mi-*` 和 `je-h1` 的 `pacend` 分别动态链接 mimalloc 和 jemalloc。`flow-check` 和 `mem-relay` 的 `pacend` 为隔离的流式原型。`aws-h2` 中 `before` 使用 OpenSSL，`pacend` 使用 AWS-LC。
