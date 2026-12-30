<!-- source-hash: b419287c887b -->

# 代理路由、缓冲与缓存

[English](proxy.md) · [文档目录](../README.zh.md)

## 选择上游

使用字面 URL、命名 `upstream` 或支持的 `http://backend$request_uri` 形式。指定 URI 后缀会替换匹配的 location 前缀。参见[双端口示例](../tutorial/02-proxy.zh.md)。`proxy_http_version` 可选 `1.1` 或 `2`，明文 HTTP/2 要求源站能直接接收 h2c。

```nginx
upstream backend {
    least_conn;
    server 127.0.0.1:9001 max_conns=64 max_fails=1 fail_timeout=5s;
    server 127.0.0.1:9002 max_conns=64 max_fails=1 fail_timeout=5s;
    keepalive 16;
    keepalive_timeout 30s;
}
```

将该块放入 `http`。默认轮询，`least_conn` 按当前负载选节点。启用的节点需等权且限制相同。`down` 排除节点，`max_fails` 仅支持 0 或 1。容量、空闲池和冷却都按每 worker、每节点计算。上例两个节点配三个 worker，连接总上限是 3 × 2 × 64 = 384。`keepalive` 只限制其中的空闲连接。

省略 `max_conns` 或设为 0 时沿用至少 1024 的保护上限。开启失败跟踪时，传输或协议错误会让节点进入冷却，HTTP/1.1 超时需要连续出现三次。所有节点都在冷却时仍可能重试。

## 请求头与身份

固定的 `proxy_set_header Host api.example:8443` 设置上游 Host 或 HTTP/2 `:authority`，保留大小写和端口。连接地址与证书校验名称来自 `proxy_pass`。缓存分区和 X-Forwarded-Host 使用客户端 Host。PACEND 根据直连对端重建 X-Forwarded 系列头，丢弃传入链。多级代理需要核对实际结果。

`proxy_intercept_errors` 与 `error_page` 可在本地处理指定的上游错误。`proxy_hide_header` 过滤响应头，`proxy_read_timeout` 限定上游读取时间。HTTPS 源站见 [TLS 验证](../guides/tls.zh.md)。

## 响应何时开始发送

| 场景 | 行为 |
|---|---|
| 显式配置或继承 `proxy_buffering off` | 符合条件的明文 HTTP/1.1 GET 响应采用有界中继。 |
| 未配置该指令 | 这类定长响应仍缓冲，源站截断时有机会在发出响应前返回 502。 |
| `proxy_buffering on`、`proxy_request_buffering on`、代理缓存、gzip、`proxy_intercept_errors`、访问规则或 `try_files` | 采用缓冲路径，Nginx 配置入口的代理响应上限仍为 8 MiB。 |

直接路径要求两端均为明文 HTTP/1.1、无正文 GET、状态码 200 且 Content-Length 至少 128 KiB。PACE 1.5.0-alpha.1 的默认 `relay_window` 为 64 KiB，写完再读。如果已发送 200 后才超时或截断，就会关闭连接。请同时检查响应码和实际正文长度。

`proxy_pass` 无 URI 且无需重写请求时，普通固定值 `add_header` 和 combined 日志可以保留直接转发。动态头、`always`、修改 Content-Type 或 Date、`proxy_hide_header`、`expires` 和读取 `$sent_http_*` 的日志可能需要完整缓冲。若新增字段被上游 Connection 列为逐跳字段，可能在提交响应前返回 500。

## 内存缓存

`proxy_cache_path` 声明缓存区。路径、`levels` 和 `use_temp_path` 只作兼容处理，不创建目录。每个使用 `proxy_cache NAME` 的 location 都有独立的缓存，在 worker 间共享。按 `keys_zone` 和 `max_size` 的较小值逐个 location 计算预算。重启会清空，`proxy_cache off` 关闭缓存。

- 默认最多 1024 项，单对象至多 1 MiB。有效期同时受 `proxy_cache_valid [200] TIME`（默认 60 秒）、`inactive` 和源站有效期限制。
- 仅缓存标有 public 或带 s-maxage 的 GET 200。即使配置 `proxy_cache_methods GET HEAD`，HEAD 也会回源。带 Cookie、Authorization 或 Range 的请求会绕过缓存。带 Set-Cookie、Vary 或 private 的响应不缓存。
- 暂不支持落盘、`proxy_cache_key`、跨 location 共享和过期响应策略。
