# Metrics and access logs

[简体中文](observability.zh.md) · [TOML reference](README.md) · [Proxy lesson](tutorial.md)

The gateway can publish Prometheus metrics and write one JSON line per request. Both are off until you add an `[observability]` table below the general settings. This applies to PACED and to PACEND when it runs a TOML file. For Nginx configurations, see [run and reload](https://pacend.tab.homes/guides/operations/).

```toml
[observability]
listen = "127.0.0.1:9090"
access_log = "access.jsonl"
queue_capacity = 4096
log_client_ip = false
```

| Setting | Default | Meaning |
|---|---|---|
| `listen` | off | Address for health checks and metrics. It must be `127.0.0.1` or `[::1]`, on a different port from the gateway. |
| `access_log` | off | Log file, relative to the TOML file. Its directory must exist. |
| `queue_capacity` | 4096 | Log entries that may wait to be written, 1 to 65536 |
| `log_client_ip` | `false` | Record the address of the connecting client. |

Set at least one of `listen` and `access_log`. The last two settings require `access_log`.

## Health and metrics endpoints

```sh
curl http://127.0.0.1:9090/healthz
curl http://127.0.0.1:9090/metrics
```

`/healthz` answers `ok` while the gateway is running. It says nothing about your origins, so also monitor one real request through each important proxy route.

`/metrics` returns Prometheus text. These requests are not counted in the application metrics. The endpoints have no authentication, which is why they are limited to the local machine. Do not expose them through a public route. If the port is already taken, the gateway does not start.

## Metrics to start with

| Question | Series |
|---|---|
| How much traffic is there? | `paced_requests_total`, by status class |
| How slow are requests? | `paced_request_duration_seconds`, a histogram from 100 µs to 10 s |
| Which origin is failing? | `paced_upstream_requests_total` with `status="5xx"` |
| Are connections being refused? | `paced_tcp_connections_rejected_total` |
| Is the log complete? | `paced_access_log_dropped_total` |

This query estimates the 99th percentile latency for each site.

```text
histogram_quantile(0.99, sum by (le, site) (rate(paced_request_duration_seconds_bucket[5m])))
```

Counters live in memory and start again at zero after a restart. `rate()` handles that correctly.

## All metrics

**Requests**, labeled by `site`

| Series | Meaning |
|---|---|
| `paced_requests_total` | Finished requests by status class |
| `paced_requests_active` | Requests in progress |
| `paced_aborted_total` | Requests that ended abnormally |
| `paced_request_duration_seconds` | Duration histogram |
| `paced_cache_hits_total` | Responses served from the proxy cache |

**Origins**, labeled by `site`, route `prefix` and `upstream`, which is the position in `upstreams` starting at 1

| Series | Meaning |
|---|---|
| `paced_upstream_requests_total` | Finished requests sent to this origin |
| `paced_upstream_requests_active` | Requests in progress at this origin |
| `paced_upstream_aborted_total` | Abnormal endings at this origin |
| `paced_upstream_request_duration_seconds` | Duration histogram for this origin |
| `paced_upstream_connections_open` | HTTP/1 connections held, including idle ones |
| `paced_upstream_connections_idle` | HTTP/1 connections waiting for reuse |
| `paced_upstream_connections_created_total` | HTTP/1 connections established |
| `paced_upstream_reuses_total` | Requests whose final attempt reused an HTTP/1 connection |

A cache hit, or a request refused before an origin was chosen, is not attributed to any origin.

**Client connections**

| Series | Meaning |
|---|---|
| `paced_tcp_connections_active` | Open TCP connections |
| `paced_tcp_connections_total` | Accepted TCP connections |
| `paced_tcp_connections_rejected_total` | TCP connections refused at `max_connections` |
| `paced_quic_connections_active` | HTTP/3 connections in use |
| `paced_quic_connections_total` | Accepted HTTP/3 connections |
| `paced_quic_accept_errors_total` | Recoverable errors while accepting HTTP/3 connections |
| `paced_tls_handshake_failures_total` | Failed TLS handshakes over TCP, not counting shutdown |
| `paced_protocol_errors_total` | Protocol violations, labeled `http1`, `http2` or `http3` |

TCP series exclude HTTP/3 and the metrics endpoint. HTTP/3 series exclude unfinished handshakes. Error responses from your application and ordinary disconnects do not count as protocol errors.

**The gateway itself**

| Series | Meaning |
|---|---|
| `paced_build_info` | Always 1, with the crypto library as a label |
| `paced_access_log_dropped_total` | Log entries lost because the queue was full |
| `paced_access_log_write_failures_total` | Log entries in batches that failed to write |

The `site` label is the first name in that site's `hosts`, or `_default` for unmatched hosts. Request paths, unknown host names and client addresses never become labels, so clients cannot inflate the number of series.

## Access log fields

Each handled request appends one JSON object on its own line.

```json
{"time_ms":1798607632049,"site":"localhost","method":"GET","path":"/api/x","protocol":"HTTP/1.1","status":502,"duration_us":1650,"prefix":"/api","upstream":1,"reused":false,"cache_hit":false,"bytes_sent":171,"body_bytes_sent":21,"relayed":false,"aborted":false}
```

| Field | Meaning |
|---|---|
| `time_ms` | Completion time in Unix milliseconds |
| `site` | Same value as the metric label |
| `method`, `path`, `protocol` | The request as received. Methods are cut at 32 bytes and paths at 2048 bytes. |
| `status` | Response status. 0 means the request was aborted before any response headers. |
| `duration_us` | Duration in microseconds |
| `prefix`, `upstream` | Proxy route and position of the origin. Empty and 0 if no origin was used. |
| `reused` | Whether an origin connection was reused |
| `cache_hit` | Whether the proxy cache answered |
| `aborted` | Whether the request ended abnormally |
| `client_ip` | Address of the direct peer, only with `log_client_ip = true` |

Headers, query strings and bodies are never logged. `client_ip` always shows the direct peer rather than a forwarded header. Paths can still contain sensitive values, so restrict who may read the file and keep it outside any served directory.

On Linux, macOS and FreeBSD, proxied requests that use cleartext HTTP/1.1 on both sides carry three more fields.

| Field | Meaning |
|---|---|
| `bytes_sent` | Response bytes accepted by the client's TCP connection, including headers |
| `body_bytes_sent` | Body bytes only |
| `relayed` | Whether the response was forwarded while it arrived |

For these requests the duration ends when the client's response is written. For all others it ends when the gateway's handler finishes. The counts do not prove that the client received the data.

Connections that fail earlier, for example in the TLS handshake or while parsing the request, produce no entry.

## How the log is written

A background thread writes the log so that requests do not wait for the disk. It collects entries for up to 10 ms, or until half the queue is full, with an upper limit of 512 entries per early write. If the queue fills up, new entries are dropped and counted in `paced_access_log_dropped_total`. Raise `queue_capacity` if you see that happen.

A normal shutdown writes all remaining entries but does not force them to disk with `fsync`.

The gateway keeps its log file open. After rotating the file, restart the gateway to start a new one.
