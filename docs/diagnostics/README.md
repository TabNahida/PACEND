# Troubleshooting

[简体中文](README.zh.md) · [Documentation](../README.md)

Start with the exact executable, service account and working directory used in production. Record `pacend --features` and the [command line](../reference/cli.md). Remove secrets before sharing configuration or logs.

## Startup and reload

| Symptom | First check |
|---|---|---|
| TOML reported as an unknown directive | Use `pacend check -c FILE`. A binary named `nginx` selects compatibility mode. |
| Missing include or certificate | Check `-p` and the directory of the main config. TOML paths are relative to its file. |
| Validation passes but startup fails | Check TCP and UDP port ownership, log permissions and PID directory. Validation does not bind. |
| `no PACEND master owns` | Match the PID path and prefix to the live master. A stale PID file cannot authorize a signal. |
| Old response after SIGHUP | Check [which entry point reloads configuration](../guides/operations.md) and the error log for a failed replacement. |

## Request path

1. For 404, send the configured Host explicitly. Check the selected site, exact locations and the resolved file path. For TLS use [curl with --resolve](../guides/tls.md) to exercise SNI too.
2. For 502, reach the origin directly from the gateway host. Check DNS support in the build, the rewritten URI and the upstream CA. Use [the loopback proxy](../tutorial/02-proxy.md) to isolate rewrite behavior.
3. For a short 200 response, compare bytes received to Content-Length. Once [streaming](../reference/proxy.md) has sent headers, upstream failure can close the connection without changing the status.
4. For reduced throughput, check the negotiated protocol, errors, body sizes, logging and CPU placement before tuning buffers. See [paired measurements](../performance/README.md).
