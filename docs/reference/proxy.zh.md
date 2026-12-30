<!-- source-hash: 25badfcb2962 -->

# 代理与缓存

[English](proxy.md) · [PACEND](../pacend/README.zh.md) · [全部指令](nginx.zh.md)

这一页介绍 PACEND 运行 Nginx 配置时如何转发请求。第一次使用的话，建议先看[代理教程](../tutorial/02-proxy.zh.md)。使用 TOML 时，请看 [PACED 配置参考](../../gateway/README.zh.md)。

## 常用配置

```nginx
events {}
http {
    upstream backend {
        least_conn;
        server 127.0.0.1:9001 max_conns=64;
        server 127.0.0.1:9002 max_conns=64;
        keepalive 16;
    }
    server {
        listen 127.0.0.1:8080;
        location /api/ {
            proxy_set_header Host $host;
            proxy_set_header X-Real-IP $remote_addr;
            proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;
            proxy_pass http://backend;
        }
    }
}
```

这份配置可以直接用于 WebSocket。建议省略常见的 `Upgrade` 和 `Connection` 两行，PACE 会自动处理。保留它们需要 [`--compat-level behavior`](nginx.zh.md#兼容级别)。升级连接需要走默认的不缓冲路径，如果 location 设置了 `proxy_buffering on`，会返回 501。

## 源站收到什么路径

| `location /api/` 中的 `proxy_pass` | 请求 `/api/items?id=7` 时，源站收到 |
|---|---|
| `http://backend` | `/api/items?id=7` |
| `http://backend/v1/` | `/v1/items?id=7` |
| `http://backend$request_uri` | `/api/items?id=7`，经过重写也不变 |

主机后面写了路径时，会替换掉 `location` 匹配的部分。这种写法只能用在前缀或精确匹配的 location 中，不能用于正则，也不能和 `try_files` 一起使用。

`proxy_http_version` 可以设为 `1.1` 或 `2`。设为 `2` 且地址是 `http://` 时，源站需要能直接接收不带 TLS 的 HTTP/2（h2c 先验模式）。

## 负载均衡与故障

默认在各服务器之间轮询，使用 `least_conn` 时发给当前最空闲的一台。同一组内启用的服务器，`max_conns`、`max_fails` 和 `fail_timeout` 必须相同，`weight` 只能是 1。要排除某台服务器，在它后面加上 `down`。

**连接上限按每个 worker、每台服务器分别计算。** 例如 3 个 worker、2 台服务器、`max_conns=64`，最多会打开 3 × 2 × 64 = 384 个连接。`keepalive` 决定其中多少可以空闲待用。没有写 `max_conns` 时，会使用一个不低于 1024 的保护上限。

**出错的服务器会被暂时跳过**，时长由 `fail_timeout` 决定，默认 10 秒。连接错误或协议错误出现一次就会触发，HTTP/1.1 的超时则要连续出现三次。如果所有服务器都处于跳过状态，请求仍可能尝试发出。`max_fails=0` 可以关闭这个机制，不支持大于 1 的值。

由于不支持 `proxy_next_upstream`，失败的请求不会换一台服务器重试。

## 发给源站的请求头

默认的 `Host` 是 `proxy_pass` 中的地址。设为 `$host` 或 `$http_host` 会传递客户端请求的主机名，也可以写成 `api.example:8443` 这样的固定值。它不会改变实际连接哪台服务器，也不会改变 TLS 证书需要匹配的名字。

`X-Forwarded-*` 由 PACEND 统一生成，只在你要求时才会发送。把 `X-Forwarded-For` 设为 `$proxy_add_x_forwarded_for` 或 `$remote_addr`，或者把 `X-Forwarded-Proto` 设为 `$scheme`，都会同时启用 `X-Forwarded-For`、`X-Forwarded-Proto` 和 `X-Forwarded-Host`。自行设置 `X-Forwarded-Host` 会报错。

**和 Nginx 不同，客户端传来的 `X-Forwarded-For` 链会被丢弃。** 源站只能看到直接连接 PACEND 的那个地址。如果前面还有一层代理，看到的就是那层代理的地址，而不是访客的地址。

在 Alpha 3 之后的 `main` 分支上，`proxy_redirect http://internal/base/ https://public.example/app/;` 会替换 `Location` 和 `Refresh` 中 URL 的对应前缀。多条规则按顺序取第一条匹配项。在子 location 中使用 `proxy_redirect off;` 可保留源站 URL。

## HTTPS 源站

连接 `https://` 源站时，始终会用 `proxy_pass` 里的主机名校验证书。使用私有 CA 时，设置 `proxy_ssl_trusted_certificate`。证书校验无法关闭。

在 Alpha 3 之后的 `main` 分支上，可以用 `proxy_ssl_protocols TLSv1.3;` 限制连接源站时只能用 TLS 1.3。如果源站要求双向 TLS，在对应的 location 内同时设置 `proxy_ssl_certificate client.pem;` 和 `proxy_ssl_certificate_key client.key;`。子 location 会继承这对证书和密钥。相对路径从主配置文件所在目录算起。

## 缓冲

缓冲决定了客户端什么时候开始收到响应。

| | 先缓冲 | 边接收边转发 |
|---|---|---|
| 源站中途出错 | 客户端收到 502 | 客户端已经收到 200，随后看到连接断开 |
| 内存 | 存放整个响应，最多 8 MiB | 只占一小段窗口，默认 64 KiB |
| 适合 | 小响应、缓存、gzip | 下载、WebSocket、SSE |

具体走哪条路径，由 location 的配置决定。

- 出现以下任何一项，都会完整缓冲：`proxy_buffering on`、`proxy_request_buffering on`、缓存、`gzip on`、`proxy_intercept_errors on`、`allow` 或 `deny`、`rewrite` 或 `if`、`internal`、`try_files`。
- 其他情况采用流式转发，只有一个例外：没有写 `proxy_buffering` 时，通过明文 HTTP/1.1 返回且长度已知的 GET 响应仍会缓冲，这样源站截断时还能返回 502。
- 写上 `proxy_buffering off` 后，128 KiB 及以上的响应不再受这个例外影响。传输大文件时，这条路径最快。

有些修改响应的配置也会让请求无法走最快的路径，包括带变量或 `always` 的 `add_header`、`proxy_hide_header`、`expires`，以及读取 `$sent_http_*` 的 `log_format`。普通的 `add_header` 和默认日志格式没有影响。

测试下载时，除了状态码，还要核对实际收到的字节数。

## 缓存

下面的配置在 `-t` 校验和启动时都需要加 `--compat-level behavior`。由于缓存只保存在内存中，默认校验会拒绝 `proxy_cache_path`。

先在 `http` 中声明缓存区，再在 location 中使用。

```nginx
events {}
http {
    proxy_cache_path /var/cache/pacend keys_zone=pages:32m inactive=10m;
    server {
        listen 127.0.0.1:8080;
        location / {
            proxy_cache pages;
            proxy_cache_valid 200 30s;
            proxy_pass http://127.0.0.1:9001;
        }
    }
}
```

**缓存只保存在内存中。** 路径是语法要求的，但不会创建目录，重启后缓存就清空了。每个 location 都有独立的缓存和预算，即使它们写了同一个缓存区。预算取 `keys_zone` 和 `max_size` 中较小的一个，所以 5 个 location 使用 32m 的缓存区，最多会占用 160 MiB。

在 Alpha 3 之后的 `main` 分支上，开启缓存的 location 可以使用 `proxy_cache_methods GET HEAD;` 和 `proxy_cache_convert_head on;`。默认就包含这两种方法。无正文的 HEAD 可以复用 GET 缓存。未命中时，PACEND 向源站请求 GET，PACE 只把响应头发给客户端。设置 `proxy_cache off` 后，源站仍会收到 HEAD。Alpha 3 的 HEAD 始终绕过缓存。

只有状态码为 200 的 GET 响应会被缓存，而且源站必须标记了 `public` 或发送了 `s-maxage`。以下内容既不会存入缓存，也不会从缓存返回。

- 带有 `Cookie`、`Authorization` 或 `Range` 的请求
- 带有 `Set-Cookie`、`Vary` 或 `private` 的响应

缓存的保留时间取三者中最短的：`proxy_cache_valid`（默认 60 秒）、`inactive`，以及源站给出的有效期。每个缓存最多 1024 项，每项不超过 1 MiB。暂不支持自定义缓存键、绕过规则和返回过期内容。
