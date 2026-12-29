# PACE 1.4.0 与 lite-nginx 的单 worker 绑核对照

[逐轮吞吐、延迟与 CPU](h2c-linux-1.4.0-rounds.csv) · [系统调用和 CPU 计数](h2c-linux-1.4.0-counters.csv) · [版本背景](pace-1.4.0.md)

> 本文的优化版只给 PACEND 和 PACE 开启了 PGO 与 ThinLTO，适合评估 PACEND 的构建收益。比较两个服务器的常规 Release 性能，请看[双方均关闭 PGO 和 LTO 的新测试](h2c-no-pgo-1.4.0.md)。

**同一台 Linux 测试机、1 KiB h2c 反代、关闭响应缓冲，普通版比 lite-nginx 慢 2.86%，PGO + ThinLTO 版快 8.61%。** 两个数字汇总了各自所有与 lite 同场的单 worker 绑核轮次。只看三者同时参加的 12 轮，优化版比普通版快 8.88%，比 lite 快 6.40%。本次使用项目已有的编译选项，未改变默认构建或转发行为。

| 绑核对照，均关闭响应缓冲 | PACEND req/s | 同轮 lite req/s | 配对差 | 胜出 | 第 25 至 75 百分位 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 普通版，vCPU 3 | 36,256 | 36,755 | −1.57% | 4/15 | −6.65% 到 +1.09% |
| 普通版，vCPU 7 | 35,841 | 37,553 | −3.69% | 2/12 | −5.02% 到 −0.12% |
| 普通版，全部 | 36,128 | 36,959 | −2.86% | 6/27 | −6.34% 到 −0.11% |
| 优化版，vCPU 3 | 40,448 | 36,390 | +8.61% | 11/12 | +5.03% 到 +14.37% |
| 优化版，vCPU 7 | 40,402 | 37,413 | +8.45% | 9/12 | +0.19% 到 +13.16% |
| 优化版，全部 | 40,402 | 36,671 | +8.61% | 20/24 | +2.80% 到 +13.67% |

每轮分别计算 `PACEND req/s ÷ 同轮 lite req/s − 1`，再取中位数。绝对值为各列中位数。四分位数用包含端点的线性插值，反映轮间离散程度。普通版统计包含 `control`、`build` 和 `stock-buffer` 中的关闭缓冲样本，优化版包含 `build` 和 `pgo-buffer` 中的关闭缓冲样本。两组有 12 轮重合，不能用表中两行相减估计编译收益。

## 只换编译产物

`build` 组共 12 轮，两个 PACEND 均用 `nginx` 入口，配置相同，显式设置 `proxy_buffering off` 与 `proxy_request_buffering off`。PGO 训练与应用阶段都对 PACEND 和 PACE 开启 ThinLTO，因此只能报告组合收益。对手是未做 PGO 的 lite-nginx Release。以下数据不代表双方都做相同编译优化时的排名。

| 程序 | req/s | 相对 lite | 胜出 | P99 ms | 代理 CPU µs/请求 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 普通 Release | 36,690 | −1.70% | 2/12 | 7.920 | 27.392 |
| PGO + ThinLTO | 39,840 | +6.40% | 9/12 | 7.198 | 25.226 |
| lite-nginx | 36,946 | 基准 | — | 9.026 | 27.134 |

| 代理 vCPU | 优化版 / 普通版 | 优化版 / lite | 对 lite 胜出 | 对 lite 的两批中位数 |
| --- | ---: | ---: | ---: | ---: |
| 3 | +8.88% | +6.40% | 6/6 | +5.18%、+7.87% |
| 7 | +6.46% | +2.65% | 3/6 | +15.34%、−5.48% |

优化版对普通版的配对吞吐提升为 **8.88%**（9/12，四分位区间 +1.46% 到 +11.49%），每请求代理 CPU 减少 **2.223 µs**。其中用户态减少 1.237 µs，内核态减少 0.785 µs。分项中位数不能直接相加。vCPU 7 第二批优化版三轮都慢于普通版和 lite，重启进程和反转起始顺序同时发生，无法确定是哪一项造成变化。

不绑核的补充测试中，单 worker 普通版比 lite 慢 8.62%。4 worker 时普通版快 1.92%，优化版快 12.74%（145,603 对 129,154 req/s）。各只有 3 轮，不足以判断长期稳定性。

## 单 worker 的开销在哪里

