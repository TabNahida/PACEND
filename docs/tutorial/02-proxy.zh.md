<!-- source-hash: 7b7f8347b39b -->

# PACEND 第二课 · 追踪反向代理

[English](02-proxy.md) · [PACEND](../pacend/README.zh.md) · [上一课](01-first-site.zh.md)

路径里的 `/api/` 前缀去哪了？用一个 PACEND 进程监听两个端口。8082 接收客户端请求，8083 充当源站，回显实际收到的方法、路径和查询参数。

```text
GET /api/items?id=7  →  127.0.0.1:8082  →  127.0.0.1:8083  →  GET /v1/items?id=7
```

## 1. 配置两个监听端口

停止第一课启动的服务。在 `pacend` 旁将以下完整配置保存为 `proxy.conf`。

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

跟踪请求时重点看三处。

- `upstream backend` 给 8083 上的源站起了一个名字。
- `proxy_pass http://backend/v1/` 将匹配到的 `/api/` 前缀替换为 `/v1/`，保留查询参数。
- `map` 是 `http` 块里的变量映射表。这里根据请求方法计算 `$kind`，GET 和 HEAD 对应 `read`，其他方法走 `default` 得到 `write`。`add_header` 将结果写入响应头。

在终端 A 校验并启动代理。

```sh
./pacend -t -c proxy.conf && ./pacend -c proxy.conf
```

## 2. 对照两端的响应

在终端 B 发送请求。第三条直接访问源站。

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

## 3. 保留原路径

按 Ctrl+C 停止 PACEND。将 `proxy_pass http://backend/v1/;` 改为 `proxy_pass http://backend;`，用第 1 步的命令重新启动，再发送第一条 GET。此时源站收到的是 `/api/items?id=7`。请求方法没变，所以仍能看到 `X-Request-Kind: read`。

若代理返回 502，试试直接访问 8083。直连也失败就先检查进程和监听端口。直连正常则核对 `upstream` 与源站 `listen` 的端口是否一致。停止进程即可释放两个端口。

[代理与缓存](../reference/proxy.zh.md) · [TLS 与 HTTP/3](../guides/tls.zh.md) · [Lua 处理请求](../guides/lua.zh.md)
