# Migrate from paced 1.4.1

[简体中文](MIGRATION.zh.md) · [Gateway manual](README.md)

Keep the TOML and resource tree from [PACE v1.4.1](https://github.com/TabNahida/PACE/tree/bf7ff8c4e3d885476eb7c4645b813eb08d428f20/apps/paced). Both standalone profiles accept TOML. Integrated builds also accept `pacend -t -c nginx.conf` and `pacend -c nginx.conf`.

To keep the `paced` command, choose `full` or `minimal`. Validate the existing configuration with `./paced check -c FILE` in a new directory. Check the path `/etc/paced/pace.toml` in `paced.service` and stop the old service before switching. The table and steps below describe a migration to the integrated `pacend`.

| Old deployment | New deployment |
|---|---|
| `paced check -c FILE` | `pacend check -c FILE` |
| `paced run -c FILE` | `pacend run -c FILE` |
| `paced --version` | `pacend --version` reports application version and crypto backend |
| `paced --features` | `pacend --features` → `version`, `pace_version`, `gateway_only`, `features`, `crypto` |
| `/usr/local/bin/paced`, `paced.service` | `/usr/local/bin/pacend`, `pacend.service` |
| `/etc/pace/pace.toml` | `/etc/pacend/pace.toml` |
| `/var/log/paced/access.jsonl` | `/var/log/pacend/access.jsonl` (`LogsDirectory=pacend`) |

Exit codes are 0 for success, 1 for configuration or runtime failure and 2 for usage errors. Match exit status because Glaze and toml++ report syntax errors differently. Prometheus `paced_*` and JSONL keep their units, labels, buckets, fields, query stripping and opt-in client IP. Update collector paths containing the service name.

## Settings

Names, defaults, scopes and units are preserved. Unknown keys fail validation. Paths resolve beside the TOML file. Use full or integrated for DNS, TLS, HTTP/2 and HTTP/3. Check requirements separately for custom AWS-LC, OpenSSL 4, Botan or io_uring builds.

| Scope | Unchanged keys | Purpose |
|---|---|---|
| root | listen, workers, max_connections, max_requests_per_connection, max_request_bytes, accept_timeout_ms, request_timeout_ms, send_timeout_ms, drain_timeout_ms, http3 | HTTP listeners and run options |
| [tls], [site.tls] | certificate, key | TLS identities and SNI |
| [[site]] | hosts | exact/wildcard sites, default 404 |
| [[site.files]] | prefix, directory, index, max_file_bytes, cache_bytes, cache_control | static files |
| [[site.proxy]] | prefix, upstreams, balance, strip_prefix, preserve_host, upstream_authority, forwarded, trusted_proxies, upstream_ca | reverse proxy |
| [[site.proxy]] | max_connections, max_idle_connections, max_tunnels, max_response_bytes, relay_threshold, cache_bytes | pools, tunnels, relay, cache |
| [[site.proxy]] | timeout_ms, idle_timeout_ms, fail_timeout_ms, stream_idle_timeout_ms, stream_timeout_ms, tunnel_idle_timeout_ms, tunnel_timeout_ms | deadlines in ms |
| [observability] | listen, access_log, queue_capacity, log_client_ip | gateway observer, loopback admin and asynchronous JSONL |

## Cutover and rollback

1. Verify the archive checksum and the runtime dependencies in `manifest.json`. Check `./pacend --features` and try [static.toml](static.toml) and [pace.toml](pace.toml) separately on loopback.
2. Keep the old service intact. Copy the tree to `/etc/pacend`, retaining relative paths and permissions for files, certificates and CA roots. Check absolute paths and key groups. Run `./pacend check -c /etc/pacend/pace.toml`. It does not bind, open logs or connect to origins.
3. Install the program and `pacend.service` unit. Review DynamicUser, LogsDirectory and TimeoutStopSec. Run `systemctl daemon-reload`, `systemctl stop paced` and `systemctl start pacend` in order. Check responses, logs and metrics before changing boot enablement.
4. Restart for TOML changes. Use SIGHUP only for TLS certificate reloads. SIGINT and SIGTERM drain requests. To roll back, stop pacend and start paced with the original files.

## Acceptance tests

In the source tree, `tests/gateway/pacend.py` covers configuration, examples, protocols, rollback, proxying, metrics, logs and shutdown. Use `tests/gateway/pacend_systemd.py` in a disposable systemd guest, `scripts/check_gateway_standalone.sh` for installed PACE, `scripts/check_gateway_bundle.sh` for the archive and `benchmarks/run_gateway_matrix.sh` for paired comparisons.