- 汇总所有普通版关闭缓冲与 lite 同场的 27 轮，代理各占约 1.00 核。PACEND 每请求的代理 CPU 多 0.781 µs，其中用户态多 1.357 µs、内核态少 0.860 µs。客户端少 3.316 µs。代理独占一个 vCPU 时，客户端节省的 CPU 无法增加代理的处理能力。
- `control` 的 12 轮里，普通 PACEND 相对 lite 为 −5.59%，独立 PACE 为 −4.35%。PACEND 与独立 PACE 直接配对为 +1.51%（6/12，四分位区间 −0.96% 至 +4.79%）。单独在 vCPU 3 上 PACEND 快 5.31%，在 vCPU 7 上慢 1.02%。没有测到稳定的 nginx 兼容层损耗。6 秒、997 Hz 的 CPU 时钟采样中，一个 PACEND 路由选择函数占 0.12%，内联代码无法据此分摊。
- 本机未重跑 1.3.11。[旧机的 −6.58%](pace-1.4.0.md) 不能直接用来计算 1.4.0 的升级收益。

### 每请求 CPU 计数

另起进程绑 vCPU 3，预热 8,192 个请求，再用 `perf stat` 对代理进程组计数，每次 65,536 个请求，取 3 次中位数。各事件运行比例 100%，无 CPU 迁移。KVM 虚拟性能计数器和采集开销会影响测量，计数轮和吞吐轮分开。

| 程序 | 用户态指令 | 用户态周期 | 用户态 IPC | 内核态周期 |
| --- | ---: | ---: | ---: | ---: |
| 普通 PACEND | 37,341 | 39,029 | 0.955 | 31,343 |
| 优化 PACEND | 31,398 | 33,211 | 0.942 | 29,885 |
| 独立 PACE | 36,766 | 38,622 | 0.954 | 32,060 |
| lite-nginx | 45,625 | 38,003 | 1.194 | 35,280 |

普通版比 lite 执行的用户态指令少，但每周期完成的指令也少。编译优化后，IPC 变化很小，用户态指令减少 15.9%，周期减少 14.9%。数据支持减少了每请求执行的工作量，无法进一步定位到分支或缓存失误。

### 连接复用和等待

单独用系统调用跟踪点统计 2 次，各 65,536 个请求。下表取第二次，此时三者的 `connect` 都为 0。两次原始值均保留在计数表中。

| 程序 | recvfrom | EAGAIN | MSG_PEEK | epoll_ctl | ADD / DEL |
| --- | ---: | ---: | ---: | ---: | ---: |
| 普通 PACEND | 156,527 | 81,935 | 65,536 | 16,442 | 8,205 / 8,237 |
| 独立 PACE | 156,783 | 81,936 | 65,536 | 16,442 | 8,205 / 8,237 |
| lite-nginx | 139,373 | 65,516 | 0 | 96 | 32 / 32 |

