<!-- source-hash: e01b7a70ec4d -->

# 如何解读性能数据

[English](README.md) · [文档目录](../README.zh.md)

每次只改变一个因素。下表使用同轮吞吐相对变化的中位数 `median(new_i / baseline_i - 1)`。每行都有独立的对照组。原始报告为中文，附逐轮数据。

| Linux 负载 | 相对对照组的改动 | 配对结果 |
|---|---|---:|
| [1 MiB HTTP/1.1，关闭日志](../../benchmarks/gateway_profiles/linux-relay.md) | paced 1.4.1 → PACEND，单 worker 绑核，12 轮长测 | +0.85% |
| [相同正文，PACEND 自对照](../../benchmarks/gateway_profiles/linux-relay.csv) | 从 1 增至 3 个 worker，分配更多核心 | +139.49% |
| [1 KiB h2c，32 × 8](../../benchmarks/h2c-d750cb63.md) | lite-nginx → 基于 PACE d750cb63 的 PACEND，单 worker 绑核 | +9.99% |
| [1 KiB h2c，32 × 8](../../benchmarks/h2c-workers.md) | lite-nginx → PACEND，4 worker 不绑核，12 轮 | −3.85% |
| [小响应，4 worker](../../benchmarks/h2c-workers-rounds.csv) | PACEND 自对照，`proxy_buffering off` → `on` | +8.92% |

## 选择实验

- 32 条连接 × 8 条流均分给 4 个 worker 后，每个约 64 条流。分别调整连接数与 worker 数，观察每个响应的写入次数。小对象缓冲有助于合并写入，也会占用内存并可能推迟首字节。长连接持续输出时应保留流式转发。
- 1 MiB 在 [macOS 短测](../../benchmarks/gateway_profiles/README.md)中出现过 −4.35%，Linux 长测没有复现这次回退。检查[分段转发条件](../reference/proxy.zh.md)。128 KiB 是进入该路径的门槛，之后 PACE 1.4.1 每次最多读 64 KiB。[PACE #153](https://github.com/TabNahida/PACE/issues/153) 中更大的窗口是实验方案。

## 复现对照

1. 记录版本、分配器、编译参数、CPU 分配和协议。基准对照双方都关闭 PGO 和 LTO。
2. 从[网关矩阵脚本](../../benchmarks/run_gateway_matrix.sh)或 [h2c 报告](../../benchmarks/h2c-workers.md)入手。统一源站、正文、连接复用、日志和客户端，核对字节后才计入成功请求。
3. 预热后交替测试顺序。报告失败数、p99、吞吐和内存。用同一程序做自对照，估计噪声。

## 历史数据

[macOS](../../benchmarks/README.md) · [Linux](../../benchmarks/linux.md) · [性能分析](../../benchmarks/profile.md) · [分配器](../../benchmarks/allocator.md) · [PGO](../../benchmarks/speed.md) · [HTTP/2](../../benchmarks/http2-1.3.7.md)

PACE · [1.3.5](../../benchmarks/pace-1.3.5.md) · [1.3.6](../../benchmarks/pace-1.3.6.md) · [1.3.7](../../benchmarks/pace-1.3.7.md) · [1.3.8](../../benchmarks/pace-1.3.8.md) · [1.3.9](../../benchmarks/pace-1.3.9.md) · [1.3.11](../../benchmarks/pace-1.3.11.md) · [1.4.0](../../benchmarks/h2c-no-pgo-1.4.0.md) · [1.4.0 PGO](../../benchmarks/h2c-linux-1.4.0.md)
