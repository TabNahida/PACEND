# PACEND 与 lite-nginx 的 ARM64 复测

对比 [PACE #88](https://github.com/TabNahida/PACE/issues/88) 后的 HTTP/2 发送路径。两组 PACEND 使用相同的本地 0.2.0 源码、编译选项和配置。基线链接 PACE `a83b54a4`，已经包含 h2c 读空探测限制和网关缓冲区复用。新版链接本轮 PACE 工作树，两个程序的版本输出都仍是 1.3.9。

[逐轮数据和二进制校验值](pace-tls-arm64-rounds.txt) · [上一次 1.3.9 复测](pace-1.3.9.md)

## 同机轮换结果

三方都关闭 `proxy_buffering`。表中分别取吞吐量（req/s）和 P99（ms）的中位数。变化以本次基线为分母，最后一列以 lite-nginx 为分母。闭环压测的请求速率随代理性能变化。

| 协议与响应 | 基线 | 新版 | 吞吐变化 | lite-nginx | 新版吞吐相对 lite |
| --- | ---: | ---: | ---: | ---: | ---: |
| TLS，1 KiB | 425,217.7 / 2.038 | 425,488.7 / 2.055 | +0.1% | 456,542 / 1.956 | −6.8% |
| TLS，1 MiB | 8,844.7 / 20.455 | 9,231 / 18.836 | +4.4% | 9,797.3 / 22.075 | −5.8% |
| TLS，4 MiB | 2,202.3 / 39.045 | 2,306.7 / 39.222 | +4.7% | 2,157.7 / 47.970 | +6.9% |
| h2c，1 KiB | 447,754 / 2.464 | 444,690.5 / 2.438 | −0.7% | 477,233 / 2.101 | −6.8% |
| h2c，1 MiB | 16,963 / 14.997 | 16,991.5 / 14.329 | +0.2% | 17,605.5 / 14.649 | −3.5% |

1 MiB TLS 的吞吐比基线增加 4.4%，P99 下降 7.9%。新版相对 lite-nginx 的吞吐差距从 9.7% 缩小到 5.8%。4 MiB TLS 吞吐领先 lite-nginx 6.9%，相对基线的 P99 增加 0.177 ms。1 KiB TLS 几乎没有变化，这条优化只面向大块 DATA。明文两项的基线差异均小于 1%。

1 MiB TLS 单独测 4 秒，代理进程组每请求 CPU 时间依次为 388.61、362.42、350.28 µs。新版较基线减少 6.7%，仍比 lite-nginx 多 3.5%。三组负载期间 PSS 中位数依次为 54.93、54.93、13.02 MiB，PACEND 的内存占用仍明显更高。

逐轮文件中 `full`、`clear`、`cpu` 是上述正式结果。较早的 `ab1` 和 `mem1` 来自加入写协程重建保护前的试验版本。该次 2 秒短测中三方都出现过吞吐骤降，4 MiB 基线一轮只有 107.5 req/s，因此保留数据供排查，未与正式结果合并。正式复测在编译和回归结束后独立运行。短测只代表本机回环环境。

TLS 使用原版 lite-nginx。h2c 只作明文诊断，按此前的方法仅在 `apps/lite_nginx/src/runtime/ServerLauncher.cpp` 加入 `options.allow_http1 = listener.tls;`，使明文端口接受 HTTP/2 prior knowledge。

## 发送路径

对流式响应里的大块 DATA，已经挂起待命的写协程可以在当前事件循环内恢复。只有 TLS 能在第一次挂起前封装整个 64 KiB 写入预算时，才允许借用上游缓冲。发送挂起后保留的是已封装的记录。未装入当前批次的尾部在交还缓冲前复制。新建写协程、较小的协商记录限制和 TLS 1.2 仍使用自有数据。CONNECT 和 PACEND 默认配置保持原样。

## 环境与复现

重新创建的 Lima Debian 13 ARM64，Linux 6.12.115，8 vCPU、8 GiB。客户端、代理和源站共享虚拟机 CPU，IPv4 回环，未绑核。xmake 3.1.2、Clang 22.1.8、LLD、静态 libc++、OpenSSL 3.5.7、mimalloc 3.7.2、LuaJIT，Release 构建，关闭 PGO 和 LTO。[lite-nginx 和公共源站](https://github.com/fiber-net-gateway/fiber-gateway-cpp/tree/609788856a902aabda1f510707fbd7569eedacd5) 使用 CMake 4.2.3、Clang 22、静态 libc++ 和 BoringSSL，关闭 LTO。

[压测脚本](proxy.py) 使用固定上游 Host、HTTP/1.1 上游池 256、空闲超时 60 秒，关闭日志和缓存。代理和源站各 4 worker，h2load 1.69.0 使用 4 线程。1 KiB、1 MiB、4 MiB 分别为 32 × 8、16 × 8、16 × 4 个连接和流。每组预热 1 秒，轮换顺序测 3 轮。脚本在压测前校验协议、状态码和完整响应，压测中校验成功数、状态码和字节数。CPU 和内存独立取样。

分别在两份临时 PACE 源码目录运行以下命令。PACEND 指向本项目，GLAZE_INCLUDE 指向 Glaze v9.1.0 的 include 目录。这种构建方式保留 PACEND 正式包的版本约束，只在临时目录中将其链接到待测 PACE。

```bash
mkdir -p adapter/xmake
cp -R "$PACEND/src" adapter/
cp "$PACEND/xmake/compat.lua" adapter/xmake/
ln -s "$GLAZE_INCLUDE" include-glaze
cat >>xmake.lua <<'LUA'

add_requires("pcre2", "zlib", "luajit")
add_requires("mimalloc v3.7.2", {system = false, configs = {override = true, shared = false}})
target("pacend")
    set_kind("binary")
    add_files("adapter/src/*.cpp")
    add_deps("pace_http1")
    add_includedirs("include-glaze")
    add_defines('PACEND_VERSION="0.2.0"', "PACEND_LUA")
    add_packages("pcre2", "zlib", "luajit", "mimalloc")
    add_ldflags("-Wl,-u,mi_malloc", {force = true})
    set_optimize("fastest")
target_end()
includes("adapter/xmake/compat.lua")
LUA
xmake f -c -m release -y --cxxstandard=cxx23 --toolchain=clang --runtimes=c++_static \
  --http1=y --http2=y --http3=y --quic=y --tls=y --dns=y --websocket=n --examples=n --benchmarks=n
xmake build -j8 pacend
```

BEFORE 和 AFTER 指向对应产物目录中的 nginx 软链接，LITE 和 LITE_H2C 区分上面的两个对照程序。ORIGIN 指向 http_benchmark_backend。

```bash
bench=(python3 "$PACEND/benchmarks/proxy.py" --pacend "$AFTER" --before "$BEFORE"
       --lite-nginx "$LITE" --origin "$ORIGIN" --h2load "$H2LOAD"
       --article --profile article --workers 4 --origin-workers 4
       --only before pacend lite --warmup 1 --rounds 3)
"${bench[@]}" --sizes 1024 1 4096 --seconds 3
"${bench[@]}" --sizes 1024 1 --seconds 2 --h2c --lite-nginx "$LITE_H2C"
"${bench[@]}" --sizes 1024 --memory --seconds 4
```
