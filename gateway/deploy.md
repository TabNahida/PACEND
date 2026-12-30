# Run as a systemd service

[简体中文](deploy.zh.md) · [TOML reference](README.md) · [Metrics and logs](observability.md)

The Linux archives include ready-made systemd units. Each runs the server in the foreground under an account without special privileges, checks the configuration before starting, and restarts the server if it fails.

| Unit | Archive | Reads | Needs |
|---|---|---|---|
| `paced.service` | PACED | `/etc/paced/pace.toml` | A recent systemd |
| `pacend.service` | PACEND | `/etc/pacend/pace.toml` | A recent systemd |
| `pacend-el7.service` | PACEND | `/etc/pacend/nginx.conf` | Works with systemd 219 on CentOS 7 |

The first two run a TOML gateway. The third runs an Nginx configuration and suits newer distributions too.

## Install a TOML gateway

These steps use PACED. For PACEND, replace `paced` with `pacend` in every path and command.

**Step 1** · Install the program and your configuration. Copy the directories that the configuration refers to as well, because their paths start at the TOML file.

```sh
sudo install -m 755 paced /usr/local/bin/paced
sudo mkdir -p /etc/paced
sudo cp pace.toml /etc/paced/
sudo cp -R public /etc/paced/
```

**Step 2** · Check the installed files, then add the unit and start it.

```sh
/usr/local/bin/paced check -c /etc/paced/pace.toml
sudo cp paced.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now paced
```

**Step 3** · Confirm that the service is running and read its messages.

```sh
systemctl status paced
journalctl -u paced -n 20
```

The bundled `pace.toml` is a proxy example that expects origins on ports 9001 and 9002. Replace it with your own configuration before you rely on the service.

## What the service account can access

The unit uses `DynamicUser`, so systemd creates a temporary account while the service runs. That account is not root, which has a few consequences.

- **Files** · It must be able to read the configuration and every served directory. Home directories are hidden from it, so keep files elsewhere.
- **Ports** · It cannot open ports below 1024. Listen on a higher port, such as 8080.
- **Private keys** · Do not make a key readable for everyone. Give it to a dedicated group, make it readable for that group only, and add `SupplementaryGroups=` with the group name to the unit.

## Keep access logs

Most of the file system is read-only for the service. To write an access log, remove the `#` from the two `LogsDirectory` lines in the unit. systemd then creates `/var/log/paced` with the right owner. Point the configuration there.

```toml
[observability]
access_log = "/var/log/paced/access.jsonl"
```

## Reload and stop

- **Configuration changes** · Run `check`, then `systemctl restart paced`.
- **Renewed certificates** · Remove the `#` from the `ExecReload` line once, then use `systemctl reload paced`. The journal shows whether the new certificate was accepted. If it was not, the old one stays in use. Do not do this with a `minimal` build. It has no TLS and exits on this signal.
- **Stopping** · Active requests may finish within `drain_timeout_ms`. Keep `TimeoutStopSec` in the unit higher than that, or systemd ends the process first. The defaults are 30 and 45 seconds.

## Run an Nginx configuration

`pacend-el7.service` starts `pacend -c /etc/pacend/nginx.conf` under a fixed account named `pacend`. Create the account first, then install the files.

```sh
sudo useradd --system --user-group --shell /sbin/nologin pacend
sudo install -m 755 pacend /usr/local/bin/pacend
sudo mkdir -p /etc/pacend
sudo cp -R conf/. /etc/pacend/
sudo cp pacend-el7.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl start pacend-el7
curl -fsS http://127.0.0.1:8080/health
```

The last command should print `ok`. If your own configuration needs a [compatibility level](https://pacend.tab.homes/reference/nginx/#compatibility-levels), add the same `--compat-level` option to both the `ExecStartPre` and `ExecStart` lines of the unit. Because this is foreground mode, the configuration must not contain `user`, `pid` or `error_log`, and ports must be 1024 or higher, as in the bundled sample. To replace an existing Nginx service that uses those directives, follow the [migration guide](https://pacend.tab.homes/migration/nginx/).
