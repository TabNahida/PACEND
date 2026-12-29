# Interpret the benchmarks

[简体中文](README.zh.md) · [Documentation](../README.md)

Compare one variable at a time. The table reports the median of paired throughput changes, `median(new_i / baseline_i - 1)`. Each row has its own baseline. Raw reports are in Chinese and include per-run measurements.

| Linux workload | Change from baseline | Paired result |
|---|---|---:|
| [1 MiB HTTP/1.1, logs off](../../benchmarks/gateway_profiles/linux-relay.md) | paced 1.4.1 → PACEND, one pinned worker, 12 long rounds | +0.85% |
| [Same payload, PACEND only](../../benchmarks/gateway_profiles/linux-relay.csv) | 1 → 3 workers with extra cores | +139.49% |
| [1 KiB h2c, 32 × 8](../../benchmarks/h2c-d750cb63.md) | lite-nginx → PACEND on PACE d750cb63, one pinned worker | +9.99% |
| [1 KiB h2c, 32 × 8](../../benchmarks/h2c-workers.md) | lite-nginx → PACEND, four unpinned workers, 12 rounds | −3.85% |
| [Small responses, four workers](../../benchmarks/h2c-workers-rounds.csv) | PACEND only, `proxy_buffering off` → `on` | +8.92% |

## Choose an experiment

- At 32 connections × 8 streams, four equally loaded workers see about 64 streams each. Vary connections independently of workers and watch writes per response. Buffering can improve batching for small objects at the cost of memory and time to first byte. Keep streaming for long-lived responses.
- For 1 MiB, the [short macOS run](../../benchmarks/gateway_profiles/README.md) showed −4.35%. The longer Linux comparison did not reproduce that regression. Check the [relay conditions](../reference/proxy.md). The 128 KiB threshold selects a path. PACE 1.4.1 then reads up to 64 KiB at a time. The larger window in [PACE #153](https://github.com/TabNahida/PACE/issues/153) was experimental.

## Reproduce a comparison

1. Record versions, allocator, optimization flags, CPU layout and protocol. Keep PGO and LTO off on both sides for a baseline.
2. Start from the [gateway matrix](../../benchmarks/run_gateway_matrix.sh) or the [h2c report](../../benchmarks/h2c-workers.md). Use the same origin, payload, connection reuse, logging and client. Verify the bytes before counting responses.
3. Alternate run order after warm-up. Report failures, p99, throughput and memory. Repeat the same binary against itself to estimate noise.

## Historical measurements

[macOS](../../benchmarks/README.md) · [Linux](../../benchmarks/linux.md) · [Profiling](../../benchmarks/profile.md) · [Allocator](../../benchmarks/allocator.md) · [PGO](../../benchmarks/speed.md) · [HTTP/2](../../benchmarks/http2-1.3.7.md)

PACE · [1.3.5](../../benchmarks/pace-1.3.5.md) · [1.3.6](../../benchmarks/pace-1.3.6.md) · [1.3.7](../../benchmarks/pace-1.3.7.md) · [1.3.8](../../benchmarks/pace-1.3.8.md) · [1.3.9](../../benchmarks/pace-1.3.9.md) · [1.3.11](../../benchmarks/pace-1.3.11.md) · [1.4.0](../../benchmarks/h2c-no-pgo-1.4.0.md) · [1.4.0 PGO](../../benchmarks/h2c-linux-1.4.0.md)
