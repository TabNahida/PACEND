# Verify TLS, HTTP/2 and HTTP/3

[简体中文](tls.zh.md) · [Documentation](../README.md)

Use a build with TLS and QUIC. For a loopback test, copy `localhost.pem`, `localhost-key.pem` and `ca.pem` from [test fixtures](../../tests/certs/README.md) beside `tls.conf`. These keys are public. Never deploy them.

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

Check with `pacend -t -c tls.conf` and start with `pacend -c tls.conf`. Run these commands from the configuration directory. Check `curl -V` for HTTP2 and HTTP3 first.

```sh
curl --noproxy '*' --resolve localhost:8443:127.0.0.1 --cacert ca.pem \
  --http2 -sS -w 'HTTP/%{http_version}\n' https://localhost:8443/
curl --noproxy '*' --resolve localhost:8443:127.0.0.1 --cacert ca.pem \
  --http3-only -sS -w 'HTTP/%{http_version}\n' https://localhost:8443/
```

Check for `tls` and versions `2` and `3`. HTTP/2 can negotiate down to 1.1. HTTP/3 needs UDP on the same port and TLS 1.3. Test TCP and UDP independently. Use `-v` to inspect ALPN and the automatic Alt-Svc advertisement on HTTPS responses. Only one HTTP/3 port is supported.

The TLS configuration supports certificate inheritance, `ssl_session_tickets`, `ssl_session_timeout`, `ssl_session_cache off/none`, `http2_max_concurrent_streams` and `http3_max_concurrent_streams`.

## Check both identities

- For clients, keep the DNS name in the URL so SNI and hostname verification agree. Multiple TLS listeners must share the default certificate. PACE enables HTTP/2 automatically.
- For an HTTPS origin, use `proxy_ssl_server_name on` and `proxy_ssl_verify on`, then check the host in `proxy_pass` and the trust roots in `proxy_ssl_trusted_certificate`. Overriding the Host header does not change certificate validation. Disabling verification is rejected.
- For certificate rotation, follow the [reload procedure](operations.md) for the active entry point. Test new connections after rotating the files.
