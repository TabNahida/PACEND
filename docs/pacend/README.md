# PACEND · Nginx configuration and Lua

[简体中文](README.zh.md) · [Documentation](../README.md) · [PACED for TOML](../paced/README.md)

PACEND reads Nginx configuration files directly. You can try it on a loopback port without changing a running Nginx service. Check [directive coverage](../reference/nginx.md) and [Lua support](../guides/lua.md) before migrating a site.

## Pick an installation

**Using a download.** Choose the `pacend-…-integrated.tar.gz` [archive](https://github.com/TabNahida/PACEND/releases/tag/v0.1.0-alpha.2) for Linux, macOS or FreeBSD. Verify the matching `.sha256` file and extract. In the directory containing `pacend` and `conf/`, start with [lesson 1](../tutorial/01-first-site.md).

**Building from source.** Install the [C++23 build tools](../reference/build.md), then run these commands from the repository root.

```sh
xmake f -y -m release --gateway_profile=integrated --nginx_compat=y
xmake build -y pacend
xmake run pacend -t -c "$PWD/conf/nginx.conf"
xmake run pacend -c "$PWD/conf/nginx.conf"
```

The last command stays in the foreground. Continue with the requests in [lesson 1](../tutorial/01-first-site.md). In later examples replace `./pacend` with `xmake run pacend` and pass absolute configuration paths to `-c`.

## Which command should run my service?

| Goal | Entry point | Follow-up |
|---|---|---|
| Test a configuration and run in a terminal | `./pacend -t -c conf/nginx.conf`, then `./pacend -c conf/nginx.conf` | [Change a route](../tutorial/01-first-site.md) · [Trace a proxy](../tutorial/02-proxy.md) |
| Check an existing Nginx layout | `./nginx -t -p "$PWD/conf" -c nginx.conf` for the bundled example | [Prefixes, reload and rollback](../migration/nginx.md) |
| Run the LuaJIT example | `./pacend -c conf/openresty.conf` | [Read requests and generate JSON](../guides/lua.md) |
| Serve a TOML site with this binary | `./pacend check -c static.toml`, then `./pacend run -c static.toml` in the archive | [PACED lessons](../paced/README.md) |

The archive includes `nginx` and `openresty` links to PACEND. Using `./nginx` explicitly keeps the test independent of a system-wide `nginx` on your PATH. See [CLI modes](../reference/cli.md) before sending service signals.
