# PACEND · Nginx configuration and Lua

[简体中文](README.zh.md) · [Documentation](../README.md)

PACEND is a web server that reads `nginx.conf` directly. It serves static files, proxies to other services, talks to FastCGI and runs LuaJIT handlers. You do not need Nginx installed, and PACEND never calls it.

PACEND implements a subset of Nginx. Unknown directives always fail. By default, so do recognized settings that PACEND cannot apply, such as `sendfile on`. Check the file and line in the error and review the [compatibility levels](../reference/nginx.md#compatibility-levels) before allowing an exception.

## First steps

1. [Install the `integrated` archive](../install.md), or [build it from source](../reference/build.md).
2. [Serve a page and change a route](../tutorial/01-first-site.md) to learn the check, run and stop cycle.
3. [Trace a reverse proxy](../tutorial/02-proxy.md) to see how a path changes on its way to the origin.

Trying PACEND does not affect an Nginx service on the same machine. The samples use unprivileged ports on the loopback address.

## Foreground or service mode

The same program runs in two ways, and they accept slightly different configurations.

| | Foreground | Service mode |
|---|---|---|
| Start with | `./pacend -c conf/nginx.conf` | `./nginx`, `./openresty` or `./pacend --nginx` |
| Process | One process that stays in your terminal | A master with a replaceable child process, like Nginx |
| After editing the configuration | Restart | `-s reload`. Requests in progress finish on the old process. |
| `user`, `pid`, `error_log`, `log_format`, log files | Rejected | Supported |
| Best for | Trying things out, containers, systemd | Replacing an existing Nginx service |

A distribution's own `nginx.conf` almost always sets `user` and `pid`, so check it in service mode. The archive includes `nginx` and `openresty` as links to `pacend`. Write `./nginx` with the leading `./` so that your shell does not start a system-wide Nginx instead.

```sh
./nginx -t -p "$PWD/conf" -c nginx.conf
```

## Where to go next

- **Moving a site** · Check the [supported directives](../reference/nginx.md), then follow the [migration steps](../migration/nginx.md).
- **Running Lua** · Start `./pacend -c conf/openresty.conf` and read the [Lua guide](../guides/lua.md).
- **Going to production** · Set up [TLS and HTTP/3](../guides/tls.md) and learn how to [reload and rotate logs](../guides/operations.md).
- **Using TOML instead** · PACEND also accepts `./pacend check` and `./pacend run` with the files described under [PACED](../paced/README.md).
