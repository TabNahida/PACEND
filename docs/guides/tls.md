# TLS, HTTP/2 and HTTP/3

[简体中文](tls.zh.md) · [PACEND](../pacend/README.md)

This guide sets up HTTPS on your own machine with a temporary certificate, then checks that HTTP/2 and HTTP/3 work. The configuration is for PACEND. With PACED, add a [`[tls]` table](../../gateway/README.md) to the TOML file and use the same curl commands.

## 1. Create a test certificate

Run this next to `pacend`. It needs OpenSSL 1.1.1 or later, or the version included in macOS.

```sh
openssl req -x509 -newkey rsa:2048 -nodes -days 30 -subj /CN=localhost \
  -addext subjectAltName=DNS:localhost \
  -keyout localhost-key.pem -out localhost.pem
```

The result is a private key and a certificate for `localhost` that is valid for 30 days. For a public site, use a certificate from a certificate authority and put the intermediate certificates after your own in the same file.

## 2. Start the server

Save this as `tls.conf` in the same directory.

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

The two `listen` lines use the same port number but different transports. `ssl` accepts HTTP/1.1 and HTTP/2 over TCP, and `quic` accepts HTTP/3 over UDP.

```sh
./pacend -t -c tls.conf && ./pacend -c tls.conf
```

## 3. Test each version

Run these from the same directory in a second terminal.

```sh
curl --noproxy '*' --resolve localhost:8443:127.0.0.1 --cacert localhost.pem \
  --http2 -sS -w 'HTTP/%{http_version}\n' https://localhost:8443/
curl --noproxy '*' --resolve localhost:8443:127.0.0.1 --cacert localhost.pem \
  --http3-only -sS -w 'HTTP/%{http_version}\n' https://localhost:8443/
```

Each prints `tls`, followed by `HTTP/2` or `HTTP/3`. `--cacert` tells curl to trust your certificate, and `--resolve` connects to the right address while keeping the host name that the certificate contains.

If curl does not know `--http3-only`, it was built without HTTP/3, as is the case for the one included in macOS. Look for `HTTP3` in the output of `curl -V`. You can still see that the server offers HTTP/3 by adding `-i` to the first command. The `alt-svc` header names the port.

## Before you go public

- **Open both TCP and UDP** on the port in your firewall. If UDP is blocked, clients quietly stay on HTTP/2.
- **Only one HTTP/3 port** is possible per configuration. It must also have an `ssl` listener for the same sites, and TLS 1.3 must be enabled.
- **Several HTTPS ports share one default certificate.** Individual servers can have their own, chosen by the host name in the TLS handshake.
- **Set the key's permissions** so that only the service account can read it.

The [directive table](../reference/nginx.md) lists the settings for session tickets and concurrent streams.

## Renew a certificate

Replace both files, then [reload](operations.md). Connections that are already open keep the old certificate, so test with a new one.

## HTTPS origins

When PACEND connects to an `https://` origin, it always verifies the certificate against the host in `proxy_pass`. If the origin uses a private certificate authority, name it in `proxy_ssl_trusted_certificate`. A different `Host` header does not change which name is checked, and verification cannot be turned off.
