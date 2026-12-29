# 01 · Serve a local site

[简体中文](01-first-site.zh.md) · [Documentation](../README.md)

You will serve a file and inspect a JSON status response. Start in the repository root with Git, xmake 3.0+ and a C++23 toolchain. The example uses an unprivileged loopback port.

## Build once

```sh
xmake f -y -m release --nginx_compat=y
xmake build -y pacend
xmake run pacend -v
```

Expect `pacend/0.1.0-alpha.2` and `PACE/1.4.1`. With the default Lua build you will also see `LuaJIT`. An old package recipe can cause a missing version error. [Refresh the package repository](../reference/build.md) before changing the requested version.

## Validate before listening

```sh
xmake run pacend -t -c "$PWD/conf/nginx.conf"
xmake run pacend -c "$PWD/conf/nginx.conf"
```

The first command should print `test is successful`. Only the second tries to bind. Open [the config](../../conf/nginx.conf). The two exact locations return health and status. The prefix location uses `root html` relative to the configuration directory, so `/` reads [conf/html/index.html](../../conf/html/index.html).

## Verify and change one thing

From a second terminal, run these probes. Expect an HTML heading, `ok` and a JSON object with `"workers":2`. Counters change on each visit.

```sh
curl -fsS http://127.0.0.1:8080/
curl -fsS http://127.0.0.1:8080/health
curl -fsS http://127.0.0.1:8080/status
```

Stop with Ctrl+C. Save the following complete file as `local.conf` in an empty directory. Pass its absolute path to both commands above. Request `/health` on port 8088 and look for `ready`. Change `return` to `retun` and repeat `-t` to see a file and line diagnostic.

```nginx
events {}
http {
    server {
        listen 127.0.0.1:8088;
        location = /health {
            default_type text/plain;
            return 200 "ready\n";
        }
    }
}
```

**Next** · [Trace a proxied request](02-proxy.md) · [Troubleshooting](../diagnostics/README.md)
