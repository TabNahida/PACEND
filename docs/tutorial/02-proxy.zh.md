<!-- source-hash: ea4591f043d8 -->

# 02 · 跟踪代理请求

[English](02-proxy.md) · [文档目录](../README.zh.md)

在一个进程里开两个监听端口。8082 接收外部请求，8083 回显源站实际收到的方法和 URI。这样无需另写应用就能看到路径替换结果。

## 保存为 proxy.conf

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

`map` 是 `http` 块里的变量映射表。这里用请求方法决定 `$kind` 的值，GET 和 HEAD 对应 `read`，其他方法走 `default` 得到 `write`。随后 `add_header` 把值写入响应头。源站由 `proxy_pass` 选择。

```sh
xmake run pacend -t -c "$PWD/proxy.conf"
xmake run pacend -c "$PWD/proxy.conf"
```

## 对照两端的响应

```sh
curl -i 'http://127.0.0.1:8082/api/items?id=7'
curl -i -X POST 'http://127.0.0.1:8082/api/items?id=7'
curl -i 'http://127.0.0.1:8083/api/items?id=7'
```

| 请求 | 响应头 `X-Request-Kind` | 正文 |
|---|---|---|
| GET 经 8082 | `read` | `GET /v1/items?id=7` |
| POST 经 8082 | `write` | `POST /v1/items?id=7` |
| GET 直连 8083 | 无 | `GET /api/items?id=7` |

停机，将 `proxy_pass http://backend/v1/;` 改为 `proxy_pass http://backend;` 后重启。此时源站会收到 `/api/items?id=7`。前一种写法用指定 URI 替换匹配到的前缀，后一种写法在这个例子中保留原路径。

**下一步** · [运行 TOML 网关](03-gateway.zh.md) · [代理行为](../reference/proxy.zh.md)
