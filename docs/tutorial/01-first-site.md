# PACEND 1 · Serve a page and change a route

[简体中文](01-first-site.zh.md) · [PACEND](../pacend/README.md)

Use two terminals and curl. You will run the bundled site, check where its files come from and write a route of your own. Everything stays on loopback and uses unprivileged ports.

## 1. Check the configuration and start the server

In terminal A, enter the [unpacked integrated archive](../pacend/README.md). If you already started the source build, skip to step 2.

```sh
./pacend -v
./pacend -t -c conf/nginx.conf
./pacend -c conf/nginx.conf
```

The version line identifies PACEND, PACE and LuaJIT. The v0.1.0-alpha.2 package links PACE 1.4.1. The current source tree selects PACE 1.5.0-alpha.1.

Wait for `test is successful` from `-t` before starting the server. Only the last command binds the port. If it reports an address conflict, stop the other sample using port 8080 or change the `listen` port in a copy of [conf/nginx.conf](../../conf/nginx.conf) next to the original. Use that file and port throughout step 2.

## 2. Match each response to the configuration

In terminal B, send three requests.

```sh
curl -fsS http://127.0.0.1:8080/
curl -fsS http://127.0.0.1:8080/health
curl -fsS http://127.0.0.1:8080/status
```

| Request | Expected result | Why |
|---|---|---|
| `/` | HTML containing `<h1>PACEND</h1>` | `root html` resolves beside the configuration, and `index index.html` selects [the page](../../conf/html/index.html). |
| `/health` | `ok` | An exact location returns a literal string. |
| `/status` | JSON with `"workers":2` | `pacend_status` reads live counters. Repeat the request and watch `requests` increase. |

Press Ctrl+C in terminal A. The attached server drains requests and exits.

## 3. Try an exact match

Save the complete configuration below as `local.conf` in the same working directory as your executable. The original sample stays intact.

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

In A, start only if the check succeeds.

```sh
./pacend -t -c local.conf && ./pacend -c local.conf
```

In B, compare two paths that differ by a trailing slash.

```sh
curl -i http://127.0.0.1:8088/health
curl -i http://127.0.0.1:8088/health/
```

The first request returns 200 and `ready`. The second returns 404 because `location = /health` requires an exact path.

## 4. Diagnose a failed check

Stop the server with Ctrl+C. In `local.conf` change `return` to `retun` and run `./pacend -t -c local.conf`. Use the file and line number in the diagnostic to restore `return`, then check again. You can validate as often as needed without listening on port 8088.

**Next** · [Trace a reverse proxy](02-proxy.md) · [Troubleshooting](../diagnostics/README.md)
