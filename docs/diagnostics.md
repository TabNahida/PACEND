# Troubleshooting

[简体中文](diagnostics.zh.md) · [Documentation](README.md)

Find your symptom below. Always test with the same program, configuration and account that the service uses, because many problems occur only there. If you ask for help, include the output of `./pacend -v` or `./paced --features`, and remove passwords and keys from any configuration you share.

## The server does not start

| What you see | Cause and solution |
|---|---|
| `unknown or misplaced directive` | PACEND does not know the directive, or it is in the wrong block. [Look it up](reference/nginx.md). |
| The same message for `user`, `pid`, `error_log` or `log_format` | These need [service mode](pacend/README.md). Use `./nginx` instead of `./pacend`. |
| The same message for a TOML file | Use `./pacend run -c FILE`. Without `run`, PACEND expects an Nginx configuration. |
| `To accept this difference, specify --compat-level …` | Since Alpha 3, PACEND rejects settings it cannot apply as written. Remove the line, or allow it with a [compatibility level](reference/nginx.md#compatibility-levels). |
| `unknown_key` | A name in the TOML file is misspelled, a general setting comes after a `[table]`, or you replaced a [fixed table name](../gateway/README.md#how-the-tables-fit-together) such as `site`. |
| `syntax_error` at `[site]` | Repeatable tables need double brackets, as in `[[site]]`. |
| A file, directory or certificate is not found | The path starts [at a different directory](reference/cli.md) than you expect. |
| The check succeeds, but the start fails | The port is in use, or a log or PID directory is missing or not writable. The check does not test these. |
| `workers` is rejected on Windows | Check the [installed version](install.md). Windows builds of Alpha 2 require `workers = 1`. Alpha 3 supports multiple TCP workers. |
| Permission denied for a port | Ports below 1024 need root on many systems. Use a higher one. |

## A change has no effect

- **Foreground and TOML** · A changed configuration needs a restart. `SIGHUP` only reloads certificates.
- **Service mode** · `-s reload` reports success even if the new configuration could not start. Look for `reload failed` in the error log.
- **`no PACEND master owns`** · The command looked for the PID file in the wrong place, or the server is not running. Repeat the `-p` and `-c` options from startup.
- **Old content** · Look for a cache. The gateway and the browser each have one, and the gateway's can keep entries for up to a minute.

## 404 although the file exists

1. Check the host name. A TOML gateway answers 404 for any host not listed in `hosts`. Try `curl -H "Host: your.name"`.
2. Check the route. `location = /health` does not match `/health/`, and the longest prefix wins in TOML.
3. Check the path on disk. [`root` and `alias`](guides/files.md) build it differently.
4. Check for a symbolic link. These are not followed.
5. If the route is a proxy, the 404 may come from the origin. Look at which path the origin received.

For HTTPS, use [curl with `--resolve`](guides/tls.md), so that the host name in the TLS handshake is correct too.

## 502 or 504

A 502 means that the origin could not be reached or sent an invalid response. A 504 means that it took too long.

1. Request the origin directly from the same machine and the same account.
2. If that works, compare the address, port and path with your configuration. The [proxy lesson](tutorial/02-proxy.md) shows how a path changes.
3. For an HTTPS origin, check that its certificate matches the host in the configuration and that the issuing authority is trusted.
4. For an origin addressed by name, check that your build has DNS support. `minimal` does not.

After a failure an origin is skipped for a moment, so a few more 502s can follow even though it is back.

## 500 for one file

Files above 8 MiB cannot be served. With TOML you can raise `max_file_bytes`. For downloads, proxying to another server is the better solution.

## A download ends too early

If the status is 200 but bytes are missing, the origin stopped in the middle of a [streamed response](reference/proxy.md). The status had already been sent at that point. Look at the origin's log, and compare the bytes received with `Content-Length`.

## The server is slower than expected

Look at errors, response sizes and the HTTP version in use before you change buffer settings. The [performance page](performance.md) explains how to compare two configurations fairly.
