# Proxy routing, buffering and cache

[简体中文](proxy.zh.md) · [Documentation](../README.md)

## Select an upstream

Use a literal URL, a named `upstream` or the supported `http://backend$request_uri` form. A URI suffix replaces the matched location prefix. Compare the [two-port example](../tutorial/02-proxy.md). `proxy_http_version` accepts `1.1` or `2`. Cleartext HTTP/2 requires an origin that accepts prior knowledge (h2c).

```nginx
upstream backend {
    least_conn;
    server 127.0.0.1:9001 max_conns=64 max_fails=1 fail_timeout=5s;
    server 127.0.0.1:9002 max_conns=64 max_fails=1 fail_timeout=5s;
    keepalive 16;
    keepalive_timeout 30s;
}
```

Put the block inside `http`. Round robin is the default. `least_conn` selects by current load. Active peers must use equal weights and matching limits. `down` excludes a peer. Only `max_fails=0/1` is supported. Capacity, idle pools and cooldown are per worker per peer. With three workers and the two peers above, the total configured connection ceiling is 3 × 2 × 64 = 384. `keepalive` limits the idle subset.

An omitted or zero `max_conns` uses a protective limit of at least 1024. With failure tracking active, transport or protocol failures cool a peer. HTTP/1.1 timeouts need three consecutive occurrences. If all peers cool down, another attempt is possible.

## Headers and identity

A literal `proxy_set_header Host api.example:8443` sets the upstream Host or HTTP/2 `:authority` including case and port. The dial address and certificate name follow `proxy_pass`. Cache partitioning and X-Forwarded-Host use the client Host. PACEND rebuilds the X-Forwarded group from the direct peer, discarding incoming chains. Check multi-hop deployments carefully.

`proxy_hide_header` filters responses. Use `proxy_intercept_errors` with `error_page` to handle configured upstream errors locally. `proxy_read_timeout` bounds upstream reads. For HTTPS origins see [TLS verification](../guides/tls.md).

## When a response starts

| Case | Behavior |
|---|---|
| Explicit or inherited `proxy_buffering off` | Eligible plain HTTP/1.1 GET responses use bounded relay. |
| Omitted setting | These fixed-size responses keep buffering. A truncated origin can still produce 502 before commitment. |
| `proxy_buffering on`, `proxy_request_buffering on`, caching, gzip, `proxy_intercept_errors`, access rules or `try_files` | Buffered handling. The Nginx proxy response limit remains 8 MiB. |

The direct path needs cleartext HTTP/1.1 on both sides, a GET without a body, status 200 and Content-Length of at least 128 KiB. PACE 1.5.0-alpha.1 uses a default `relay_window` of 64 KiB and writes before reading again. A timeout or truncation after a 200 closes the connection. Check actual body length as well as status.

With no URI on `proxy_pass` and no request rewrite, simple literal `add_header` and combined access logs can stay on this path. Dynamic headers, `always`, changing Content-Type or Date, `proxy_hide_header`, `expires` and logs reading `$sent_http_*` can require full buffering. Adding a field named by the upstream Connection header can fail with 500 before commitment.

## In-memory caching

`proxy_cache_path` declares a zone. The path, `levels` and `use_temp_path` are compatibility settings. No directory is created. Each location using `proxy_cache NAME` has a separate cache shared across workers. Budget each location using the smaller of `keys_zone` and `max_size`. Restarting empties it. `proxy_cache off` disables it.

- Default limits are 1024 entries and 1 MiB per object. Lifetime is capped by `proxy_cache_valid [200] TIME` (default 60 s), `inactive` and origin freshness.
- Only GET 200 marked public or with s-maxage is eligible. HEAD bypasses even with `proxy_cache_methods GET HEAD`. Cookie, Authorization or Range bypasses cache. Set-Cookie, Vary or private prevents storage.
- Disk persistence, `proxy_cache_key`, sharing across locations and stale response policies are unavailable.
