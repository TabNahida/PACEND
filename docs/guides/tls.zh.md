<!-- source-hash: 3347834b0e39 -->

# TLS、HTTP/2 与 HTTP/3

[English](tls.md) · [PACEND](../pacend/README.zh.md)

这篇指南用临时证书在本机启用 HTTPS，再确认 HTTP/2 和 HTTP/3 都能工作。配置以 PACEND 为例。使用 PACED 时，在 TOML 文件中添加 [`[tls]` 表](../../gateway/README.zh.md)，curl 命令不变。

## 1. 创建测试证书

在 `pacend` 旁边执行下面的命令，需要 OpenSSL 1.1.1 或更新版本，macOS 自带的版本也可以。

```sh
openssl req -x509 -newkey rsa:2048 -nodes -days 30 -subj /CN=localhost \
  -addext subjectAltName=DNS:localhost \
  -keyout localhost-key.pem -out localhost.pem
```

命令会生成一个私钥和一张 `localhost` 的证书，有效期 30 天。对外的站点要使用证书颁发机构签发的证书，并把中间证书接在站点证书后面，放在同一个文件里。

## 2. 启动服务器

在同一目录下把下面的内容保存为 `tls.conf`。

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

两行 `listen` 的端口号相同，但传输方式不同。`ssl` 通过 TCP 接收 HTTP/1.1 和 HTTP/2，`quic` 通过 UDP 接收 HTTP/3。

```sh
./pacend -t -c tls.conf && ./pacend -c tls.conf
```

## 3. 分别测试

在第二个终端中，进入同一目录执行。

```sh
curl --noproxy '*' --resolve localhost:8443:127.0.0.1 --cacert localhost.pem \
  --http2 -sS -w 'HTTP/%{http_version}\n' https://localhost:8443/
curl --noproxy '*' --resolve localhost:8443:127.0.0.1 --cacert localhost.pem \
  --http3-only -sS -w 'HTTP/%{http_version}\n' https://localhost:8443/
```

两条命令都会先输出 `tls`，再分别输出 `HTTP/2` 和 `HTTP/3`。`--cacert` 让 curl 信任你的证书，`--resolve` 指定连接地址，同时保留证书里的主机名。

如果 curl 不认识 `--http3-only`，说明它没有编入 HTTP/3 支持，macOS 自带的 curl 就是这样。可以在 `curl -V` 的输出中查找 `HTTP3`。这时给第一条命令加上 `-i`，仍然能确认服务器提供了 HTTP/3，响应头 `alt-svc` 会写明端口。

## 对外开放之前

- **防火墙要同时放行 TCP 和 UDP。** UDP 不通时，客户端会一直使用 HTTP/2，不会有提示。
- **一份配置只能有一个 HTTP/3 端口。** 这个端口还要有对应相同站点的 `ssl` 监听，并启用 TLS 1.3。
- **多个 HTTPS 端口共用一张默认证书。** 各站点可以有自己的证书，根据 TLS 握手中的主机名选择。
- **限制私钥的权限**，只允许服务账户读取。

会话票据和并发流等设置见[指令表](../reference/nginx.zh.md)。

## 更新证书

替换证书和私钥两个文件，然后[重载](operations.zh.md)。已经建立的连接会继续使用旧证书，测试时要新建连接。

## HTTPS 源站

PACEND 连接 `https://` 源站时，始终会用 `proxy_pass` 中的主机名校验证书。源站使用私有 CA 时，在 `proxy_ssl_trusted_certificate` 中指定。修改 `Host` 请求头不会改变校验的名字，证书校验也无法关闭。
