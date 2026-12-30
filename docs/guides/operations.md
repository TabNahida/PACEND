# Operate a running service

[简体中文](operations.zh.md) · [Documentation](../README.md)

## Select the right control path

| Started with | SIGHUP | Configuration change |
|---|---|---|
| `pacend -c FILE` | Reload certificates | Restart the foreground service |
| `paced run -c FILE` or `pacend run -c FILE` | Reload certificates | Check TOML and restart |
| `pacend --nginx` or `nginx` | Start a new serving generation | Check and send `-s reload` |

Signals in the table apply to Unix. On Windows, press Ctrl+C to stop PACED, validate with `.\paced.exe check -c static.toml` and restart with `run`.

Send SIGHUP only to a TLS-enabled gateway. A build without TLS can exit on this signal.

For a compatibility build, use the same prefix, configuration and global directives as at startup. Substitute the actual prefix in both commands.

```sh
pacend --nginx -p /srv/pacend -c conf/nginx.conf -t &&
  pacend --nginx -p /srv/pacend -c conf/nginx.conf -s reload
```

- A successful signal only confirms delivery. Check the error log and request a changed route over a new connection. On startup failure the previous generation keeps serving. Restart for changes to `pid`, `daemon` or `error_log`.
- After rotating logs, send `-s reopen`. Both `-s quit` and `-s stop` begin shutdown. A second stop during draining can kill remaining children.
- Verify that the service can read keys and site files and write logs and the PID file. Check the actual account after privilege changes. When started as root with `user` configured, the serving child binds ports and loads certificates before dropping privileges. It must still read site files and reopen logs as that user. A non-root start ignores `user` with a warning.

## Match logs to requests

Compatibility mode supports `log_format`, combined, multiple `access_log` destinations, conditions, overrides and `off`. Internal redirects produce one record for the initial path. A full asynchronous queue drops new records with a warning. Error log levels do not filter messages yet.

The TOML gateway uses JSONL. Confirm `LogsDirectory` ownership when running the [systemd unit](../../gateway/pacend.service) with DynamicUser. Allow time for `drain_timeout_ms` before systemd kills the process.

## Read the counters

Keep administrative endpoints on loopback or restrict access. In [the sample](../../conf/nginx.conf), `/status` uses `pacend_status`. `workers` counts threads, `requests` counts observed requests, `active` is a gauge, and `accepted` and `rejected` are connection counters. QUIC has `quic_active` and `quic_accepted`. A replacement process starts with fresh counters.

For TOML, see the [metric dictionary](../../gateway/README.md) and [probe tutorial](../../gateway/tutorial.md). Probe an actual upstream route in addition to checking gateway health.
