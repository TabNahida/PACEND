<!-- source-hash: 9cd47378742c -->

# 验证 TLS、HTTP/2 和 HTTP/3

[English](tls.md) · [文档目录](../README.zh.md)

使用启用 TLS 和 QUIC 的构建。本地测试时把[测试证书目录](../../tests/certs/README.md)里的 `localhost.pem`、`localhost-key.pem` 和 `ca.pem` 复制到 `tls.conf` 旁。测试私钥已公开，切勿用于部署。

```nginx
events {}
http {
    http2 on;
    http3 on;
    ssl_protocols TLSv1.2 TLSv1.3;
    ssl_certificate localhost.pem;
    ssl_certificate_key localhost-key.pem;
    server {
        listen 127.0.0.1:8443 ssl;
        listen 127.0.0.1:8443 quic reuseport;
        server_name localhost;
        location / { return 200 "tls\n"; }
    }
}
```

用 `pacend -t -c tls.conf` 检查，再用 `pacend -c tls.conf` 启动。在配置目录运行下列命令。先用 `curl -V` 确认支持 HTTP2 和 HTTP3。

```sh
curl --noproxy '*' --resolve localhost:8443:127.0.0.1 --cacert ca.pem \
  --http2 -sS -w 'HTTP/%{http_version}\n' https://localhost:8443/
curl --noproxy '*' --resolve localhost:8443:127.0.0.1 --cacert ca.pem \
  --http3-only -sS -w 'HTTP/%{http_version}\n' https://localhost:8443/
```

检查正文 `tls` 和版本号 `2`、`3`。HTTP/2 可能协商为 1.1。HTTP/3 需要同端口的 UDP 和 TLS 1.3，应分别测试 TCP 与 UDP。用 `-v` 查看 ALPN 和 HTTPS 响应中自动生成的 Alt-Svc。目前仅支持一个 HTTP/3 端口。

TLS 配置支持证书继承、`ssl_session_tickets`、`ssl_session_timeout`、`ssl_session_cache off/none`、`http2_max_concurrent_streams` 与 `http3_max_concurrent_streams`。

## 分别检查两端身份

- 客户端 URL 中保留域名，让 SNI 与主机名验证一致。多个 TLS 监听器须共用默认证书。PACE 自动启用 HTTP/2。
- HTTPS 回源时使用 `proxy_ssl_server_name on` 和 `proxy_ssl_verify on`，并检查 `proxy_pass` 的主机和 `proxy_ssl_trusted_certificate` 指定的信任根。覆盖 Host 头不会改变证书验证目标。关闭验证的配置会被拒绝。
- 轮换证书时按运行入口执行[重载步骤](operations.zh.md)。替换文件后使用新连接验证证书。
