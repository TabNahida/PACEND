# 1 MiB HTTP/2 over TLS 的写入批次与客户端开销

[PACE #92](https://github.com/TabNahida/PACE/issues/92) · [126 轮吞吐及 CPU 采样](tls-batching-1.3.10.csv) · [长度及系统调用统计](tls-batching-1.3.10-counts.txt)

**保留正式包的 64 KiB 默认批次。** 实验性 128 KiB 批次减少了客户端读空和代理写入，独立 PACE 的 1 MiB 吞吐中位数提高 4.1%。在 PACEND 上，正反轮换各六轮的结果分别为 −1.5% 和 +2.0%。合并后只高 0.7%，同时占用更多内存。所有改动只在临时机的库副本或测试客户端内验证。

## 正式包的写入与接收

下表均按每请求归一。第一行与第二行使用相同的 PACE 1.3.10 库。第二行是仅使用 `app.proxy` 的[独立代理](pace_proxy.cpp)。

| 代理 | 成功写入 | TLS 记录 | DATA 帧 | 成功 SSL_read | 客户端 read 返回 EAGAIN | 客户端 epoll_pwait |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| PACEND | 17.06 | 64.10 | 77.66 | 128.15 | 12.32 | 10.49 |
| 独立 PACE | 17.07 | 64.10 | 77.44 | 128.16 | 12.99 | 11.41 |
| lite-nginx | 19.14 | 66.09 | 65.40 | 130.19 | 3.45 | 3.44 |

PACEND 4,096 次响应里有 65,342 次 65,624 字节写入，符合四条完整 TLS 1.3 记录的大小。没有观察到 [#81](https://github.com/TabNahida/PACE/issues/81) 描述的 58 字节短写。HTTP/2 DATA 帧虽多，客户端收到的 TLS 记录数和成功 SSL_read 次数却更少。非阻塞读到 EAGAIN 是正常现象。这里关注的是客户端更频繁地耗尽可读数据，随后回到事件循环等待。

- 代理写入来自 perf 统计的 sendto、sendmsg、write、writev 正返回值，包括两端和少量辅助写入。它们不代表 TCP 分包。
- 在独立计数版 h2load 中，按 OpenSSL 消息回调的入站记录头统计外层类型 23 的记录，包含连接建立期间的加密记录。按 nghttp2 回调统计 DATA 帧和正文片段。每次固定 4,096 个请求，校验正文总量 4 GiB。计数版只用于分布，吞吐测试没有这些回调。
- 客户端系统调用由 perf stat 对原版 h2load 单独计数，每组 8,192 次成功请求，取三轮中位数。只在客户端统计 read 返回 −11，区别于 [#88](https://github.com/TabNahida/PACE/issues/88) 的代理侧明文 recvfrom。应用层计数中的 would_block 字段只表示 SSL_read 非正返回，不能代替内核 EAGAIN 计数。

## 改变客户端接收方式

| h2load 客户端 | PACEND req/s | 客户端 CPU µs/请求 | lite-nginx req/s |
| --- | ---: | ---: | ---: |
| 原版 8 KiB | 8,869.7 | 346.2 | 9,412.3 |
| 16 KiB | 8,885.0 | 342.8 | 9,418.5 |
| 8 KiB 开启 OpenSSL 预读 | 9,190.5 | 327.4 | 9,403.0 |
| 16 KiB 开启预读 | 8,951.5 | 331.2 | 9,380.5 |

将读取缓冲增至 16 KiB 后，PACEND 每个响应对应的成功 SSL_read 由 128.15 降至 64.08，吞吐只变化 +0.2%。只开启预读时，独立 perf 采样中 read 系统调用由 138.67 降至 74.96 次/请求。两项同时开启没有叠加收益。原版每轮 3 秒，变体每轮 2 秒，各三轮。这些结果只用来分析客户端开销，不能当成服务端提速。

## 独立 PACE 的写入实验

从同一发行版源码重编 HTTP/2 的 native.cpp、http2.cpp 和 TLS 的 session.cpp，替换静态库中的对应对象。64 KiB 对照也走相同步骤。仅做以下诊断改动。

- [native.hpp](https://github.com/TabNahida/PACE/blob/v1.3.10/src/http2/native.hpp#L154-L158) 的写入预算设为 64、96 或 128 KiB。preferred_payload 固定为 65,500 字节，上游窗口保持一致。
- [session.cpp](https://github.com/TabNahida/PACE/blob/v1.3.10/src/tls/session.cpp#L1106-L1156) 的 TLS 1.3 TCP 交接上限分别为协商发送上限的 4、6、8 倍，同步调整预留容量门槛。每条记录和每个 DATA 帧的上限、流控与加密套件不变。

| 批次 | 成功写入/请求 | TLS 记录/请求 | 客户端 EAGAIN/请求 | 客户端 epoll_pwait/请求 |
| --- | ---: | ---: | ---: | ---: |
| 64 KiB | 17.07 | 64.09 | 12.89 | 11.03 |
| 96 KiB | 11.74 | 64.20 | 8.74 | 7.86 |
| 128 KiB | 9.19 | 64.37 | 6.29 | 5.78 |

96 KiB 初测三轮比同组 64 KiB 快 1.4%。128 KiB 初测快 2.4%，六轮复核中有五轮吞吐更高。下表使用原版 h2load，1 MiB 为六轮，另两组各三轮。每格是吞吐 req/s 和 P99 毫秒各自的中位数。

| 正文 | 64 KiB | 128 KiB | 同组 lite-nginx |
| --- | ---: | ---: | ---: |
| 1 KiB | 445,521 / 2.344 | 454,486 / 2.268 | 433,574 / 2.195 |
| 1 MiB | 8,965 / 18.274 | 9,336.5 / 17.511 | 9,170.7 / 21.601 |
| 4 MiB | 2,384 / 45.393 | 2,394 / 49.330 | 2,124 / 56.060 |

1 MiB 客户端 CPU 由 343.4 降至 326.2 µs/请求。4 MiB 的 P99 增加 8.7%。1 MiB 另测 4 秒，PSS 中位数从 21.91 增至 22.60 MiB，采样峰值从 22.43 增至 24.88 MiB。

## PACEND 兼容入口复核

把同一套 PACEND 对象文件分别链接到两个实验库。均通过 nginx 软链接启动。每组轮换三款代理，第二组反转轮换顺序。每轮 3 秒，保留所有样本，包括第一组的长尾波动。

| 1 MiB TLS | 64 KiB req/s | 128 KiB req/s | 相对变化 | lite-nginx req/s |
| --- | ---: | ---: | ---: | ---: |
| 第一组六轮 | 8,181.5 | 8,059.2 | −1.5% | 8,427.0 |
| 第二组六轮 | 8,121.2 | 8,280.8 | +2.0% | 8,486.8 |
| 合计十二轮中位数 | 8,169.8 | 8,230.7 | +0.7% | 8,467.9 |

客户端 CPU 从 364.6 降至 343.9 µs/请求，P99 从 19.88 增至 20.20 ms。另测 4 秒，PSS 中位数由 22.83 增至 25.78 MiB。建议上游仅在多个流已有充足可发数据时评估扩大批次。还需验证混合大小响应、慢读端、独立客户端机器、流公平性、取消、短写和较小协商记录上限。没有改动 PACEND 运行时和构建依赖。

## 环境与数据索引

2026-12-28，Lima Debian 13 arm64，8 vCPU / 8 GiB，Clang 22、LLD、静态 libc++、Release、LuaJIT、mimalloc 3.7.2。透明大页关闭，回收延迟 25 ms。PACEND 0.2.0 与独立代理使用 tab-repo 的 PACE 1.3.10。基准和实验均使用同一 [lite-nginx 和 HTTP/1.1 源站](https://github.com/fiber-net-gateway/fiber-gateway-cpp/tree/609788856a902aabda1f510707fbd7569eedacd5)。[proxy.py](proxy.py) 的 article 配置，固定 Host，关闭缓冲、日志与缓存。源站和代理各 4 worker，h2load 1.69.0 使用 4 线程、TLS 1.3 和 HTTP/2。1 KiB、1 MiB、4 MiB 分别为 32×8、16×8、16×4 连接与流，每个程序每个尺寸预热 1 秒。

客户端、源站和代理共用虚拟机 CPU，回环闭环饱和测量。各配置到达率不同，P99 仅反映本组负载。代理 CPU 为进程组计数之和，包含闲置对照的少量开销，客户端 CPU 为子进程资源用量。CPU 和吞吐的变化不能完全归因于单个系统调用。

CSV 中 normal、wide、ahead、wideahead 分别为四种客户端，pacend 与 pace 分别是正式包的兼容入口与独立程序。b96、b128、confirm、edges 分别为 96、128、128 复核与其他尺寸，pace_before 为独立 64 KiB 对照，pace 为实验组。confirm2 和 repeat 分别为 PACEND 正反序复核，before 为 64 KiB，pacend 为 128 KiB。lite 始终为同一原版对照。
