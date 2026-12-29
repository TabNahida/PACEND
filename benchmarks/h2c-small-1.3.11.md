# PACE 1.3.11 的 1 KiB h2c 代理测试

[逐轮结果](h2c-small-1.3.11-rounds.csv) · [固定请求计数](h2c-small-1.3.11-counters.csv) · [上游问题](https://github.com/TabNahida/PACE/issues/93)

**正式包比 lite-nginx 慢 1.27%，14 轮中快了 6 轮。** 同轮吞吐差的第 25、75 百分位为 −3.25% 和 +3.07%。[上一次的 −5.05%](lite-1.3.11.md) 没有稳定复现。另一个更值得处理的问题是 PACE 在明文 HTTP/2 读等待中频繁为正常唤醒抛出异常。

## 正式包

32 条连接，每条 8 个流，4 个代理 worker。每个程序轮流压测。表中吞吐、P99 和 CPU 时间分别取中位数。相对差先在同一轮计算吞吐比减一，再取中位数。两列吞吐的中位数之比与配对结果可能不同。

| 程序 | req/s | 相对 lite | P99 ms | 代理 CPU µs/请求 | 源站 CPU | 客户端 CPU |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| PACEND 的 nginx 入口 | 426,965 | −1.27% | 3.262 | 8.638 | 5.90 | 3.03 |
| 独立 PACE | 438,343 | −0.01% | 3.460 | 8.281 | 5.89 | 3.04 |
| lite-nginx | 436,013 | 基准 | 2.877 | 8.479 | 5.51 | 3.31 |

- 对照组为 `a b modes modes2`。PACEND 相对独立 PACE 的配对差为 −1.62%，四分位区间 −3.75% 到 +2.45%。后两组还测了同一二进制的普通入口，nginx 入口对普通入口为 +2.47%（5/8）。没有看到兼容入口持续拖慢转发的证据。
- 单代理 worker（`solo revsolo`）相对 lite 为 +4.61%（5/6），32 × 1 流（`one`）为 +3.12%（3/3），16 × 16 流（`many`）为 +14.56%（2/3）。后两组只作并发影响的初步检查，尤其不能据此断定更多流总能提高吞吐。
- 上次 h2c 小包测试期间，宿主机其他虚拟机的 CPU 占用中位数约为 244%，本次正式包主组约为 22%（100% 约为一个逻辑核）。本次还保留了默认 TCP 水位。两次运行的绝对成绩不能直接归因于某项改动。

### 现有配置能做什么

用同一份 PACEND 的 nginx 入口，仅切换 `proxy_buffering`（`buff revbuff` 的 `before` 关闭、`pacend` 开启）。开启后对关闭的配对提升为 **4.29%（5/6）**，中位吞吐从 411,542 到 427,644 req/s，P99 从 3.691 到 3.431 ms。同轮开启缓冲对 lite 为 +1.40%（4/6）。lite 仍然关闭缓冲。

只在响应体已知很小、允许等待完整响应的 location 评估 `proxy_buffering on;`。它会增加缓冲内存，可能延迟首字节，不能用这组结果替代流式对照。PACEND 继续使用 PACE 的 `gateway::reverse_proxy`，保留配置语义。

## 从系统调用定位到读等待

每个程序连续三批，每批 131,072 次成功请求，使用 Linux perf 统计代理进程组。下表列出各项中位次数，包含上下游。第一批包含建池，后两批复用连接。

| 程序 | recvfrom | 其中 EAGAIN | MSG_PEEK | epoll_ctl | sendto + sendmsg |
| --- | ---: | ---: | ---: | ---: | ---: |
| PACEND | 372,118 | 192,516 | 131,072 | 43,318 | 131,072 + 62,255 |
| 独立 PACE | 360,942 | 183,946 | 131,072 | 36,635 | 131,072 + 56,936 |
| lite-nginx | 295,609 | 131,103 | 0 | 27,752 | 0 + 231,186 |

[连接池检查](https://github.com/TabNahida/PACE/blob/v1.3.11/src/gateway/services.cpp#L49-L63) 会用 MSG_PEEK 检查空闲 HTTP/1.1 上游连接是否还可复用。这有助于识别对端关闭或残留数据。入口的 flags 和出口的 EAGAIN 未配对，不能直接相减，也不能把所有读空归到下游。两边发送的系统调用组合也不同。

[HTTP/2 分发器](https://github.com/TabNahida/PACE/blob/v1.3.11/src/http2/http2.cpp#L2144-L2151) 在等待期间有应用侧工作时设置 wake 标记，明文驱动调用 [io.cancel](https://github.com/TabNahida/PACE/blob/v1.3.11/src/runtime/io_context_io.cpp#L220-L239)，移除监听并取消等待。[wait_driver](https://github.com/TabNahida/PACE/blob/v1.3.11/src/http2/http2.cpp#L1730-L1766) 随后捕获并忽略预期的 operation_canceled。这个路径既会触发异常展开，也可能增加 epoll 重新注册。以下实验只改变异常处理。

在独立 PACE 临时构建里为每个线程加计数，退出时汇总。每种并发分别重启三次，每次 131,072 个请求，含少量校验与退出事件。`driver` 组只记捕获总数，三种并发的中位数分别为 133,002、20,045、11,381。另一次加了唤醒分类的 `classified` 组如下。

| 连接 × 流 | 明文等待读 | 捕获 system_error | 已标记唤醒的取消 | 每请求唤醒取消 |
| --- | ---: | ---: | ---: | ---: |
| 32 × 1 | 240,097 | 132,747 | 132,747 | 1.013 |
| 32 × 8 | 31,525 | 23,709 | 23,709 | 0.181 |
| 16 × 16 | 13,150 | 10,517 | 10,517 | 0.080 |

`reads`、`would_block` 和发送计数取自下游 tcp_driver，`waits` 为进入可读等待，`caught` 为 wait_driver 捕获的系统异常。`wake_cancel` 要求非仅写等待、上下文未停止、wake 已置位、timeout 未置位且错误码为 operation_canceled。九个分类样本里，每次捕获都符合条件。一次请求可以引起多次唤醒，计数随并发和调度改变。

## PACE 临时实验

以同一份 1.3.11 源码分别重编 `src/http2/http2.cpp`，替换静态库内对应目标文件后，重新链接原有独立 PACE 和 PACEND。对照不改源码。实验仅在普通 TCP 等待读就绪的分支，将 `owned_wait` 换成 PACE 现有的 [net::socket_wait](https://github.com/TabNahida/PACE/blob/v1.3.11/src/net/socket_result.hpp#L8-L28)，用返回值识别已标记的预期取消。上下文停止、无标记的取消和其他错误仍抛出。未绕过 epoll、上游连接检查或流控。计时二进制均未加内部计数。

| 试验组 | 连接 × 流 | 代理 worker | 同轮吞吐变化 | 更快轮数 | 代理 CPU µs/请求，对照 → 实验 |
| --- | --- | ---: | ---: | ---: | ---: |
| 独立 PACE，valA / valB | 32 × 8 | 4 | +4.85% | 5/6 | 8.827 → 8.405 |
| PACEND，valC / valD | 32 × 8 | 4 | +2.87% | 4/6 | 8.271 → 8.554 |
| 独立 PACE，valSolo | 32 × 8 | 1 | +9.68% | 4/4 | 5.618 → 5.184 |
| 独立 PACE，valOne / valOneR | 32 × 1 | 4 | −2.37% | 3/6 | 27.577 → 21.492 |
| 独立 PACE，paired / pairedR | 32 × 8 | 4 | +5.97% | 6/10 | 54.216 → 50.454 |
| PACEND，pairC / pairD | 32 × 8 | 4 | −8.63% | 1/8 | 17.867 → 23.904 |
| 独立 PACE，soloR | 32 × 8 | 1 | −9.83% | 1/4 | 14.856 → 15.160 |
| 独立 PACE，singleR | 32 × 1 | 1 | +8.29% | 3/4 | 29.359 → 25.299 |

后几组宿主机争用显著变化。`paired / pairedR` 中独立 PACE 对照中位吞吐降至 57,768 req/s，配对变化四分位区间扩大至 −17.42% 到 +28.25%。将前后两批 4 worker、32 × 8 的对照全部合并，独立 PACE 为 +5.11%（11/16），PACEND 为 −3.54%（5/14）。实验消除了预期唤醒的异常展开，但尚不能确认 PACEND 在目标负载下稳定获益。需要在独占 CPU 上复核，并覆盖超时、关闭、取消、RST_STREAM 和 GOAWAY。PACEND 没有打入实验补丁。

## 复现与数据口径

从构建到测完使用同一台 8 vCPU、1 GiB Lima，Debian 13 arm64，Linux 6.12.115，Clang 22 Release，静态 libc++，PACEND 0.2.0、tab-repo PACE 1.3.11、LuaJIT、mimalloc 3.7.2。源站为 [lite-nginx 同一提交](https://github.com/fiber-net-gateway/fiber-gateway-cpp/tree/609788856a902aabda1f510707fbd7569eedacd5) 的 http_benchmark_backend，明文 HTTP/1.1，固定 Host，连接池复用。lite-nginx 的明文监听沿用 `options.allow_http1 = listener.tls;` 以支持 h2c prior knowledge。客户端为未修改的 h2load 1.69.0，四线程。客户端、代理、源站在同一虚拟机内通过回环通信，未独占宿主机。

```sh
bin=build/linux/arm64/release
MIMALLOC_ALLOW_THP=0 MIMALLOC_PURGE_DELAY=25 python3 benchmarks/proxy.py \
  --pacend "$bin/nginx" --pace "$bin/pace_proxy" --lite-nginx "$LITE_H2C" \
  --origin "$BACKEND" --h2load "$H2LOAD" --h2c --profile article --sizes 1 \
  --connections 32 --streams 8 --workers 4 --origin-workers 4 --threads 4 \
  --warmup 1 --seconds 2 --rounds 3 --only pacend pace lite
```

- 顺序反转再测一组。加 `--before "$bin/pacend"` 比较入口，加 `--before "$bin/nginx" --pacend-buffering --only before pacend lite` 比较缓冲。另用 `--readiness DIR --perf-requests 131072` 复测 epoll、recvfrom 和 MSG_PEEK 子集，需要 Linux perf 与系统调用 tracepoint 权限。
- 逐轮 CSV 的 `pace_before/pace` 和 `before/pacend` 在临时实验组依次表示重编对照和实验。正式包组定义见上文。`lite` 始终为同一个程序。固定计数 CSV 的 `perf` 为进程组计数，`driver` 和 `classified` 为两批独立 PACE 内部计数，空白表示未采集。复现内部计数需要在临时 PACE 源码中按上文位置插桩。
- 在压测脚本外层记录每段计时前后的 /proc 进程组 CPU、子进程 CPU 和全机 TCP 增量。统计不含预热。逐轮检查状态码、完成数、总正文量和错误。P99 为各自闭环吞吐下的结果。`other_vm_cpu_pct` 来自每秒左右一次的宿主机其他虚拟机进程 CPU 采样，仅用于标记负载变化。
- 默认 TCP 内存水位 11031 / 14710 / 22062 页。226 段计时共完成 125,212,714 个请求。计时期间无新增 TCP 内存压力、接收队列丢包或 TCP 超时，有重传。全程无 OOM 或换页。
