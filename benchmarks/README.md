# PACEND 反向代理压测

[原 paced 网关迁移对照](gateway_profiles/README.md)覆盖小响应、大响应中继和 JSONL 日志开关。

[Linux h2c 多 worker 复测](h2c-workers.md) 对比每个 worker 的连接数、CPU 等待时间、源站和客户端的资源分配，以及小响应的写入次数。各组关闭 PGO 和 LTO。

Linux 下用 `--worker-stats 新文件.jsonl` 保存各计时轮次的线程数据。脚本读取代理和源站进程组中每个线程的 `/proc` 调度统计，记录 CPU 时间、排队时间、调度次数、可用时的迁核次数及客户端 CPU 秒数。包含 master、信号线程和接收连接的线程。按 `role` 区分代理和源站，按 CPU 时间识别忙线程。预热不计入，已有文件不会被覆盖。该选项与 perf 和内存采样分开运行。

`--readiness` 在内核提供相应跟踪点时也记录 `epoll_wait`、`epoll_pwait`、`epoll_pwait2`、`sendmsg` 和 `sendto` 的调用次数。字段缺失表示无法采集。使用 `--write-sizes` 单独采集成功写入的长度分布。

[PACE d750cb63 的 Linux h2c 复测](h2c-d750cb63.md) 比较 PACE 1.4.0、固定 Git 提交和 lite-nginx，附单 worker 与 4 worker 吞吐、连接检查及 epoll_ctl 计数和耗时。

[PACE 1.4.0 与 lite-nginx 的同条件复测](h2c-no-pgo-1.4.0.md) 两边都关闭 PGO 和 LTO，分开测量连接复用检查、读事件唤醒及流并发的影响。

[Linux x86_64 上的 PGO 实验](h2c-linux-1.4.0.md) 对比 PACEND 两种构建，附 PGO + ThinLTO 训练步骤、响应缓冲对照及 CPU 计数。该实验的 lite-nginx 未开启 PGO 或 LTO。

[PACE 1.4.0 升级与单 worker 分析](pace-1.4.0.md) 分开列出本机版本对照和上一次 x86_64 单核测试的 CPU 成本。Linux 可用 `--affinity 3 4-7 0-2` 分别指定代理、源站和客户端的 CPU。

[专用 x86_64 测试机的 1 KiB h2c 对照](h2c-small-x86-1.3.11.md) 单列 PACEND、独立 PACE、lite-nginx 的吞吐、P99 和每请求 CPU。

[1 KiB h2c 读等待分析](h2c-small-1.3.11.md) 对比 PACEND、独立 PACE 和 lite-nginx，分开测量响应缓冲、预期唤醒和并发流数的影响。`--readiness` 新增的 `peek` 列统计带 `MSG_PEEK` 的 recvfrom 调用。它和读空次数分别采自系统调用的入口和出口，无法逐次对应。

[1 GiB Lima 上的 lite-nginx 对照](lite-1.3.11.md) 比较 PACE 1.3.11 正式包和 #92 的 128 KiB 写入实验，附逐轮吞吐、P99、内核计数与宿主机争用记录。

[PACE 1.3.11 配对复测](pace-1.3.11.md) 在 1 GiB 的 Lima 中对照独立 PACE、PACEND 两个入口和不同的 TCP 内存水位。

[1 MiB TLS 写入与客户端开销](tls-batching-1.3.10.md) 对照正式包、独立 PACE 和 lite-nginx，记录客户端预读与 64、96、128 KiB 写入实验。

[PACE 1.3.10 ARM64 对照](pace-1.3.10-arm64.md) 比较 1.3.9、新版和 lite-nginx，含 LuaJIT 的内存分项和 h2c 读空计数。

[ARM64 HTTP/2 调度与上游窗口](pace-scheduling-arm64.md) 对比单流、多流与 lite-nginx，含协程帧、容器节点和 mimalloc 采样。

[ARM64 大响应与窗口复用](pace-reuse-arm64.md) 对比回退前、上轮、本轮和 lite-nginx，含 TLS 与 h2c、内存分项和逐轮校验。通过 `--baseline` 可再加入一份 PACEND 基线。

[ARM64 小响应与内存分析](pace-small-arm64.md) 对比 1 KiB 吞吐和 P99。使用 `--memory` 可同时查看匿名 PSS、文件映射 PSS 和透明大页 RSS。

