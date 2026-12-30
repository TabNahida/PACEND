# PACEND 2 · Trace a reverse proxy

[简体中文](02-proxy.zh.md) · [PACEND](../pacend/README.md) · [Previous lesson](01-first-site.md)

A reverse proxy receives a request and passes it to another server, the origin. The path often changes on the way, and a wrong path is a common cause of unexpected 404s. In this lesson you make that change visible.

One PACEND process plays both parts. Port 8082 is the proxy. Port 8083 is the origin, which simply replies with the method and path that it received.

```text
curl  →  8082 proxy  →  8083 origin
/api/items?id=7         /v1/items?id=7
```

## 1. Start the proxy and the origin

Stop the server from the previous lesson. Save this complete configuration as `proxy.conf` next to `pacend`.

```nginx
worker_processes 1;
events {}
http {
    map $request_method $kind {
        GET     read;
        HEAD    read;
        default write;
    }
    upstream backend {
        server 127.0.0.1:8083;
        keepalive 8;
    }
    server {
        listen 127.0.0.1:8083;
        location / { return 200 "$request_method $request_uri\n"; }
    }
    server {
        listen 127.0.0.1:8082;
        location /api/ {
            add_header X-Request-Kind $kind;
            proxy_http_version 1.1;
            proxy_pass http://backend/v1/;
        }
    }
}
```

Three parts matter here.

- `upstream backend` gives the origin a name, so that `proxy_pass` can refer to it.
- `proxy_pass http://backend/v1/` replaces the matched `/api/` with `/v1/`. The query string stays as it is.
- `map` sets `$kind` from the request method. GET and HEAD give `read`, and everything else gives `write`. `add_header` puts the result into the response.

In terminal A, check and start it.

```sh
./pacend -t -c proxy.conf && ./pacend -c proxy.conf
```

## 2. Compare both sides

In terminal B, send two requests through the proxy and one directly to the origin.

```sh
curl -i 'http://127.0.0.1:8082/api/items?id=7'
curl -i -X POST 'http://127.0.0.1:8082/api/items?id=7'
curl -i 'http://127.0.0.1:8083/api/items?id=7'
```

| Request | `X-Request-Kind` header | Body |
|---|---|---|
| GET through 8082 | `read` | `GET /v1/items?id=7` |
| POST through 8082 | `write` | `POST /v1/items?id=7` |
| GET to 8083 | none | `GET /api/items?id=7` |

Through the proxy, the origin sees `/v1/`. Directly, it sees the path you typed.

## 3. Keep the original path

Stop the server. Change `proxy_pass http://backend/v1/;` to `proxy_pass http://backend;`, start it again and repeat the first request.

The body is now `GET /api/items?id=7`. Without a path after the host name, `proxy_pass` forwards the request unchanged. This one detail decides whether a prefix is replaced.

## 4. Break it on purpose

Change the port in `upstream` from 8083 to 8089, where nothing is listening, then restart and repeat the first request. The proxy answers 502, which means that it could not get a valid response from the origin.

To find the cause of a 502, ask the origin directly.

```sh
curl -i http://127.0.0.1:8083/
```

It still answers, so the origin works and the address in `upstream` must be wrong. If this request failed too, you would look at the origin instead.

**Next** · [Everything about proxying and caching](../reference/proxy.md) · [Add HTTPS](../guides/tls.md) · [Handle requests with Lua](../guides/lua.md)
