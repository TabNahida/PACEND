# PACE 1.3.5 升级复测

本页两版均使用系统分配器。后续 Linux release 默认构建的对照见[分配器与流式转发实验](allocator.md)。

比较同一台 Lima 虚拟机里的两份 PACEND，分别是本次修改前保留的 1.3.4 构建，以及切换到 1.3.5 并接入固定 Host 接口的构建。两份都使用正式发布的 PACE。测试对应[之前定位差距的场景](profile.md)，见[逐轮记录](pace-1.3.5-rounds.txt)和[系统调用统计](pace-1.3.5-perf.csv)。

## 固定上游 Host

客户端发来的 Host 与配置中的 `benchmark-backend` 不同，必须实际改写。每格为 **请求数/秒和 p99 毫秒**，两项分别取四轮中位数。变化列比较同一行 PACEND 新旧两版的吞吐。

| 下游 | 响应 | PACEND + 1.3.4 | PACEND + 1.3.5 | 变化 | OpenResty | lite-nginx |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| HTTP/1.1 明文 | 1 KiB | 376,665 / 2.669 | 436,509 / 2.753 | +15.9% | 456,483 / 2.924 | 359,079 / 2.831 |
| HTTP/1.1 明文 | 1 MiB | 8,278 / 20.887 | 9,966 / 17.982 | +20.4% | 7,245 / 97.412 | 20,110 / 14.432 |
| HTTP/2 + TLS | 1 KiB | 355,364 / 1.931 | 366,558 / 2.179 | +3.2% | 350,888 / 1.957 | 419,304 / 2.197 |
| HTTP/2 + TLS | 1 MiB | 6,254 / 25.484 | 6,908 / 25.318 | +10.4% | 4,191 / 165.259 | 8,754 / 26.402 |

- HTTP/1.1 小包与 OpenResty 的差距从 17.5% 缩小到 **4.4%**，比 lite-nginx 高 21.6%。大包吞吐仍比 lite-nginx 低 50.4%。
- HTTP/2 两档吞吐分别比 lite-nginx 低 12.6% 和 21.1%。1 KiB 的提升较小，四轮中两版吞吐范围有重叠。两种协议的小包 p99 都有所上升。
- 这组对比包含依赖升级和 PACEND 的固定 Host 适配，无法直接拆分两项收益。未给 PACE 打补丁，也未切换到其他 nginx 可执行文件处理请求。

## 改动与验证

