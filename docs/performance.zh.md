<!-- source-hash: 68ffcee644b2 -->

# 性能

[English](performance.md) · [文档首页](README.zh.md)

这一页汇总仓库中的测试结果，并说明怎样自己测试。简单来说，在这些测试中，PACEND 和同类的 Nginx 参考服务器表现接近，增加 worker 对大响应有帮助，缓冲对大量小响应有帮助。你自己的场景可能会有不同的结果。

## 测试结果

以下测试都在 Linux 上进行。每一行比较两种交替测量的设置，最后一列是吞吐差异的中位数。各行的基准不同，不能互相比较。链接中的报告是中文的，包含每一次运行的数据。

| 测试 | 比较对象 | 差异 |
|---|---|---:|
| [HTTP/1.1，1 MiB 响应](../benchmarks/gateway_profiles/linux-relay.md) | PACEND 对比 paced 1.4.1，单 worker | +0.85% |
| [HTTP/1.1，1 MiB 响应](../benchmarks/gateway_profiles/linux-relay.csv) | PACEND 三个 worker 对比一个 | +139.49% |
| [HTTP/2，1 KiB 响应](../benchmarks/h2c-d750cb63.md) | PACEND 对比 lite-nginx，单 worker，使用 PACE 开发版 | +9.99% |
| [HTTP/2，1 KiB 响应](../benchmarks/h2c-workers.md) | PACEND 对比 lite-nginx，四个 worker | −3.85% |
| [小响应，四个 worker](../benchmarks/h2c-workers-rounds.csv) | `proxy_buffering on` 对比 `off` | +8.92% |

[macOS 上的一次短测试](../benchmarks/gateway_profiles/README.md)显示，PACEND 处理 1 MiB 响应时慢 4.35%。Linux 上时间更长的测试（表中第一行）没有重现这个结果。

## 对配置的参考意义

- **大量小响应** · 可以尝试 `proxy_buffering on`，这样多个响应能合并发送。代价是占用更多内存，首字节稍晚。
- **大响应** · 设置 `proxy_buffering off`，或 TOML 中的 `relay_threshold`，并确认满足流式转发的[条件](reference/proxy.zh.md)。
- **长时间保持的响应**，例如 SSE · 保持流式转发，不要开启缓冲。
- **worker 数量** · CPU 核心有空闲时可以增加。连接很少时，部分 worker 可能会闲置。

## 自己比较两种设置

1. 记录双方的版本、构建选项、CPU、协议和配置。使用相同的构建选项，不要开启配置文件引导优化。
2. 使用相同的源站、响应大小、连接数和日志设置。先确认双方返回的内容正确，再统计每秒请求数。
3. 预热之后，让 A 和 B 交替运行多次。如果各自只跑一次长测试，结果容易受到机器上其他活动的影响。
4. 用同一种设置和它自己比较一次。这时看到的差异就是噪声，比噪声还小的提升没有意义。
5. 除了吞吐量，还要报告错误数、p99 延迟和内存。

[run_gateway_matrix.sh](../benchmarks/run_gateway_matrix.sh) 可以按这个流程测试网关。

## 历史报告

**按主题** · [macOS](../benchmarks/README.md) · [Linux](../benchmarks/linux.md) · [性能剖析](../benchmarks/profile.md) · [内存分配器](../benchmarks/allocator.md) · [配置文件引导优化](../benchmarks/speed.md) · [HTTP/2](../benchmarks/http2-1.3.7.md)

**按 PACE 版本** · [1.3.5](../benchmarks/pace-1.3.5.md) · [1.3.6](../benchmarks/pace-1.3.6.md) · [1.3.7](../benchmarks/pace-1.3.7.md) · [1.3.8](../benchmarks/pace-1.3.8.md) · [1.3.9](../benchmarks/pace-1.3.9.md) · [1.3.11](../benchmarks/pace-1.3.11.md) · [1.4.0](../benchmarks/h2c-no-pgo-1.4.0.md) · [1.4.0，使用 PGO](../benchmarks/h2c-linux-1.4.0.md)
