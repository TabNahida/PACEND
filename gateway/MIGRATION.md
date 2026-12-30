# Migrate from paced 1.4.1

[简体中文](MIGRATION.zh.md) · [TOML reference](README.md)

The gateway used to be part of the PACE repository, where the [last version was 1.4.1](https://github.com/TabNahida/PACE/tree/bf7ff8c4e3d885476eb7c4645b813eb08d428f20/apps/paced). It is now released here. Your TOML file works without changes, because all setting names, defaults and units are the same. Metric names and log fields are unchanged too.

What changes is where the files live. You have two options.

| | Stay with `paced` | Move to `pacend` |
|---|---|---|
| Choose it when | You only need the TOML gateway. | You also want Nginx configurations or Lua. |
| Archive | `full` or `minimal` | `integrated` |
| Program | `/usr/local/bin/paced` | `/usr/local/bin/pacend` |
| Service | `paced.service` | `pacend.service` |
| Configuration | `/etc/paced/pace.toml` | `/etc/pacend/pace.toml` |
| Log directory | `/var/log/paced` | `/var/log/pacend` |

Version 1.4.1 read `/etc/pace/pace.toml`, so the configuration moves in both cases. If you change to `pacend`, also update log collectors that use the old path. The metrics keep their `paced_` prefix.

If your current build uses AWS-LC, OpenSSL 4, Botan or io_uring, check those requirements separately before you switch. The published archives with TLS are built with OpenSSL, and `--features` shows what each one supports.

## Switch over

The commands below stay with `paced`. For `pacend`, change the names according to the table.

**1. Test the new program next to the old one.** Extract the [new archive](https://pacend.tab.homes/install/) and check your existing configuration. This does not open ports or touch the running service.

```sh
./paced --features
./paced check -c /etc/pace/pace.toml
```

**2. Copy the configuration.** Relative paths start at the TOML file, so copy the served directories, certificates and CA files with it. Keep the permissions.

```sh
sudo cp -Rp /etc/pace /etc/paced
./paced check -c /etc/paced/pace.toml
```

**3. Back up what you are about to replace.**

```sh
sudo cp -p /usr/local/bin/paced /usr/local/bin/paced-1.4.1
sudo cp -p /etc/systemd/system/paced.service /etc/paced/paced-1.4.1.service
```

**4. Install and restart.** Carry over your own changes to the unit, such as groups for private keys. The [service page](deploy.md) explains its settings.

```sh
sudo systemctl stop paced
sudo install -m 755 paced /usr/local/bin/paced
sudo cp paced.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl start paced
```

**5. Verify.** Request a page and a proxied route, then look at the metrics, the access log and `journalctl -u paced`.

## Roll back

Restore both saved files and restart. The old configuration in `/etc/pace` was not touched.

```sh
sudo systemctl stop paced
sudo install -m 755 /usr/local/bin/paced-1.4.1 /usr/local/bin/paced
sudo cp /etc/paced/paced-1.4.1.service /etc/systemd/system/paced.service
sudo systemctl daemon-reload
sudo systemctl start paced
```

## If you have scripts

Exit codes are the same: 0 for success, 1 for a configuration or runtime error, 2 for wrong usage. The wording of syntax errors has changed, so let scripts check the exit code rather than the text. `--features` prints JSON with `version`, `pace_version`, `gateway_only`, `crypto` and `features`.
