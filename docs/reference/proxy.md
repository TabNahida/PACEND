# Proxy and cache

[简体中文](proxy.zh.md) · [PACEND](../pacend/README.md) · [All directives](nginx.md)

This page explains how PACEND proxies requests when it runs an Nginx configuration. If you have not used it before, the [proxy lesson](../tutorial/02-proxy.md) is a better start. For TOML, see the [PACED reference](../../gateway/README.md).

## A typical configuration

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

WebSocket works with this configuration as it stands. Omit the usual `Upgrade` and `Connection` overrides. PACE manages them automatically. Keeping them requires [`--compat-level behavior`](nginx.md#compatibility-levels). Upgrades require the default unbuffered path, so a location with `proxy_buffering on` answers them with 501.

## Which path the origin receives

| `proxy_pass` in `location /api/` | Request `/api/items?id=7` arrives as |
|---|---|
| `http://backend` | `/api/items?id=7` |
| `http://backend/v1/` | `/v1/items?id=7` |
| `http://backend$request_uri` | `/api/items?id=7`, even after a rewrite |

A path after the host replaces the part matched by `location`. This needs a plain prefix or exact location, not a regular expression, and cannot follow `try_files`.

`proxy_http_version` accepts `1.1` and `2`. With `2` and a plain `http://` address, the origin must accept HTTP/2 without TLS (h2c with prior knowledge).

## Load balancing and failures

Requests rotate between servers by default. With `least_conn` they go to the least busy one. All active servers in a group must share the same `max_conns`, `max_fails` and `fail_timeout`, and `weight` can only be 1. Mark a server with `down` to exclude it.

**Connection limits count per worker and per server.** With 3 workers, 2 servers and `max_conns=64`, up to 3 × 2 × 64 = 384 connections can be open. `keepalive` sets how many of them may stay idle for reuse. Without `max_conns`, a protective limit of at least 1024 applies.

**A failing server is skipped** for `fail_timeout`, 10 seconds by default. One connection or protocol error is enough, while timeouts over HTTP/1.1 must happen three times in a row. If every server is being skipped, requests may still be tried. `max_fails=0` turns this off, and values above 1 are not supported.

A failed request is not repeated on another server, because `proxy_next_upstream` is not available.

## Headers sent to the origin

By default `Host` is the address from `proxy_pass`. Set it to `$host` or `$http_host` to pass on the client's host name, or to a fixed value such as `api.example:8443`. This does not change which server is contacted or which name the TLS certificate must match.

PACEND creates the `X-Forwarded-*` headers together, and only when you ask for them. Setting `X-Forwarded-For` to `$proxy_add_x_forwarded_for` or `$remote_addr`, or `X-Forwarded-Proto` to `$scheme`, turns on `X-Forwarded-For`, `X-Forwarded-Proto` and `X-Forwarded-Host` at once. Setting `X-Forwarded-Host` yourself is an error.

**Unlike Nginx, an incoming `X-Forwarded-For` chain is discarded.** The origin sees only the direct peer of PACEND. With another proxy in front, that is the proxy's address rather than the visitor's.

On `main` after Alpha 3, `proxy_redirect http://internal/base/ https://public.example/app/;` replaces that prefix in `Location` and the URL in `Refresh`. The first matching rule wins. Use `proxy_redirect off;` in a child location to keep the origin URL.

## HTTPS origins

Certificates of `https://` origins are always verified against the host name in `proxy_pass`. For a private certificate authority, set `proxy_ssl_trusted_certificate`. Verification cannot be turned off.

On `main` after Alpha 3, use `proxy_ssl_protocols TLSv1.3;` to require TLS 1.3 for the upstream connection. For mutual TLS, set `proxy_ssl_certificate client.pem;` and `proxy_ssl_certificate_key client.key;` together in the location for that origin. Child locations inherit the pair. Paths are relative to the main configuration file.

## Buffering

Buffering decides when the client starts to receive a response.

| | Buffered | Forwarded while it arrives |
|---|---|---|
| Origin fails halfway | The client gets a 502. | The client has already received a 200 and sees the connection close. |
| Memory | Holds the whole response, 8 MiB at most | A small window of 64 KiB by default |
| Good for | Small responses, caching, gzip | Downloads, WebSocket, server-sent events |

Which one applies depends on the location.

- Any of these selects full buffering: `proxy_buffering on`, `proxy_request_buffering on`, caching, `gzip on`, `proxy_intercept_errors on`, `allow` or `deny`, `rewrite` or `if`, `internal`, `try_files`.
- Otherwise responses are streamed. There is one exception. Without a `proxy_buffering` line, a GET response with a known length over cleartext HTTP/1.1 is still buffered, so that a truncated response can become a 502.
- `proxy_buffering off` removes that exception for responses of 128 KiB or more. This is the fastest path for large files.

Some settings that change a response also prevent the fastest path: `add_header` with variables or `always`, `proxy_hide_header`, `expires`, and a `log_format` that reads `$sent_http_*`. A plain `add_header` and the default log format are fine.

When testing downloads, compare the number of bytes received as well as the status.

## Caching

The next example requires `--compat-level behavior` for both `-t` and startup. The default check rejects `proxy_cache_path` because the cache is memory-only.

Declare a zone in `http`, then use it in a location.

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

**The cache lives in memory only.** The path is required by the syntax, but no directory is created and a restart empties the cache. Every location gets its own cache with its own budget, even when several name the same zone. The budget is the smaller of `keys_zone` and `max_size`, so 5 locations with a 32m zone can use 160 MiB.

On `main` after Alpha 3, cached locations accept `proxy_cache_methods GET HEAD;` and `proxy_cache_convert_head on;`. Both methods are included by default. A bodyless HEAD can reuse a cached GET. On a miss PACEND requests a GET, and PACE sends only the headers to the client. With `proxy_cache off` the origin receives HEAD unchanged. Alpha 3 always bypasses the cache for HEAD.

Only GET requests with a 200 response are stored, and only if the origin marks them `public` or sends `s-maxage`. The following are never stored or served from the cache.

- Requests with `Cookie`, `Authorization` or `Range`
- Responses with `Set-Cookie`, `Vary` or `private`

An entry stays until the shortest of three times has passed: `proxy_cache_valid` (60 seconds by default), `inactive`, and the lifetime sent by the origin. Each cache holds at most 1024 entries of up to 1 MiB each. Custom keys, bypass rules and serving stale content are not available.
