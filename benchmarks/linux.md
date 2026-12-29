# PACEND、lite-nginx 和 OpenResty 在同一台 Linux 虚拟机上的表现

后续在新建虚拟机上完成了[性能分析和优化前后对照](profile.md)，包括系统调用计数、CPU 采样、独立 PACE 实验和上游反馈。以下为首轮基线。

测试选取了[知乎文章](https://zhuanlan.zhihu.com/p/2112879269311427481)对应的[项目报告](https://github.com/fiber-net-gateway/fiber-gateway-cpp/blob/master/feature/openresty_benchmark_report_20261206.md)中的反向代理 GET 场景。完整的[各轮记录](linux-rounds.txt)中，`nginx` 指 OpenResty，`lite` 指 lite-nginx，`pace` 指直接使用 PACE 的最小程序。

## 相同源站的三方比较

每格为 **请求数/秒和 p99 毫秒**，分别取三轮的中位数。客户端使用 h2load 的闭环满载模式。这些延迟仅反映各自跑满时的表现。

| 下游协议 | GET 响应 | PACEND | lite-nginx | OpenResty |
| --- | ---: | ---: | ---: | ---: |
| HTTP/1.1 明文 | 64 B | 401,712 / 3.380 | 382,656 / 3.547 | 490,920 / 3.162 |
| HTTP/1.1 明文 | 1 KiB | 393,461 / 3.094 | 383,566 / 3.068 | 469,046 / 3.100 |
| HTTP/1.1 明文 | 64 KiB | 152,309 / 4.548 | 197,396 / 4.890 | 101,717 / 5.446 |
| HTTP/1.1 明文 | 1 MiB | 8,051 / 22.123 | 20,419 / 14.178 | 7,491 / 96.796 |
| HTTP/2 + TLS 1.3 | 64 B | 339,040 / 3.730 | 410,229 / 2.986 | 288,655 / 3.521 |
| HTTP/2 + TLS 1.3 | 1 KiB | 362,758 / 2.967 | 428,266 / 2.640 | 310,176 / 2.446 |
| HTTP/2 + TLS 1.3 | 64 KiB | 84,071 / 6.266 | 109,327 / 4.794 | 58,001 / 10.618 |
| HTTP/2 + TLS 1.3 | 1 MiB | 6,774 / 23.343 | 9,364 / 20.656 | 3,863 / 197.407 |

1 KiB 明文请求下，PACEND 吞吐比 lite-nginx 高 2.6%，比 OpenResty 低 16.1%。PACEND 和 lite-nginx 各轮的取值范围有重叠。1 MiB 明文是差距最大的一项，lite-nginx 吞吐约为 PACEND 的 2.54 倍。HTTP/2 的 1 MiB 请求下，PACEND 相对 OpenResty 的吞吐提升约 75%，p99 从 197 ms 降至 23 ms。1 KiB HTTP/2 的 p99 则比另两者高。

## PACEND 与 PACE 的差距

额外把三方代理换为 PACEND、[最小 PACE app.proxy](pace_proxy.cpp) 和 OpenResty，保留相同源站、HTTP/1.1 明文及同档并发。该组使用 `plain`，关闭固定 Host 改写，连接池设为 128，每轮 4 秒。组间多个参数不同，不能将两组数据之差全部归因于 Host 改写。

| GET 响应 | PACEND | 直接使用 PACE 1.3.4 | OpenResty |
| --- | ---: | ---: | ---: |
| 1 KiB | 473,022 / 2.551 | 472,254 / 2.790 | 483,254 / 2.540 |
| 1 MiB | 8,326 / 21.839 | 8,902 / 20.041 | 7,250 / 94.056 |

1 KiB 的差距约 0.16%，小于轮次波动。1 MiB 时 PACEND 比最小 PACE 程序低 6.5%。仅凭这两组数据无法确定是哪个组件造成了大包差距。进一步定位需要在相同转发策略下比较 CPU 采样、每次写入的字节数和缓冲区拷贝。

## 环境和范围

- Apple M6 宿主机，Lima 虚拟机为 Debian 13 arm64、Linux 6.12.115、8 vCPU、8 GiB 内存。代理、源站和客户端都走虚拟机内的 IPv4 回环地址，共享 CPU。未绑核或设 cgroup 限额。
- PACEND 0.2.0 使用 xmake 3.1.2、C++23、Clang 22、libc++ 22、LLD 和 TabNahida/repo-xmake 的 PACE 1.3.4，Release 兼容构建，入口为 `nginx -> pacend`。未启用 Lua 请求处理。
- lite-nginx 与唯一的公共源站 http_benchmark_backend 均取自[原报告使用的提交 60978885](https://github.com/fiber-net-gateway/fiber-gateway-cpp/tree/609788856a902aabda1f510707fbd7569eedacd5)，使用 Clang 22、libc++、CMake Release 和 BoringSSL。两款 C++ 代理均未开启 LTO。OpenResty 1.31.9.1 使用 Clang 22、-O2 和系统 OpenSSL 3.5.10。
- 每款代理各 4 个 worker，公共源站 4 个 worker，h2load 1.69.0 使用 4 线程。三方组固定上游 Host 为 benchmark-backend，HTTP/1.1 上游连接池 256、空闲 60 秒，关闭访问日志、代理缓存和响应缓冲。三款实现的连接池调度和超时机制有差异。
- 并发采用原项目[修订后的 GET 矩阵](https://github.com/fiber-net-gateway/fiber-gateway-cpp/blob/210856f459ca66f1d8c390e32c9c6cf303731367/scripts/benchmark/openresty/run_matrix.sh)。1 MiB 的 HTTP/1.1 为 128 连接，其他尺寸 256 连接。1 MiB 的 HTTP/2 为 16 连接，每连接 8 流，其他尺寸为 32 连接，每连接 8 流。HTTP/2 使用相同证书并指定 TLS_AES_128_GCM_SHA256。
- 每种尺寸每款代理先独立预热 2 秒，再轮换顺序各跑 3 轮，每轮 5 秒。逐轮抽查状态 200 和完整响应体，校验协议、h2load 已完成请求、错误、超时、非 2xx 与数据量，测后重新连接源站。计时结束时允许每个活动流有一个在途请求。CPU 汇总含启动、预热、退出和多种尺寸，仅供参考。
- 本次缩短了采样时间，未复现原报告的 WSL2 绑核环境。没有测上传、HTTP/1.1 over TLS、HTTP/3 吞吐、固定速率尾延迟或内存峰值。HTTP/3 单独做了功能测试。不同机器间的绝对吞吐不宜直接对比。

## 复现

在 Linux 上准备上述三个代理和公共源站。xmake 默认从 TabNahida/repo-xmake 取包。本次使用该仓库的本地副本和 Clang 22 静态 libc++，编译器驱动使用 `-fuse-ld=lld`。参考路径可按实际安装位置修改。

```bash
xmake f -c -y -m release --nginx_compat=y --toolchain=clang --runtimes=c++_static
xmake build pacend
xmake build pace_proxy
ulimit -n 8192
bin="$PWD/build/linux/arm64/release"
common=(python3 -B benchmarks/proxy.py --pacend "$bin/nginx"
        --nginx /tmp/openresty/nginx/sbin/nginx
        --origin /tmp/lite/build/example/http_benchmark_backend
        --h2load /tmp/deps/h2/src/h2load --workers 4 --origin-workers 4
        --warmup 2 --rounds 3 --article)
matrix=("${common[@]}" --profile article --lite-nginx /tmp/lite/build/apps/lite_nginx --seconds 5)
"${matrix[@]}" --h1 --sizes 1 64 1024
"${matrix[@]}" --sizes 1 64 1024
"${common[@]}" --profile plain --pace "$bin/pace_proxy" --h1 --seconds 4 --sizes 1 1024
"${matrix[@]}" --h1 --sizes 64b
"${matrix[@]}" --sizes 64b
```
