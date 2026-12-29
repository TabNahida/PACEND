# Migrate an Nginx service

[简体中文](nginx.zh.md) · [Documentation](../README.md)

Keep the current executable and service definition available for rollback. PACEND handles supported directives directly and has no fallback to an installed Nginx. Compare the [compatibility reference](../reference/nginx.md) against every include first.

## Match the installation layout

Inspect the original service command, environment and `nginx -V`. Default PACEND compatibility paths are shown below. Absolute paths override the prefix.

| xmake | Default |
|---|---|
| `--nginx_prefix` | `/usr/local/nginx` |
| `--nginx_conf` | `conf/nginx.conf` |
| `--nginx_pid` | `logs/nginx.pid` |
| `--nginx_error_log` | `logs/error.log` |
| `--nginx_access_log` | `logs/access.log` |

For a distribution layout under `/etc/nginx`, adapt these paths to the host. Use the new binary by absolute path while testing.

```sh
xmake f -c -m release -y --nginx_compat=y \
  --nginx_prefix=/usr/share/nginx --nginx_conf=/etc/nginx/nginx.conf \
  --nginx_pid=/run/nginx.pid --nginx_error_log=/var/log/nginx/error.log \
  --nginx_access_log=/var/log/nginx/access.log
xmake build -y pacend
xmake run pacend --nginx -V
xmake run pacend --nginx -t
```

## Rehearse on loopback

1. Copy the configuration tree to a staging prefix. Use separate logs and PID files, change listeners to unused loopback ports and check absolute includes. Create writable log directories.
2. Run `pacend --nginx -t -p PREFIX -c conf/nginx.conf` as the intended service account. Review all warnings. Then start with the same arguments minus `-t`.
3. Check the default host, named hosts, redirects, POST bodies, TLS, cache bypass and failed upstreams. Test a valid reload, an invalid reload and log rotation. [Operations](../guides/operations.md) lists the expected behavior.

## Switch and roll back

Stop the old service before reusing its sockets or PID path. Install the tested executable at a stable path and point the existing `nginx` command at it, or set the service command to `pacend --nginx`. Start through the service manager. Check `-V`, served responses and the error log. Repointing a link does not replace a running process.

If checks fail, drain PACEND, restore the previous executable or service command and configuration, and start the old service. Repeat the same probes.

## Previously exercised layouts

The Debian 13 package configuration for Nginx 1.26.3 and its default site ran unchanged on isolated IPv4 and IPv6 port 80, including a reload as `www-data`. The Nginx 1.28.0 source example passed validation and served its index and error pages on temporary loopback ports. Custom modules and local policies need their own rehearsal.
