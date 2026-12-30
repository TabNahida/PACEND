# PACED · TOML gateway reference

[简体中文](README.zh.md) · [Migration from paced](MIGRATION.md) · [Proxy and metrics tutorial](tutorial.md)

On Windows x64, choose full (default) or minimal. Unzip the package and check `pace_version` with `.\paced.exe --features` in PowerShell. The v0.1.0-alpha.2 archives use PACE 1.4.1 and require `workers = 1` on Windows. Builds with PACE 1.5.0-alpha.1 support multiple TCP workers. The first worker accepts connections and can hand them to a less loaded worker before the first I/O. Automatic HTTP/3 stays on the first worker on Windows. See [PACE #154](https://github.com/TabNahida/PACE/issues/154).

On Unix the standalone executable is `paced`. In an integrated archive use `./pacend` instead of `./paced` below. Integrated archives also include `nginx` and `openresty` symlinks. Validate with `./pacend -t -c conf/nginx.conf` and start with `./pacend -c conf/nginx.conf`. For the Lua example use `conf/openresty.conf`.

From an unpacked distribution run the following commands. Open http://127.0.0.1:8080/ and stop with Ctrl+C.
For the proxy example, start two origins on ports 9001 and 9002, substitute `pace.toml` for `static.toml`
and request http://localhost:8080/api/ with Host set to localhost.

```sh
./paced --version
./paced --features
./paced check -c static.toml
./paced run -c static.toml
```

From the PACEND source root, build with `xmake f -y -m release --gateway_profile=full` and
`xmake build pacend`. Use `minimal` for HTTP/1 only. On Unix the default `integrated` also accepts nginx.conf.
The profiles share one Glaze TOML reader and use the installed PACE library.
Use `python3 scripts/package_gateway.py PATH_TO_BINARY` for a standalone archive with a SHA-256 sidecar.

## Configuration

- Set `listen` to one numeric address and port, such as `127.0.0.1:8080` or `[::1]:8080`.
  Ports range from 1 to 65535. Wildcards may listen on both IPv4 and IPv6.
  `workers` defaults to 1 (range 1–256). Keep the default with the older Windows packages. `max_requests_per_connection` defaults to 1000 (1–10000000)
  and applies to each HTTP/1, HTTP/2 or HTTP/3 connection.
- Each `[[site]]` needs a nonempty array of `hosts` and at least one route. Use exact names,
  IP addresses or patterns like `*.example.com`, without ports. Unmatched hosts reach an
  empty default site (404). TLS requests outside the certificate coverage may receive 421 first.
- Each `[[site.proxy]]` needs a `prefix` and a nonempty array of `upstreams` URLs.
  The longest whole-segment prefix wins. `strip_prefix` defaults to false. Set `balance` to
  `round_robin` (default) or `least_connections`. Per worker and upstream, `max_connections`
  defaults to 64 (1–1000000). The idle pool defaults to the smaller of that limit and 16.
  `timeout_ms` defaults to 30000 (1–86400000) for buffered exchanges or streamed response
  headers. Response caching is off by default.
- Each `[[site.files]]` needs a `prefix` and `directory`. Publish only small public files.
  Reads are synchronous with an 8 MiB default limit per file. Relative paths start at the
  directory containing the configuration.
- Use the full or integrated build for DNS, HTTPS and HTTP/2.
  To serve HTTPS, add `[tls]` before the first site. Set `certificate` and `key` to the PEM
  chain and unencrypted private key paths. Override both for a site in `[site.tls]`.
  Without a top-level TLS table the listener serves cleartext HTTP.

## Resource limits and upstreams

Set listener options **before** any table. Times are integer milliseconds from 1 to 86400000.
Explicit byte limits are 1–2147483647. Cache budgets also accept 0, the default.

| Listener option | Default | Meaning |
|:--|:--|:--|
| `max_connections` | unlimited | TCP connections across workers, up to 10000000. Excludes QUIC. |
| `max_request_bytes` | 1 MiB buffered, unlimited streamed | Set one limit on received bodies, including streamed uploads. |
| `accept_timeout_ms` | 5000 | TCP classification, TLS handshake if enabled and first request head |
| `request_timeout_ms` | 300000 | Time to receive the request |
| `send_timeout_ms` | 60000 | Time without progress on a response write |
| `drain_timeout_ms` | 30000 | Time to finish pending requests on shutdown |
| `http3` | false | Requires `full` or `integrated` with `[tls]`. Also opens UDP on the TCP port and advertises h3 via Alt-Svc. |

Use these settings inside the corresponding `[[site.proxy]]` table. Pool and tunnel capacities
apply separately to each worker and upstream.

| Proxy option | Default | Meaning |
|:--|:--|:--|
| `max_idle_connections` | min(16, max_connections) | Number of idle connections retained, 0 to `max_connections` |
| `max_tunnels` | 32 | Concurrent upgrade handshakes and tunnels, 0–1000000. Zero rejects upgrades. |
| `relay_threshold` | 0 | Set to `131072` to relay known-length 200 replies of at least 128 KiB for bodyless GETs on uncached direct plain HTTP/1.1 routes on POSIX. Truncation after commitment closes the connection. Zero keeps buffering |
| `max_response_bytes` | 8388608 | Upstream body limit. A failure after headers have been sent interrupts the stream. |
| `idle_timeout_ms` | 30000 | Discard older idle connections before reuse |
| `fail_timeout_ms` | 1000 | Passive cooldown for a failing upstream |
| `stream_idle_timeout_ms`, `tunnel_idle_timeout_ms` | 60000, 300000 | Inactivity after a streamed response head or tunnel handshake |
| `stream_timeout_ms`, `tunnel_timeout_ms` | unlimited | Absolute lifetime of a stream or tunnel, even while active |
| `preserve_host` | false | Pass the original Host instead of the upstream authority |
| `upstream_authority` | unset | Set a fixed upstream Host or :authority, e.g. `"backend:8080"`. Incompatible with `preserve_host = true`. The dial address and TLS verification name stay unchanged |
| `forwarded` | `"none"` | Strip incoming identity fields. Generate `"forwarded"`, `"x_forwarded"` or `"both"` if selected. |
| `trusted_proxies` | no trusted peers | Nonempty CIDR list, only with forwarding enabled. Keep and extend the selected fields from these peers only. |
| `upstream_ca` | system roots | PEM trust file for TLS upstreams, relative to the TOML file. Restart after changes. |
| `cache_bytes` | 0 | Shared cache budget for eligible public GET responses on this mount |

For WebSocket, SSE and streamed uploads, use a normal proxy mount. A TLS upstream can use
`https://` and an optional private CA. Leave `trusted_proxies` unset when clients connect directly.
Both `full` and `integrated` support HTTP/2 and HTTP/3 together.
For example, use your own certificate files with this configuration.

```toml
listen = "127.0.0.1:8443"
http3 = true
max_request_bytes = 10485760

[tls]
certificate = "certs/chain.pem"
key = "certs/key.pem"

[[site]]
hosts = ["app.example.com"]

[[site.proxy]]
prefix = "/"
upstreams = ["https://127.0.0.1:9443"]
upstream_ca = "certs/origin-ca.pem"
forwarded = "x_forwarded"
```

For `[[site.files]]`, set `index` (default `"index.html"`, empty disables directory indexes),
`max_file_bytes` (default 8388608), `cache_control` (default `"no-cache"`, empty omits the header)
and `cache_bytes` (default 0). The local cache is independent of the outgoing Cache-Control field.
Both cache types have a maximum lifetime of 60 seconds and a 1 MiB object limit. Cached files can
remain visible after edits or removal. Cache budgets cover entries, not total process memory.

## Metrics and access logs

Both outputs are off by default. Place this optional table after the top-level
settings and before the first site. For metrics only, keep just `listen`.
For logs only, omit the table's `listen`.

```toml
[observability]
listen = "127.0.0.1:9090"
access_log = "access.jsonl"
queue_capacity = 4096
log_client_ip = false
```

The admin listener runs on a separate context, accepts at most 32 TCP connections
and requires a different port on `127.0.0.1` or `[::1]`. A bind failure stops startup.
It has no authentication. Keep it local and out of public proxy routes.

```sh
curl http://127.0.0.1:9090/healthz
curl http://127.0.0.1:9090/metrics
```

`/healthz` returns `ok` while the admin listener is serving. It does not check origins.
`/metrics` serves Prometheus text. Scrapes are independent of application traffic.
The site label is the first normalized name in the configuration or `_default`.
Upstream labels add the configured prefix and the one-based upstream index in that
mount. Request paths, arbitrary Host values and client addresses never become labels.

| Series | Meaning |
|:--|:--|
| `paced_tcp_connections_active`, `paced_tcp_connections_total`, `paced_tcp_connections_rejected_total` | Open and admitted application TCP connections and refusals due to capacity. Excludes QUIC and the admin listener. |
| `paced_build_info{crypto="…"}` | Primary crypto provider of this executable, value 1 |
| `paced_upstream_connections_open`, `paced_upstream_connections_idle`, `paced_upstream_connections_created_total` | HTTP/1 connections held, idle and successfully established across workers for each upstream. Open includes idle. An idle socket remains counted until checked out or discarded. |
| `paced_quic_connections_active`, `paced_quic_connections_total`, `paced_quic_accept_errors_total` | Active and cumulative QUIC connections admitted to HTTP/3, and recoverable accept errors surfaced by the listener. Excludes pending handshakes and silently discarded packets. |
| `paced_tls_handshake_failures_total` | Failed TCP TLS handshakes outside graceful shutdown |
| `paced_protocol_errors_total{protocol="http1"}` | Labels are `http1`, `http2` or `http3`. HTTP/1 parser and size rejections, HTTP/2 and HTTP/3 protocol errors on streams and connections. Application response codes and normal peer disconnects are excluded. |
| `paced_requests_total`, `paced_requests_active`, `paced_aborted_total` | Completed handlers by status class, active handlers and exceptional exits |
| `paced_request_duration_seconds` | Cumulative histogram with buckets from 100 µs to 10 s and +Inf |
| `paced_upstream_requests_total`, `paced_upstream_requests_active`, `paced_upstream_aborted_total`, `paced_upstream_request_duration_seconds` | The same handler measurements attributed to the selected upstream. No peer is attributed to a cache hit or refusal before selection. |
| `paced_cache_hits_total`, `paced_upstream_reuses_total` | Proxy cache hits and HTTP/1 upstream connection reuse on the final attempt |
| `paced_access_log_dropped_total`, `paced_access_log_write_failures_total` | Records lost before enqueue and records in batches with write or flush errors |

Use `histogram_quantile(0.99, sum by (le, site) (rate(paced_request_duration_seconds_bucket[5m])))`
for an estimate of the p99 per site. Counters are in-memory and reset on restart.

The access log appends one JSON object per handled request. Each entry includes
Unix completion time in milliseconds, site, method (32 bytes), original path (2048 bytes),
protocol, status, handler duration in microseconds, prefix, upstream index (0 when
unassigned), connection reuse, cache hit and abort flags. The log omits headers,
query, body and client IP by default. `log_client_ip = true` adds the socket peer,
independent of forwarded headers. Paths can contain sensitive information. Keep logs
outside served directories and restrict file permissions.

Direct plain HTTP/1.1 proxy requests on POSIX are timed through downstream write completion or abort.
Their records include `bytes_sent` (final response bytes accepted by TCP, including headers and partial
writes, excluding 1xx), `body_bytes_sent` (payload without chunk framing or trailers) and `relayed`
(whether bounded relay started). Accepted writes do not guarantee delivery. Other paths omit these
fields and stop timing at site handler exit. An abort before a response head uses status 0. Parser failures, admission
rejections and TLS failures before site dispatch do not generate access records.
The log queue accepts 1–65536 pending records. At startup pacend reserves space for
two batches so workers can fill one while the writer drains the other. The writer
waits up to 10 ms to coalesce entries. It wakes early at half the queue capacity
(rounded down, minimum 1, maximum 512). After an empty window it sleeps until the
next entry or shutdown. On overflow new entries
are dropped. On normal shutdown the writer drains and flushes without an fsync.
`check` does not create files. `run` needs a writable file.
Under systemd, enable the sample's `LogsDirectory` and set `access_log` to
`/var/log/pacend/access.jsonl`. Restart to reopen a rotated file.

## Validation and shutdown

`check` validates configuration, directories, certificates and compiled features without binding
a port or contacting upstreams. Unknown fields, duplicate hosts and invalid settings fail with
a nonzero exit code. `run` also detects bind errors. On POSIX with TLS enabled, SIGHUP reloads certificates only,
retaining the previous set on failure. Restart after editing TOML. SIGTERM or Ctrl+C drains
in-flight requests for up to 30 seconds by default.

On CentOS 7 with systemd 219, the Linux **PACEND integrated** archive includes `pacend-el7.service` for the Nginx configuration. Create a dedicated system user and group named `pacend`. Install the executable at `/usr/local/bin/pacend`, put the contents of `conf/` in `/etc/pacend/` and grant the account read access. Use a foreground configuration and an unprivileged port, as in the bundled example. Install the unit under `/etc/systemd/system/`, run `systemctl daemon-reload` and `systemctl start pacend-el7`, then check `curl -fsS http://127.0.0.1:8080/health`. The TOML units below require newer systemd features.

The standalone unit `paced.service` uses `/usr/local/bin/paced` and `/etc/paced/pace.toml`. Use `paced` for its log directory and service commands.

The integrated `pacend.service` unit expects `/usr/local/bin/pacend` and `/etc/pacend/pace.toml`.
It checks the configuration before starting and runs as a dynamic user on an unprivileged port.
Keep files outside home directories and grant that account read access. For private keys use a
dedicated group via `SupplementaryGroups=` and restrict key access to that group. Keep
`TimeoutStopSec` above the configured drain timeout. Only uncomment `ExecReload` for a TLS
deployment. Then `systemctl reload pacend` sends SIGHUP. A build without TLS exits on this signal.
Check the journal for the result of the certificate reload.

Run `python3 tests/gateway/pacend.py /path/to/paced` for a minimal build. Append `--tls` for a
TLS build and use Python linked with OpenSSL. The macOS system LibreSSL 2.8.3 client failed
PACE's TLS 1.2 EMS and secure renegotiation checks in local testing.
Add `--http2` to check HTTP/2 frame rejections. With aioquic 1.10.0 installed, `--http3 --aioquic` also checks active QUIC connections and HTTP/3 errors. Add `--http3` for a build with HTTP/3. Add `--curl /path/to/curl` to verify negotiated HTTP/2
and, when selected, HTTP/3 with a curl build supporting those protocols.
