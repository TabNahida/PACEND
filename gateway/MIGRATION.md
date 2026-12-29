# 从 paced 1.4.1 迁移到 PACEND / Migrating from paced

基线为 [PACE v1.4.1 的应用源码](https://github.com/TabNahida/PACE/tree/bf7ff8c4e3d885476eb7c4645b813eb08d428f20/apps/paced)。
保留 TOML 输入，无需转换成 nginx.conf。默认集成版同时提供两套入口，按子命令选择。独立归档仅提供 TOML 网关。

Keep the TOML file and its resource tree intact. The default integrated executable also handles nginx.conf via
`pacend -t -c nginx.conf` and `pacend -c nginx.conf`. Standalone archives expose only the gateway commands.

| 原部署 / Old | 新部署 / New |
|---|---|
| `paced check -c FILE` | `pacend check -c FILE` |
| `paced run -c FILE` | `pacend run -c FILE` (foreground) |
| `paced --version` | `pacend --version` reports the application version and crypto backend |
| `paced --features` | `pacend --features` reports the application in `version`, PACE in `pace_version`, plus `gateway_only`, `features`, `crypto` |
| `/usr/local/bin/paced`, `paced.service` | `/usr/local/bin/pacend`, `pacend.service` |
| `/etc/pace/pace.toml` | `/etc/pacend/pace.toml` in the sample unit |
| `/var/log/paced/access.jsonl` | `/var/log/pacend/access.jsonl` with `LogsDirectory=pacend` enabled |
| Prometheus `paced_*`, JSONL | 1:1, same fields, units, labels, buckets, query stripping and opt-in client IP |

退出码不变。成功为 0，配置、绑定或运行失败为 1，命令格式错误为 2。Glaze 的语法错误消息与 toml++ 不同。
Exit codes remain 0 for success, 1 for configuration or runtime errors and 2 for usage errors.
Match exit status instead of parser diagnostics. Update scrape job or log collector paths if they include the service name.
The default listener and origin addresses in both examples are loopback only.

## 配置对应表 / Settings

All names below retain their scopes, defaults and units. Paths resolve beside the TOML file.
See [English](README.md) or [中文](README.zh.md) for limits, security settings and the metric dictionary.
Unknown settings fail validation. Use full or integrated for DNS, TLS, HTTP/2 and HTTP/3.
These packages offer OpenSSL or HTTP/1 only. Recheck requirements before replacing a custom
AWS-LC, OpenSSL 4, Botan or io_uring build.

| Scope | Unchanged keys | PACEND / PACE |
|---|---|---|
| root | listen, workers, max_connections, max_requests_per_connection, max_request_bytes, accept_timeout_ms, request_timeout_ms, send_timeout_ms, drain_timeout_ms, http3 | HTTP listeners and run options |
| [tls], [site.tls] | certificate, key | TLS identities and SNI |
| [[site]] | hosts | exact/wildcard sites, default 404 |
| [[site.files]] | prefix, directory, index, max_file_bytes, cache_bytes, cache_control | static files |
| [[site.proxy]] | prefix, upstreams, balance, strip_prefix, preserve_host, upstream_authority, forwarded, trusted_proxies, upstream_ca | reverse proxy |
| [[site.proxy]] | max_connections, max_idle_connections, max_tunnels, max_response_bytes, relay_threshold, cache_bytes | pools, tunnels, relay, cache |
| [[site.proxy]] | timeout_ms, idle_timeout_ms, fail_timeout_ms, stream_idle_timeout_ms, stream_timeout_ms, tunnel_idle_timeout_ms, tunnel_timeout_ms | deadlines in ms |
| [observability] | listen, access_log, queue_capacity, log_client_ip | gateway observer, loopback admin and asynchronous JSONL |

## 切换与回滚 / Deployment

1. 核对归档校验和及运行库，解压后在新目录测试。Check the SHA-256 sidecar, inspect
   `manifest.json` for runtime requirements and run `./pacend --features`. Try [static.toml](static.toml)
   and [pace.toml](pace.toml) separately as described in the manual.
2. 保留旧服务和配置备份。Copy the old configuration tree, including public files, certificates and CA files,
   to a fresh `/etc/pacend`. Preserve relative paths and key permissions. Review absolute paths and log ownership.
   Use a supplementary group for private keys. Run `./pacend check -c /etc/pacend/pace.toml` before stopping the old service.
   This does not bind, connect to origins or create the log.
3. 在新服务中核对动态用户权限和停机超时。Install the binary and [unit](pacend.service) at the new paths.
   Review DynamicUser permissions, LogsDirectory and TimeoutStopSec. Run `systemctl daemon-reload`,
   `systemctl stop paced`, then `systemctl start pacend`. Confirm real requests, metrics and logs before
   changing boot enablement. SIGHUP reloads certificates only. Restart for TOML changes.
4. 回滚时先停新服务。If validation fails, stop pacend and restart paced using the untouched old tree.
   SIGINT and SIGTERM drain pending requests.

## 验收 / Acceptance

The source tests in `tests/gateway/pacend.py` cover the schema, both examples, tutorial, protocol negotiation,
reload rollback, proxy and relay behavior, observation, logging and shutdown. `tests/gateway/pacend_systemd.py`
exercises the unit in a disposable systemd guest. `scripts/check_gateway_standalone.sh` and
`scripts/check_gateway_bundle.sh` test the installed-library build and extracted archive.
`benchmarks/run_gateway_matrix.sh` compares the old and new executables against the same origin.
