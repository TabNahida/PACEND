# PACEND 2 · Trace a reverse proxy

[简体中文](02-proxy.zh.md) · [PACEND](../pacend/README.md) · [Previous lesson](01-first-site.md)

Where did the `/api/` prefix go? Run two listeners in one PACEND process. Port 8082 accepts requests. Port 8083 acts as an origin that echoes the method, path and query it receives.

```text
GET /api/items?id=7  →  127.0.0.1:8082  →  127.0.0.1:8083  →  GET /v1/items?id=7
```

## 1. Configure both listeners

Stop the server from lesson 1. Save this complete file as `proxy.conf` beside `pacend`.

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

Three settings explain the result.

- `upstream backend` gives the origin on port 8083 a name.
- `proxy_pass http://backend/v1/` replaces the matched `/api/` prefix with `/v1/`. The query survives.
- `map` defines a variable in the `http` block. Here `$kind` reads the method, returns `read` for GET or HEAD and defaults to `write`. `add_header` uses it for the response header.

In terminal A, check and start the proxy.

```sh
./pacend -t -c proxy.conf && ./pacend -c proxy.conf
```

## 2. Compare both sides

Use terminal B. The third request goes directly to the origin.

```sh
curl -i 'http://127.0.0.1:8082/api/items?id=7'
curl -i -X POST 'http://127.0.0.1:8082/api/items?id=7'
curl -i 'http://127.0.0.1:8083/api/items?id=7'
```

| Request | Header `X-Request-Kind` | Body |
|---|---|---|
| GET via 8082 | `read` | `GET /v1/items?id=7` |
| POST via 8082 | `write` | `POST /v1/items?id=7` |
| GET directly to 8083 | absent | `GET /api/items?id=7` |

## 3. Keep the original path

Stop PACEND with Ctrl+C. Change `proxy_pass http://backend/v1/;` to `proxy_pass http://backend;`, restart with the command from step 1 and repeat the first GET. The origin now sees `/api/items?id=7`. You still get `X-Request-Kind: read` because the method did not change.

If the proxy returns 502, try the direct request on 8083. If that fails too, check the listener and process first. If it works, compare the port in `upstream` with the origin's `listen` port. Stop the process to release both ports.

[Proxy and cache](../reference/proxy.md) · [TLS and HTTP/3](../guides/tls.md) · [Lua handlers](../guides/lua.md)
