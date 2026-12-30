<!-- source-hash: 0b0cd63338c2 -->

# PACEND 第二课 · 追踪反向代理

[English](02-proxy.md) · [PACEND](../pacend/README.zh.md) · [上一课](01-first-site.zh.md)

反向代理收到请求后，会转交给另一台服务器，也就是源站。转发过程中路径经常会变，路径不对又是莫名出现 404 的常见原因。这一课就来看清楚路径是怎么变的。

一个 PACEND 进程同时扮演两个角色。8082 端口是代理，8083 端口是源站，源站只负责把收到的方法和路径原样返回。

```text
curl  →  8082 proxy  →  8083 origin
/api/items?id=7         /v1/items?id=7
```

## 1. 启动代理和源站

先停掉上一课的服务器，把下面的完整配置保存为 `proxy.conf`，放在 `pacend` 旁边。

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

重点看三个地方。

- `upstream backend` 给源站起了名字，`proxy_pass` 可以直接引用。
- `proxy_pass http://backend/v1/` 把匹配到的 `/api/` 换成 `/v1/`，查询参数保持不变。
- `map` 根据请求方法给 `$kind` 赋值，GET 和 HEAD 得到 `read`，其他方法得到 `write`。`add_header` 再把结果写进响应头。

在终端 A 中校验并启动。

```sh
./pacend -t -c proxy.conf && ./pacend -c proxy.conf
```

## 2. 比较两端

在终端 B 中发送三个请求，前两个经过代理，最后一个直接访问源站。

```sh
curl -i 'http://127.0.0.1:8082/api/items?id=7'
curl -i -X POST 'http://127.0.0.1:8082/api/items?id=7'
curl -i 'http://127.0.0.1:8083/api/items?id=7'
```

| 请求 | 响应头 `X-Request-Kind` | 正文 |
|---|---|---|
| GET，经过 8082 | `read` | `GET /v1/items?id=7` |
| POST，经过 8082 | `write` | `POST /v1/items?id=7` |
| GET，直接访问 8083 | 无 | `GET /api/items?id=7` |

经过代理时，源站看到的是 `/v1/`。直接访问时，看到的就是你输入的路径。

## 3. 保留原路径

停止服务器，把 `proxy_pass http://backend/v1/;` 改成 `proxy_pass http://backend;`，重新启动后再发送第一个请求。

现在正文变成了 `GET /api/items?id=7`。主机名后面不写路径时，`proxy_pass` 会原样转发。前缀会不会被替换，就取决于这一处写法。

## 4. 故意弄坏

把 `upstream` 中的端口从 8083 改成 8089，这个端口上没有程序在监听。重启后再发送第一个请求，代理会返回 502，意思是它没能从源站得到有效的响应。

排查 502 时，先直接访问源站。

```sh
curl -i http://127.0.0.1:8083/
```

源站仍然正常响应，说明它没有问题，写错的是 `upstream` 里的地址。如果这个请求也失败，就该去检查源站。

**接下来** · [代理与缓存的完整说明](../reference/proxy.zh.md) · [启用 HTTPS](../guides/tls.zh.md) · [用 Lua 处理请求](../guides/lua.zh.md)
