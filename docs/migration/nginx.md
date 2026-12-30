# Migrate from Nginx

[简体中文](nginx.zh.md) · [PACEND](../pacend/README.md)

PACEND can take over an existing Nginx configuration if it only uses [supported directives](../reference/nginx.md). This guide checks that first, then rehearses the change on a copy, and only then switches the service. Until the last step your Nginx keeps running untouched, and you can go back at any time.

You need an [`integrated` archive](../install.md).

## 1. Check the configuration

Point the `nginx` command from the archive at your real configuration. The leading `./` matters, because plain `nginx` starts the installed one.

```sh
sudo ./nginx -t -p /etc/nginx -c /etc/nginx/nginx.conf
```

This only reads files. It stops at the first problem and names the file and line. There are two kinds.

- **`unknown or misplaced directive`** · PACEND does not have this directive. Look it up under [not supported](../reference/nginx.md#not-supported) to see whether you can remove the line.
- **`To accept this difference, specify --compat-level …`** · PACEND knows the directive but behaves differently from Nginx. Expect this with most existing configurations, because even `sendfile on` counts.

To see all differences of the second kind together, allow them for one check.

```sh
sudo ./nginx -t -p /etc/nginx -c /etc/nginx/nginx.conf --compat-level policy
```

Each warning starts with the level it needs, such as `[tuning]`. Read what it says, remove the lines you do not need, and note the highest level that remains. This is your [compatibility level](../reference/nginx.md#compatibility-levels). You will pass it to every check and to the service. If nothing remains, you do not need the option.

If your site depends on something without a replacement, keep Nginx for it.

## 2. Rehearse on a copy

**Step 1** · Copy the whole configuration directory. In the copy, change the `listen` ports to free ones above 1024, set `pid` and the log files to new paths, and correct any `include` with an absolute path. Create the directories for the PID file and the logs, because the check does not notice when they are missing.

**Step 2** · Start the copy with the same account that will run the service later. Add your `--compat-level` to both commands if you need one.

```sh
./nginx -t -p /srv/pacend-test -c nginx.conf
./nginx -p /srv/pacend-test -c nginx.conf
```

**Step 3** · Compare the answers of both servers for the parts that matter to you.

- The default site, each named site and an unknown host name
- Redirects, error pages and POST requests
- `Host` and `X-Forwarded-For` as your application receives them, because [PACEND discards incoming chains](../reference/proxy.md)
- A stopped origin
- HTTPS with each certificate

**Step 4** · Try a [reload and a log rotation](../guides/operations.md), including a reload with a deliberate mistake. Then stop the copy with `-s quit`.

## 3. Switch

The master process, the PID file and the signals work like those of Nginx, so your existing service definition usually needs only a different program path. Install PACEND under its own name and keep Nginx in place.

```sh
sudo install -m 755 pacend /usr/local/bin/pacend
```

In the service definition, replace the Nginx program with `/usr/local/bin/pacend --nginx` and state the paths explicitly with `-p` and `-c`. `nginx -V` prints both for your current installation. Add your `--compat-level` here as well, also to a check that runs before startup. A link named `nginx` cannot carry the option and always uses `strict`. Then stop Nginx and start the changed service. Both cannot use the same ports at once, so expect a short interruption.

Finally check that PACEND is answering. `/usr/local/bin/pacend --nginx -V` shows the version, and the error log should be free of new messages.

## 4. Roll back

Stop PACEND, restore the old service definition and start Nginx. Run the same requests as before to confirm that everything is back. Keep the old program and definition until PACEND has run for a while.

## Match the paths of a distribution

Without `-p` and `-c`, PACEND uses built-in paths under `/usr/local/nginx`. To make it a drop-in replacement for a distribution package, [build it from source](../reference/build.md) with that package's paths, which `nginx -V` prints.

| Option | Default |
|---|---|
| `--nginx_prefix` | `/usr/local/nginx` |
| `--nginx_conf` | `conf/nginx.conf` |
| `--nginx_pid` | `logs/nginx.pid` |
| `--nginx_error_log` | `logs/error.log` |
| `--nginx_access_log` | `logs/access.log` |

This example matches the usual layout under `/etc/nginx`.

```sh
xmake f -c -m release -y --nginx_compat=y \
  --nginx_prefix=/usr/share/nginx --nginx_conf=/etc/nginx/nginx.conf \
  --nginx_pid=/run/nginx.pid --nginx_error_log=/var/log/nginx/error.log \
  --nginx_access_log=/var/log/nginx/access.log
xmake build -y pacend
xmake run pacend --nginx -V
```

## What has been tested

The following was tested before Alpha 3 introduced strict checking. The configuration files need no edits, but they contain `sendfile on` and now need a compatibility level. For the Nginx source example that is `tuning`. For the Debian package, use the method from step 1 to find it.

The Debian 13 package configuration for Nginx 1.26.3 ran with its default site on port 80, over IPv4 and IPv6, including a reload as `www-data`. The example configuration from the Nginx 1.28.0 source passed the check and served its pages. Configurations with additional modules need their own test.
