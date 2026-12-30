# PACEND 1 · Serve a page and change a route

[简体中文](01-first-site.zh.md) · [PACEND](../pacend/README.md)

In this lesson you run the bundled site, find out which line of the configuration produces each response, and then write a route yourself. At the end you break the configuration on purpose to see how PACEND reports a mistake.

You need two terminals, curl and an [extracted PACEND archive](../install.md). Everything runs on your own machine.

## 1. Check and start

In terminal A, enter the extracted directory.

```sh
./pacend -t -c conf/nginx.conf
./pacend -c conf/nginx.conf
```

The first command only checks the configuration and should end with `test is successful`. The second starts the server and stays in the foreground.

If the port is already in use, another program is listening on 8080. Stop it, or copy `conf/nginx.conf` to a new file in the same directory, change the `listen` port there and use the copy.

> Did you [build from source](../reference/build.md)? Write `xmake run pacend` instead of `./pacend`, and give the full path of the configuration, such as `"$PWD/conf/nginx.conf"`.

## 2. Match responses to the configuration

Send three requests from terminal B.

```sh
curl http://127.0.0.1:8080/
curl http://127.0.0.1:8080/health
curl http://127.0.0.1:8080/status
```

Open [conf/nginx.conf](../../conf/nginx.conf) and compare.

| Request | Response | Produced by |
|---|---|---|
| `/` | An HTML page containing `PACEND` | `root html` points to the `html` directory next to the configuration, and `index` selects `index.html`. |
| `/health` | `ok` | `location = /health` returns fixed text. |
| `/status` | JSON with `"workers":2` | `pacend_status` reports live counters. Repeat the request and `requests` goes up. |

Press Ctrl+C in terminal A. The server finishes active requests and exits.

## 3. Write a route

Save this complete configuration as `local.conf` next to `pacend`.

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

In terminal A, check it and start it only if the check succeeds.

```sh
./pacend -t -c local.conf && ./pacend -c local.conf
```

In terminal B, request two paths that differ by one slash.

```sh
curl -i http://127.0.0.1:8088/health
curl -i http://127.0.0.1:8088/health/
```

The first returns 200 and `ready`. The second returns 404, because the `=` in `location = /health` accepts only this exact path. Without `=`, the location would match every path that starts with `/health`.

## 4. Break it on purpose

Stop the server. In `local.conf`, change `return` to `retun` and check again.

```sh
./pacend -t -c local.conf
```

The message names the file, the line and the unknown directive. Correct the word and repeat the check. Because checking never opens a port, you can do this at any time, even while a server is running.

**Next** · [Trace a reverse proxy](02-proxy.md)