[ARM64 TLS 发送路径复测](pace-tls-arm64.md) 对比 PACE `a83b54a4`、本地优化版和 lite-nginx，附带 h2c 对照、CPU 时间和内存用量。

[PACE 1.3.9 升级复测](pace-1.3.9.md) 复核 Linux 上的 HTTP/2 响应转发。使用 `--readiness DIR --perf-requests 8192` 按压测并发统计 epoll_ctl 的新增、删除、修改和 recvfrom 读空次数。省略 `--perf-requests` 时使用 256 个串行请求。需要 h2load、Linux perf 和相应的系统调用 tracepoint 权限。

[PACE 1.3.8 升级复测](pace-1.3.8.md) 使用相同 PACEND 源码对比 1.3.7、1.3.8 和 lite-nginx，分别测量 HTTP/2 TLS、h2c、多流写入以及每请求 CPU 时间。

[HTTP/2 多流转发复测](http2-1.3.7.md) 分开测量 TLS 与 h2c。搭配 `--perf-dir` 或 `--write-sizes` 传入 `--perf-requests N`，可保留实际并发并固定请求总数。省略时沿用 256 个串行请求。使用 `--pacend-buffering` 只打开 pacend 组的响应缓冲，配合同一可执行文件的 `--before` 对照开关效果。

[PACE 1.3.7 升级复测](pace-1.3.7.md) 对比固定响应头和访问日志对分段转发的影响。使用 `--h1 --only before pacend` 时可分别或同时加 `--add-header` 和 `--access-log`。后者要求两个程序都使用 nginx 兼容入口。

[PACE 1.3.6 升级复测](pace-1.3.6.md) 比较了两个发布版本与 lite-nginx，并核对 HTTP/1.1 定长响应转发及 HTTP/2 的 TLS 写入长度。

[转发路径和编译优化复测](speed.md) 包含 Linux PGO 构建、HTTP/2 写入长度统计和独立的 PACE 转发实验。

[Linux 分配器与流式转发实验](allocator.md) 比较了 PACE 1.3.5 下的吞吐、延迟与内存。[PACE 升级复测](pace-1.3.5.md) 比较了两个正式版本、lite-nginx 和 OpenResty。此前的 [Linux 三方实测](linux.md) 和 [Linux 性能分析](profile.md) 使用 PACE 1.3.4。以下为较早的 macOS 结果。

## macOS 环境和方法

本机为 Apple M6、macOS 27.2.1 arm64。PACEND 使用 Apple Clang 21、C++23、Release、PACE 1.3.4。对照为 Nginx 1.28.0 的优化构建。客户端、两种代理与独立的 Nginx 静态文件源站均在同一台机器的 IPv4 回环地址上。代理各用 2 个 worker，源站 2 个 worker，关闭访问日志、代理缓存和请求与响应缓冲，HTTP/1.1 上游连接复用。未绑核，未设置 cgroup 限额。