[PACE 空闲连接检查](https://github.com/TabNahida/PACE/blob/v1.4.0/src/gateway/services.cpp#L49-L65) 在[复用明文上游连接](https://github.com/TabNahida/PACE/blob/v1.4.0/src/gateway/services.cpp#L1752)时探测已关闭连接和残留数据。保留该检查。flags 和返回值在不同跟踪点计数，不能把两列直接相减。epoll 注册和删除次数明显较多，独立 PACE 也有同样现象。计数包含上下游，尚不能据此认定某一项引起了吞吐差距。没有在 PACEND 另写连接池、读等待或转发逻辑。

## 响应缓冲要单独看

| 同一二进制切换 `proxy_buffering` | off req/s | on req/s | 打开后的配对变化 | on 胜出 | P99 off / on，ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| 普通版，仅 vCPU 3 | 34,592 | 37,154 | +7.59% | 3/3 | 8.152 / 7.154 |
| 优化版，vCPU 3 和 7 | 40,870 | 39,779 | −2.95% | 3/12 | 7.074 / 6.916 |

优化版开缓冲时 P99 略低，吞吐也较低。普通版样本少，无法据此认定两种构建一定有不同的缓冲收益。对原来使用 `off` 的流式接口，可直接保留原配置验证优化版。允许完整缓冲的小响应接口再按延迟、吞吐和内存需求分别决定。

## 环境与复现

- Debian 13，Linux 6.12.107+deb13-amd64，KVM 报告 Xeon E5-2683 v4、8 vCPU，约 8 GiB 内存。代理绑 vCPU 3 时源站用 4–7，绑 7 时源站用 3–6。客户端固定在 0–2。通过 `/proc` 核对代理和源站进程的亲和性。两组同时改变了源站位置，虚拟机内绑核也无法保证独占物理核。
- Clang 22.1.8、LLD、静态 libc++、xmake Release，开启 nginx 兼容、LuaJIT、mimalloc 3.7.2。使用 tab-repo 的 PACE 1.4.0，未改其源码。lite-nginx 与源站取自 [6097888](https://github.com/fiber-net-gateway/fiber-gateway-cpp/tree/609788856a902aabda1f510707fbd7569eedacd5)，CMake Release、无 LTO。延用[上次的监听调整](h2c-small-x86-1.3.11.md)，仅给 lite-nginx 的明文监听设置 `options.allow_http1 = listener.tls;` 以接收直接发来的 h2c。全部请求走本机回环，测试进程单独使用临时 DNS 配置。
- nghttp2 h2load 1.69.0，4 线程、32 连接 × 8 流，GET 1 KiB，HTTP/1.1 源站 4 worker，固定 Host 和上游连接池。这里使用 `--profile article` 的代理配置，指定并发，未用 `--article` 自动选择并发。每批重新启动程序，分别预热 1 秒，再轮换顺序各测 3 次，每次 2 秒。脚本核验响应体、状态、完成数、错误和超时。
- CPU 来自计时区间内代理、源站进程组的 `/proc/PID/stat` 增量及客户端子进程资源计数，包含 h2load 启停，除以完成请求数。`cores` 是三者合计 CPU 秒除以实际时间。`start/end` 为 Unix 秒，TCP 和 `*_ticks` 为虚拟机全局增量，无法只归属给某个程序。
- `control` 对比普通版、独立 PACE、lite。`build` 只替换编译产物。`stock-buffer` 和 `pgo-buffer` 各自使用同一个二进制，`-on` 仅打开响应缓冲。`free` 和 `multi` 不绑核。每组按 `test` 和 `round` 配对，`variant` 已将不同批次的命令行别名归一。

### 用现有 xmake 选项重跑

在独立工作目录使用配套版本的 Clang、LLD、compiler-rt、llvm-ar 和 llvm-profdata。先设置 `H2LOAD`、`BACKEND`、`LITE_H2C` 三个可执行文件的绝对路径。以下 Bash 命令保留普通版，用前台入口采集数据，训练尺寸刻意跳过评测的 1 KiB。部署到其他工作负载前应按实际流量重新训练。

```bash
set -e
ulimit -n 8192
work=$(mktemp -d)
mkdir "$work/raw"
bin="$PWD/build/linux/x86_64/release"
cfg=(xmake f -c -y -m release --nginx_compat=y --toolchain=clang --runtimes=c++_static)
run=(python3 -B benchmarks/proxy.py --origin "$BACKEND" --h2load "$H2LOAD"
     --profile article --h2c --connections 32 --streams 8 --threads 4
     --workers 1 --origin-workers 4 --warmup 1)
export MIMALLOC_ALLOW_THP=0 MIMALLOC_PURGE_DELAY=25
"${cfg[@]}"
xmake build -r pacend
cp -a "$bin/pacend" "$bin/nginx" "$work/"
"${cfg[@]}" --pgo_generate="$work/raw"
xmake build -r pacend
"${run[@]}" --pacend "$bin/pacend" --only pacend --rounds 1 --seconds 1 --sizes 64b 4 16
llvm-profdata merge "$work"/raw/*.profraw -o "$work/trained.profdata"
"${cfg[@]}" --pgo_use="$work/trained.profdata"
xmake build -r pacend
bench=("${run[@]}" --before "$work/nginx" --pacend "$bin/nginx"
       --lite-nginx "$LITE_H2C" --rounds 3 --seconds 2 --sizes 1)
"${bench[@]}" --affinity 3 4-7 0-2 --only before pacend lite
"${bench[@]}" --affinity 3 4-7 0-2 --only lite pacend before
"${bench[@]}" --affinity 7 3-6 0-2 --only pacend before lite
"${bench[@]}" --affinity 7 3-6 0-2 --only lite before pacend
```

将上述 `bench` 里的 `--before "$work/nginx"` 换成 `--before "$bin/nginx" --pacend-buffering`，即可对照优化版的响应缓冲开关。可用 `--readiness DIR --perf-requests 65536` 单独采集 epoll 和读等待计数。计数时的吞吐不纳入比较。

## 验证记录

共 135 条计时记录，完成 11,823,524 个请求。未观察到 h2load 请求失败、TCP 内存压力、接收队列丢包或 TCP 超时。计时窗口内全机 `RetransSegs` 增量合计 438，steal 18 / 225,561 ticks，未发生换页或 OOM。

普通版通过 xmake 4 项测试。两版均通过 HTTP 和 HTTPS 集成测试，覆盖 HTTP/1.1、HTTP/2、HTTP/3。优化版另通过 nginx CLI 与进程管理、独立指令、静态文件及内部跳转、FastCGI 的 TCP 和 Unix socket 测试。打包后解压验证了校验和与 `nginx -t`。本次性能数据只覆盖明文 h2c，不能外推到 TLS、大包或其他机器。

| 文件 | SHA-256 |
| --- | --- |
| PACE 1.4.0 源码包 | `9c7bc5f71f8b85565881974ad7fcaa89a2a1ef3d06ab0dc536ba811eefea206c` |
| 普通版 PACEND | `8ae9d3c0fd07def1af63a453185b930eb199a557b467b9154f178a45f00969b1` |
| 优化版 PACEND | `83693384c04710e63a97cefd7b4ac7db8795c164a909b8c0271bd26ccde72225` |
| lite-nginx h2c | `141e1a4072193cee8f0fd4b4519854b2783d56fd90bf456045257f024e42fdad` |