[PACE 1.3.5](https://github.com/TabNahida/PACE/blob/v1.3.5/CHANGELOG.md) 合入了三项相关修改。各项的系统调用数字来自单独的串行测量，`perf stat` 覆盖代理进程组，h2load 使用一个线程、一个连接、一个流发送 256 个请求。计数包含两段连接、建连及未读到数据的调用。

1. [固定 Host](https://github.com/TabNahida/PACE/issues/77)。[PACEND 的配置处理](../src/config.cpp) 将单一字面量 Host 传入 `reverse_proxy_options::upstream_authority`。保留 PACE 原生无请求体 GET 路径，无需在每个请求上比较、删除、重新添加该字段。动态表达式继续走原有处理。测试覆盖显式端口和大小写、子配置覆盖、缓存按客户端 Host 分区、转发原始 Host 和 HTTPS 上游证书身份。
2. [HTTP/1.1 大响应](https://github.com/TabNahida/PACE/issues/75)。定长大响应直接读入目标缓冲区，并根据已读进度预留空间。1 MiB 的 `recvfrom` 从 33,540 次降到 5,122 次，约从每请求 131 次降到 20 次。1.3.5 仍可能先收完响应体再写出。上次[临时流式原型](profile.md#http11-大响应)的 19,194 req/s 不代表此次正式版可达到的吞吐。
3. [HTTP/2 TLS 合批](https://github.com/TabNahida/PACE/issues/76)。流式响应可以借用最多 64 KiB 的输出片段，减少交接和拷贝，HTTP/2 帧大小及流控规则保持不变。1 MiB 的 `sendto` 从 17,157 次降到 8,965 次，`epoll_pwait` 从 17,896 次降到 9,728 次。两版 `recvfrom` 都是 5,126 次。

## 与独立 PACE 1.3.5 对照

[独立程序](pace_proxy.cpp) 用 `app.proxy` 和同一个固定上游 Host，不加载 PACEND 的配置、路由和过滤器。此组只轮换两个程序，需在组内比较。

| 下游 | 响应 | PACEND | 独立 PACE |
| --- | ---: | ---: | ---: |
| HTTP/1.1 明文 | 1 KiB | 449,405 / 2.858 | 448,997 / 3.380 |
| HTTP/1.1 明文 | 1 MiB | 9,427 / 18.988 | 9,483 / 18.948 |
| HTTP/2 + TLS | 1 KiB | 350,961 / 2.704 | 357,235 / 2.983 |
| HTTP/2 + TLS | 1 MiB | 7,179 / 23.654 | 7,049 / 23.266 |

四项吞吐中位数相差均不到 2%。本次固定 Host 的简单反代中，PACEND 和直接使用 PACE 的表现接近。这一结论不覆盖带 Lua、缓存、访问日志或复杂重写的站点。

## 环境与复现

- Apple M6 宿主机，临时 Lima Debian 13 arm64，Linux 6.12.115，8 vCPU、8 GiB。全部进程共享 CPU，使用 IPv4 回环，未绑核。
- xmake 3.1.2、Clang 22.1.8、静态 libc++ 22、LLD、C++23 Release，开启 nginx 兼容模式。新旧两版来自 [TabNahida/repo-xmake](https://github.com/TabNahida/repo-xmake/commit/5e9c7156b0b5874090a1e2645c0317ad347c0703)，使用 OpenSSL 3.5.7。OpenResty 1.31.9.1 使用系统 OpenSSL 3.5.10。lite-nginx 与源站取自 [60978885](https://github.com/fiber-net-gateway/fiber-gateway-cpp/tree/609788856a902aabda1f510707fbd7569eedacd5)，CMake Release、Clang 22、libc++、BoringSSL，关闭 LTO。
- 代理和公共源站 `http_benchmark_backend` 各 4 worker。HTTP/1.1 上游连接池大小 256，空闲时间 60 秒。配置关闭缓存、访问日志、代理请求和响应缓冲。源站提供定长 1 KiB 和 1 MiB 响应。
- h2load 1.69.0 使用 4 个线程。HTTP/1.1 明文分别使用 256 和 128 个连接，每连接一个请求。HTTP/2 使用 TLS 1.3、TLS_AES_128_GCM_SHA256，分别为 32 和 16 个连接，每连接 8 流。
- 每个程序在每个尺寸先预热 1 秒，主表每轮 3 秒，独立 PACE 对照每轮 2 秒。逐轮轮换顺序，检查协议、完整响应体样本、成功数、超时和接收字节数。p99 来自闭环满载测试，单次短测会受调度波动影响。

保留改动前版本的 `pacend` 可执行文件与 `nginx` 软链接到 `/tmp/base`，在 Linux 准备[基线所用的对照程序](linux.md#复现)。以下命令使用 Bash，路径可按实际安装调整。

```bash
xmake f -c -y -m release --nginx_compat=y --toolchain=clang --runtimes=c++_static --mimalloc=n
xmake build -r pacend
xmake build -r pace_proxy
bin="$PWD/build/linux/arm64/release"
ulimit -n 8192
bench=(python3 -B benchmarks/proxy.py --pacend "$bin/nginx" --before /tmp/base/nginx
       --nginx /tmp/openresty/nginx/sbin/nginx --lite-nginx /tmp/lite/build/apps/lite_nginx
       --origin /tmp/lite/build/example/http_benchmark_backend --h2load /tmp/deps/h2/src/h2load
       --article --profile article --workers 4 --origin-workers 4 --rounds 4 --warmup 1 --sizes 1 1024)
for protocol in h1 h2; do
    flags=()
    if [[ $protocol == h1 ]]; then flags+=(--h1); fi
    "${bench[@]}" "${flags[@]}" --seconds 3
    "${bench[@]}" "${flags[@]}" --seconds 2 --pace "$bin/pace_proxy" --only pacend pace
    # Linux perf 需有访问代理进程和系统调用跟踪点的权限。
    "${bench[@]}" "${flags[@]}" --pace "$bin/pace_proxy" --only before pacend pace --perf-dir /tmp/upgrade-stat
done
```

日志中 `before` 是旧版 PACEND，`pacend` 是新版，`nginx` 是 OpenResty，`lite` 是 lite-nginx，`pace` 是独立 1.3.5 程序。两组吞吐与性能采样分开执行。
