<!-- source-hash: 6ccfb68d3915 -->

# 指标与访问日志

[English](observability.md) · [TOML 配置参考](README.zh.md) · [代理教程](tutorial.zh.md)

网关可以提供 Prometheus 指标，也可以为每个请求写一行 JSON 日志。两者默认关闭，在第一个站点之前加上 `[observability]` 表即可开启。本页适用于 PACED，以及用 PACEND 运行 TOML 的情况。使用 Nginx 配置时，请看[运行与重载](https://pacend.tab.homes/zh/guides/operations/)。

```toml
[observability]
listen = "127.0.0.1:9090"
access_log = "access.jsonl"
queue_capacity = 4096
log_client_ip = false
```

| 配置项 | 默认值 | 说明 |
|---|---|---|
| `listen` | 关闭 | 健康检查和指标的监听地址，只能是 `127.0.0.1` 或 `[::1]`，端口要和网关不同 |
| `access_log` | 关闭 | 日志文件，路径相对于 TOML 文件，所在目录必须已经存在 |
| `queue_capacity` | 4096 | 最多允许多少条日志排队等待写入，1 到 65536 |
| `log_client_ip` | `false` | 是否记录客户端的连接地址 |

`listen` 和 `access_log` 至少要设置一项。后两项只有在设置了 `access_log` 时才能使用。

## 健康检查和指标端点

```sh
curl http://127.0.0.1:9090/healthz
curl http://127.0.0.1:9090/metrics
```

只要网关在运行，`/healthz` 就返回 `ok`。它不反映源站的状态，所以每条重要的代理路由，都应该另外用一个真实请求来监控。

`/metrics` 返回 Prometheus 文本，抓取请求本身不计入业务指标。这两个端点没有认证，因此只允许本机访问，不要通过公开路由转发出去。如果端口已被占用，网关会启动失败。

## 先看这几个指标

| 想知道什么 | 指标 |
|---|---|
| 有多少流量 | `paced_requests_total`，按状态码类别统计 |
| 请求有多慢 | `paced_request_duration_seconds`，直方图，范围从 100 µs 到 10 秒 |
| 哪个源站在出错 | `paced_upstream_requests_total`，筛选 `status="5xx"` |
| 有没有拒绝连接 | `paced_tcp_connections_rejected_total` |
| 日志有没有丢 | `paced_access_log_dropped_total` |

下面的查询可以估算每个站点的 p99 延迟。

```text
histogram_quantile(0.99, sum by (le, site) (rate(paced_request_duration_seconds_bucket[5m])))
```

计数保存在内存中，重启后从零开始，`rate()` 能正确处理这种情况。

## 全部指标

**请求**，标签为 `site`

| 指标 | 说明 |
|---|---|
| `paced_requests_total` | 已完成的请求数，按状态码类别区分 |
| `paced_requests_active` | 正在处理的请求数 |
| `paced_aborted_total` | 异常结束的请求数 |
| `paced_request_duration_seconds` | 耗时直方图 |
| `paced_cache_hits_total` | 由代理缓存返回的响应数 |

**源站**，标签为 `site`、路由的 `prefix` 和 `upstream`。`upstream` 是源站在 `upstreams` 中的序号，从 1 开始

| 指标 | 说明 |
|---|---|
| `paced_upstream_requests_total` | 发往该源站并已完成的请求数 |
| `paced_upstream_requests_active` | 该源站正在处理的请求数 |
| `paced_upstream_aborted_total` | 在该源站上异常结束的请求数 |
| `paced_upstream_request_duration_seconds` | 该源站的耗时直方图 |
| `paced_upstream_connections_open` | 持有的 HTTP/1 连接数，包含空闲连接 |
| `paced_upstream_connections_idle` | 等待复用的 HTTP/1 连接数 |
| `paced_upstream_connections_created_total` | 累计建立的 HTTP/1 连接数 |
| `paced_upstream_reuses_total` | 最后一次尝试复用了 HTTP/1 连接的请求数 |

命中缓存，或者还没选出源站就被拒绝的请求，不会算到任何源站头上。

**客户端连接**

| 指标 | 说明 |
|---|---|
| `paced_tcp_connections_active` | 当前打开的 TCP 连接数 |
| `paced_tcp_connections_total` | 累计接受的 TCP 连接数 |
| `paced_tcp_connections_rejected_total` | 因达到 `max_connections` 而拒绝的 TCP 连接数 |
| `paced_quic_connections_active` | 正在使用的 HTTP/3 连接数 |
| `paced_quic_connections_total` | 累计接受的 HTTP/3 连接数 |
| `paced_quic_accept_errors_total` | 接受 HTTP/3 连接时发生的可恢复错误数 |
| `paced_tls_handshake_failures_total` | TCP 上的 TLS 握手失败次数，不含停机期间 |
| `paced_protocol_errors_total` | 违反协议的次数，标签为 `http1`、`http2` 或 `http3` |

TCP 指标不包含 HTTP/3 连接，也不包含指标端点自己的连接。HTTP/3 指标不包含尚未完成的握手。应用返回的错误状态码和正常断开，都不算协议错误。

**网关自身**

| 指标 | 说明 |
|---|---|
| `paced_build_info` | 值固定为 1，标签注明使用的加密库 |
| `paced_access_log_dropped_total` | 因队列已满而丢失的日志条数 |
| `paced_access_log_write_failures_total` | 写入失败的批次中包含的日志条数 |

`site` 标签取该站点 `hosts` 中的第一个名字，没有匹配到站点的请求记为 `_default`。请求路径、未知主机名和客户端地址都不会变成标签，因此客户端没法让指标数量无限增长。

## 访问日志字段

每个处理过的请求追加一个 JSON 对象，各占一行。

```json
{"time_ms":1798607632049,"site":"localhost","method":"GET","path":"/api/x","protocol":"HTTP/1.1","status":502,"duration_us":1650,"prefix":"/api","upstream":1,"reused":false,"cache_hit":false,"bytes_sent":171,"body_bytes_sent":21,"relayed":false,"aborted":false}
```

| 字段 | 说明 |
|---|---|
| `time_ms` | 完成时间，Unix 毫秒 |
| `site` | 和指标标签的取值相同 |
| `method`、`path`、`protocol` | 收到的请求。方法最多记录 32 字节，路径最多 2048 字节。 |
| `status` | 响应状态码，0 表示还没发出响应头，请求就中断了 |
| `duration_us` | 耗时，微秒 |
| `prefix`、`upstream` | 代理路由和源站序号，没有用到源站时分别为空和 0 |
| `reused` | 是否复用了源站连接 |
| `cache_hit` | 是否由代理缓存返回 |
| `aborted` | 是否异常结束 |
| `client_ip` | 直接连接的对端地址，设置 `log_client_ip = true` 才有 |

请求头、查询参数和正文都不会写入日志。`client_ip` 记录的始终是直接连接的对端，不采用转发头里的值。路径本身仍可能带有敏感信息，请限制日志的读取权限，并把它放在对外目录之外。

在 Linux、macOS 和 FreeBSD 上，两端都使用明文 HTTP/1.1 的代理请求还会多出三个字段。

| 字段 | 说明 |
|---|---|
| `bytes_sent` | 客户端 TCP 连接已接受的响应字节数，包含响应头 |
| `body_bytes_sent` | 仅正文的字节数 |
| `relayed` | 这个响应是否采用了边接收边转发 |

这类请求的耗时算到响应写给客户端为止，其他请求算到网关处理函数结束为止。这些字节数不能证明客户端已经收到数据。

更早失败的连接不会产生日志，例如 TLS 握手失败，或者请求解析出错。

## 日志如何写入

日志由后台线程写入，请求不需要等待磁盘。线程最多攒 10 毫秒，或者等队列用掉一半（最多 512 条）就提前写入。队列满了以后，新的日志会被丢弃，并计入 `paced_access_log_dropped_total`。如果这个计数在增长，可以调大 `queue_capacity`。

正常停机时会写完剩余日志，但不会调用 `fsync` 强制落盘。

网关会一直打开同一个日志文件。轮转日志后需要重启网关，才会写入新文件。
