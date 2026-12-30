# Run, reload and watch

[简体中文](operations.zh.md) · [Documentation](../README.md)

This guide covers daily work with a running server: changing its configuration, renewing certificates, rotating logs and reading its counters. What you do depends on how the server was started.

## Find your way of running

| Started with | After editing the configuration | After renewing certificates |
|---|---|---|
| `pacend -c FILE` | Restart | Send `SIGHUP` |
| `paced run -c FILE` or `pacend run -c FILE` | Restart | Send `SIGHUP` |
| `nginx` or `pacend --nginx` | `-s reload` | `-s reload` |

Only the last form, called [service mode](../pacend/README.md), can load a new configuration without stopping. For the others, check the file and then restart.

Two exceptions apply to `SIGHUP`. A `minimal` PACED build has no TLS and exits when it receives the signal. Windows has no such signal, so stop PACED with Ctrl+C and start it again.

## Reload in service mode

Use the same prefix and configuration as at startup, because they identify the running server. Replace `/srv/pacend` with yours.

```sh
./nginx -t -p /srv/pacend -c conf/nginx.conf &&
  ./nginx -p /srv/pacend -c conf/nginx.conf -s reload
```

If the server was started with `--compat-level`, add the same option to the `-t` command. Otherwise the check is stricter than the reload itself, which always uses the level from startup.

The new configuration starts in a separate process. Once it is ready, it takes over new connections, and the old process finishes its requests and exits. During that time both use memory.

**The reload command succeeds even if the new configuration cannot start.** It only delivers the signal. In that case the old configuration keeps running and at the default level the error log contains `reload failed, keeping previous configuration`. Check the log after each reload and request a page that you changed.

Changes to `pid`, `daemon` and `error_log` need a full restart.

On `main` after Alpha 3, the service logs messages at or above the level in `error_log`. From lowest to highest these are `debug`, `info`, `notice`, `warn`, `error` (default), `crit`, `alert` and `emerg`. For example, `error_log logs/error.log notice;` includes successful reloads. The default records failed reloads only. Configuration checks and compatibility warnings stay visible regardless of the threshold.

## Reload a certificate

For a server that runs in the foreground, send the signal to its process, for example with `kill -HUP PID`. PACED prints `certificates reloaded` on success. If the new files are invalid, the old certificate stays in use. Open a new connection to verify, because existing ones keep the old certificate.

## Stop

Ctrl+C, `SIGTERM` and `-s quit` all let active requests finish. The time limit is `worker_shutdown_timeout` in an Nginx configuration and `drain_timeout_ms` in TOML. If you use a service manager, give it a longer limit than that, or it ends the process early.

`-s stop` also begins with a normal shutdown. Sending it a second time ends the remaining processes at once.

## Rotate logs

In service mode, rename the file and then ask for a new one.

```sh
mv /srv/pacend/logs/access.log /srv/pacend/logs/access.log.1
./nginx -p /srv/pacend -c conf/nginx.conf -s reopen
```

A gateway running TOML keeps writing to the renamed file until you restart it.

Access logs are written in the background. If the disk cannot keep up, new entries are dropped instead of slowing down requests. Service mode logs a warning when the threshold allows it. With TOML, the [metrics](../../gateway/observability.md) count them.

## Permissions

If you start service mode as root and set `user`, the server opens its ports and reads the certificates as root and then switches to that user. This user must be able to read the site files and write the logs. With a non-root master, `user` fails by default. [`--compat-level policy`](../reference/nginx.md#compatibility-levels) allows it with a warning and keeps the existing identity.

Most problems after an installation come from this. Test with the real service account, not your own.

## Watch the server

With an Nginx configuration, `pacend_status` returns counters as JSON. The [sample configuration](../../conf/nginx.conf) offers them at `/status`. Restrict access before you use this on a public site.

```sh
curl http://127.0.0.1:8080/status
```

| Field | Meaning |
|---|---|
| `workers` | Worker threads |
| `requests`, `active` | Requests in total and in progress |
| `accepted`, `rejected` | TCP connections accepted, and refused at the connection limit |
| `quic_accepted`, `quic_active` | HTTP/3 connections in total and open |

The counters start at zero after a restart, and also after a reload because a new process takes over.

A TOML gateway provides [health checks, Prometheus metrics and JSON logs](../../gateway/observability.md) instead. In both cases, also monitor a real request to each important origin. The server can be healthy while an origin is down.
