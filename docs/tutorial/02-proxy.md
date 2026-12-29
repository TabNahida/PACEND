# 02 · Trace a proxied request

[简体中文](02-proxy.zh.md) · [Documentation](../README.md)

Use two listeners in one process. Port 8082 receives the public request. Port 8083 echoes the method and URI that actually arrived at the origin. This lets you inspect a rewrite without a second application.

## Save as proxy.conf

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

`map` defines a variable in the `http` block. Here `$kind` reads the request method, returns `read` for GET or HEAD and falls back to `write`. The variable becomes a response header. It does not select the origin.

```sh
xmake run pacend -t -c "$PWD/proxy.conf"
xmake run pacend -c "$PWD/proxy.conf"
```

## Compare the two sides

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

Stop the server. Change `proxy_pass http://backend/v1/;` to `proxy_pass http://backend;` and restart. Now the origin sees `/api/items?id=7`. A URI on `proxy_pass` replaces the matched prefix. A bare upstream preserves the original path here.

**Next** · [Run a TOML gateway](03-gateway.md) · [Proxy behavior](../reference/proxy.md)
