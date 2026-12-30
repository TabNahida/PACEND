# Performance

[简体中文](performance.zh.md) · [Documentation](README.md)

This page summarizes the measurements in this repository and shows how to run your own. In short, PACEND performs close to a Nginx-style reference server in these tests, more workers help with large responses, and buffering helps with many small ones. Your own workload can behave differently.

## Results

All tests ran on Linux. Each row compares two setups that were measured alternately, and the last column is the median difference in throughput. Rows have different baselines, so do not compare them with each other. The linked reports are in Chinese and contain every single run.

| Test | Compared | Difference |
|---|---|---:|
| [1 MiB responses over HTTP/1.1](../benchmarks/gateway_profiles/linux-relay.md) | PACEND against paced 1.4.1, one worker | +0.85% |
| [1 MiB responses over HTTP/1.1](../benchmarks/gateway_profiles/linux-relay.csv) | PACEND with three workers against one | +139.49% |
| [1 KiB responses over HTTP/2](../benchmarks/h2c-d750cb63.md) | PACEND against lite-nginx, one worker, development version of PACE | +9.99% |
| [1 KiB responses over HTTP/2](../benchmarks/h2c-workers.md) | PACEND against lite-nginx, four workers | −3.85% |
| [Small responses, four workers](../benchmarks/h2c-workers-rounds.csv) | `proxy_buffering on` against `off` | +8.92% |

A [short test on macOS](../benchmarks/gateway_profiles/README.md) showed PACEND 4.35% slower with 1 MiB responses. The longer test on Linux, in the first row, did not confirm this.

## What this means for a configuration

- **Many small responses** · Try `proxy_buffering on`. Several responses can then be sent together. The cost is more memory and a slightly later first byte.
- **Large responses** · Set `proxy_buffering off`, or `relay_threshold` in TOML, and check that the [conditions](reference/proxy.md) for relaying are met.
- **Long-lived responses**, such as server-sent events · Keep streaming, so do not turn on buffering.
- **Workers** · Add them while CPU cores are free. With few connections, some workers may stay idle.

## Compare two setups yourself

1. Write down the versions, build options, CPU, protocol and configuration of both sides. Use the same build options, without profile-guided optimization.
2. Use the same origin, response size, number of connections and log settings. Check that both return the correct bytes before you count requests per second.
3. Warm up, then alternate between A and B several times. A single long run of each can be distorted by other activity on the machine.
4. Compare a setup with itself once. The difference you see is noise, and smaller improvements mean nothing.
5. Report errors, 99th percentile latency and memory along with the throughput.

[run_gateway_matrix.sh](../benchmarks/run_gateway_matrix.sh) does this for gateways.

## Older reports

**By topic** · [macOS](../benchmarks/README.md) · [Linux](../benchmarks/linux.md) · [Profiling](../benchmarks/profile.md) · [Memory allocator](../benchmarks/allocator.md) · [Profile-guided optimization](../benchmarks/speed.md) · [HTTP/2](../benchmarks/http2-1.3.7.md)

**By PACE version** · [1.3.5](../benchmarks/pace-1.3.5.md) · [1.3.6](../benchmarks/pace-1.3.6.md) · [1.3.7](../benchmarks/pace-1.3.7.md) · [1.3.8](../benchmarks/pace-1.3.8.md) · [1.3.9](../benchmarks/pace-1.3.9.md) · [1.3.11](../benchmarks/pace-1.3.11.md) · [1.4.0](../benchmarks/h2c-no-pgo-1.4.0.md) · [1.4.0 with PGO](../benchmarks/h2c-linux-1.4.0.md)