[知乎原文](https://zhuanlan.zhihu.com/p/2112879269311427481)的对手是 [lite-nginx](https://github.com/fiber-net-gateway/fiber-gateway-cpp)。其事件后端依赖 Linux epoll。本机无法直接运行。下列比较只适用于本机 Nginx，对照组、操作系统、CPU、源站与[文章报告](https://github.com/fiber-net-gateway/fiber-gateway-cpp/blob/master/feature/openresty_benchmark_report_20261206.md)不同。不能根据两台机器的绝对 RPS 判断胜负。

[脚本](proxy.py) 为每个响应尺寸分别预热 2 秒，交替交换测试顺序。每轮测试前逐字节校验一个 200 响应，测试中检查客户端报告的失败、超时、状态码错误和接收字节总数。表内列出 3 轮的吞吐中位数及各轮 p99 的中位数。延迟是闭环满载值，不能代表固定速率的开环尾延迟。

## 独立兼容版的 1 KiB 小包

本轮用 wrk 4.2.0、4 个线程、64 条连接，通过 `nginx -> pacend` 启动。代理与另外 2 个 worker 的 Nginx 静态源站均在本机。每组先预热 2 秒，再轮换三个程序的先后顺序，每轮各跑 5 秒，取三轮中位数。`before` 是改动前留存的 0.1.0，使用 `-t` 确认请求由 PACEND 本身处理。新版测量使用开发中的 0.2.0 路由实现。没有启用代理缓存。

| 代理 worker | 请求配置 | 旧版 req/s | 新版 req/s | Nginx req/s | 旧版 p99 ms | 新版 p99 ms | Nginx p99 ms |
| ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | 普通透传 | 88,948 | 88,650 | 88,447 | 0.975 | 1.061 | 0.987 |
| 2 | 等值 URI | 87,602 | 87,403 | 87,976 | 0.998 | 1.025 | 1.001 |
| 2 | 等值 URI 和 Host | 88,838 | 89,627 | 87,084 | 1.080 | 0.946 | 1.085 |
| 1 | 普通透传 | 82,862 | 82,010 | 83,673 | 1.233 | 1.305 | 1.106 |
| 1 | 普通透传，1,024 个 location | 81,452 | 81,494 | 84,952 | 1.251 | 1.353 | 1.042 |
| 1 | 等值 URI 和 Host | 75,055 | 81,924 | 83,184 | 1.565 | 1.325 | 1.130 |

普通透传使用 `proxy_pass http://backend;`，等值 URI 使用 `proxy_pass http://backend/;`，Host 组另有 `proxy_set_header Host $host;`。Host 组固定客户端 Host 为 localhost，源站校验收到的值。多路由测试额外放置 1,023 条互不命中的字面前缀，每次仍请求根代理下的同一文件。

等值替换可以保留 PACE 的 HTTP/1.1 快速转发路径。单 worker 的 Host 组相对旧版吞吐增加 9.2%，p99 降低 15.3%。普通透传的吞吐变化在约 1% 以内，部分 p99 上升。尚无全面提升的证据。

### 直接用 PACE 对照

[最小 PACE 代理](pace_proxy.cpp) 仅调用 `app.proxy`，没有 PACEND 配置和路由代码。同一组 2 worker 普通透传中，独立 PACEND 0.2.0 为 85,463 req/s，PACE 1.3.4 为 87,111 req/s，Nginx 为 78,584 req/s。对应 p99 为 1.230、1.215、1.219 ms。PACEND 与 PACE 的中位数差约 1.9%，小于单轮波动。暂未定位到可复现的 PACE 性能缺陷。

```sh
bin="$PWD/build/macosx/arm64/release"
xmake build pace_proxy
python3 benchmarks/proxy.py --pacend "$bin/nginx" --nginx /path/to/nginx --wrk /path/to/wrk \
  --sizes 1 --pace "$bin/pace_proxy"
# 若有旧版，--before 指向其 nginx 软链接。--profile 可选 plain、uri 和 host。
python3 benchmarks/proxy.py --pacend "$bin/nginx" --nginx /path/to/nginx --wrk /path/to/wrk \
  --sizes 1 --before /path/to/old/nginx --workers 1 --profile host
```

`--locations 1024` 可复测多路由。`--before` 和 `--pace` 都可以省略。脚本额外显示子进程回收时记录的 CPU 时间，包含启动、预热与退出，仅作辅助参考。

同测 `before` 与 `pacend` 或 `pace_before` 与 `pace` 时，`paired` 行显示每轮新旧吞吐比的中位数变化和胜出轮数。原有 `median` 行仍分别统计各程序的吞吐和 P99。建议让轮数为程序数的整数倍，再把 `--only` 的次序反转复测。Linux Release 下两个程序共用 mimalloc 初始化，独立程序直接调用 PACE 的 `app.proxy`。

## 早期 0.1.0 同机测量

HTTP/1.1 使用 wrk 4.2.0，4 线程、64 连接。直接启动每轮 5 秒，nginx 软链接启动每轮 3 秒。两组独立运行。脚本用 `-t` 确认软链接启动的是 PACEND。

| 入口 | GET | PACEND req/s | Nginx req/s | 比值 | PACEND p99 ms | Nginx p99 ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| pacend | 1 KiB | 88,068 | 86,586 | 1.02× | 1.119 | 1.042 |
| pacend | 64 KiB | 50,649 | 39,186 | 1.29× | 1.626 | 2.036 |
| pacend | 1 MiB | 5,184 | 3,734 | 1.39× | 15.931 | 22.084 |
| nginx 软链接 | 1 KiB | 80,297 | 84,016 | 0.96× | 1.166 | 1.277 |
| nginx 软链接 | 64 KiB | 32,100 | 23,840 | 1.35× | 3.549 | 3.600 |
| nginx 软链接 | 1 MiB | 2,463 | 2,022 | 1.22× | 103.004 | 107.749 |

软链接那组机器负载波动较大。以 1 MiB 为例，PACEND 单轮为 2,071–2,804 req/s，Nginx 为 1,217–2,302 req/s。两组之间的差距不能归因于软链接或主进程。小包的领先方向在两组间发生了变化。

HTTP/2 使用 h2load 1.69.0、4 线程、TLS 1.3，直接启动 PACEND，每轮 5 秒。第一组为 64 连接、每连接一个流。第二组按[原压测脚本](https://github.com/fiber-net-gateway/fiber-gateway-cpp/blob/master/scripts/benchmark/openresty/run_matrix.sh)的 GET 并发参数运行，每连接 8 个流并指定 TLS_AES_128_GCM_SHA256。第一组使用协商选择的 TLS 1.3 套件。

| 连接 × 流 | GET | PACEND req/s | Nginx req/s | 比值 | PACEND p99 ms | Nginx p99 ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 64 × 1 | 1 KiB | 69,855 | 77,932 | 0.90× | 1.359 | 1.467 |
| 64 × 1 | 64 KiB | 27,200 | 31,132 | 0.87× | 3.095 | 3.912 |
| 64 × 1 | 1 MiB | 2,587 | 2,511 | 1.03× | 29.186 | 44.927 |
| 32 × 8 | 1 KiB | 76,955 | 81,014 | 0.95× | 4.546 | 4.698 |
| 32 × 8 | 64 KiB | 33,722 | 32,530 | 1.04× | 10.673 | 14.455 |
| 16 × 8 | 1 MiB | 2,669 | 2,172 | 1.23× | 68.920 | 135.338 |

**未通过的场景**。另用 `h2load --h1` 按文章并发参数复测，1 MiB、128 连接、源站 sendfile 开启时出现大量 5xx，整组未计分。诊断复测中，PACEND 的一轮降到 19.6 req/s，随后 Nginx 对照代理报告 21,698 次 5xx，日志显示连接源站被拒绝。共享源站报出了 `accept() failed (9: Bad file descriptor)`。根因仍未确定。脚本现已增加每轮测量后的新连接源站检查。

关闭源站 sendfile 后，使用 nginx 软链接入口单独复测了相同的 HTTP/1.1 负载，每轮 5 秒，连续 3 轮通过。PACEND 中位数 2,546 req/s、p99 106.200 ms，Nginx 中位数 2,201 req/s、p99 178.498 ms。该结果只适用于关闭 sendfile 的源站。

HTTP/3 只验证了协议协商、直连和反代，未做吞吐与丢包测量。上述数据不涉及 Lua 脚本、上传、CPU 时间或峰值内存。

## 复现

需要 Python 3.9+、Nginx 和 wrk 或带 JSON 输出的 h2load。HTTP/2 模式还需要支持 HTTP/2 的 Nginx、curl 以及能运行 `openssl req -addext` 的命令行工具。在仓库根目录执行，按平台替换路径。这里需要单独的 Nginx 作为源站和对照，运行 PACEND 本身无需安装它。

```sh
bin="$PWD/build/macosx/arm64/release"
python3 benchmarks/proxy.py --pacend "$bin/pacend" --nginx /path/to/nginx --wrk /path/to/wrk
python3 benchmarks/proxy.py --pacend "$bin/nginx" --nginx /path/to/nginx --wrk /path/to/wrk --seconds 3
python3 benchmarks/proxy.py --pacend "$bin/pacend" --nginx /path/to/nginx --h2load /path/to/h2load --article
python3 benchmarks/proxy.py --pacend "$bin/pacend" --nginx /path/to/nginx --h2load /path/to/h2load --article --h1 --sizes 1024
python3 benchmarks/proxy.py --pacend "$bin/nginx" --nginx /path/to/nginx --h2load /path/to/h2load --article --h1 --sizes 1024 --sendfile off
```

在 Linux 上可额外传入 `--lite-nginx /path/to/lite_nginx` 添加第三个代理。`--origin` 切换为原项目的 http_benchmark_backend，`--profile article` 设置固定上游 Host 与连接池，`--article` 选择对应的 GET 并发参数。详见 [Linux 结果和复现命令](linux.md)。
