# Nginx directive compatibility

[简体中文](nginx.zh.md) · [Documentation](../README.md)

Use `pacend -t -c FILE` for foreground configurations. For service migration, validate again through `pacend --nginx -t` with the [production prefix](../migration/nginx.md). Some directives are accepted as hints. Review warnings and test responses before cutover.

## Listeners and processes

| Scope | Supported behavior |
|---|---|
| Main and events | `include`, `worker_processes` and `worker_connections`. Workers are PACE threads. |
| HTTP servers | `listen`, `default_server`, `server_name`, multiple addresses, dual stack, `backlog`, `so_keepalive` and `ipv6only=on`. Dual wildcard listeners require matching site sets. |
| Limits | `keepalive_timeout`, `keepalive_requests`, `client_max_body_size`, `client_header_timeout`, `client_body_timeout` and `send_timeout`. Sites on a port share request limits. PACE times connection and I/O phases. |
| Master mode | `daemon`, `pid`, file-backed `error_log`, `user`, `working_directory`, `worker_priority` and `worker_rlimit_nofile`. See [operations](../guides/operations.md). |

## Request selection and rewrites

- Exact `location =`, longest prefix, `^~` and PCRE2 `~` or `~*` are supported. A literal prefix can contain nested locations. Named locations and `internal` handle internal jumps. A request can take up to ten internal redirects.
- Paths merge adjacent slashes. Ambiguous dot segments and encoded separators are rejected. `allow` and `deny` accept addresses and networks. Check the immediate peer when behind a load balancer.
- `map` supports strings, host wildcards and regular expressions. `set` builds a variable from an expression. `if` supports a variable test or comparison with a single `return` or `rewrite`. Rewrite flags include `last`, `break`, `redirect` and `permanent`. [Runnable map example](../tutorial/02-proxy.md)

| Expression | Value |
|---|---|
| `$request_uri`, `$uri` | Original URI including query, current path after routing |
| `$args`, `$query_string`, `$is_args`, `$arg_name` | Query string, conditional `?` and individual arguments |
| `$host`, `$http_host`, `$http_x_tenant` | Parsed host, original Host field, X-Tenant field |
| `$request`, `$request_method`, `$scheme`, `$https`, `$server_protocol` | Request line, method and protocol details |
| `$remote_addr`, `$remote_port`, `$server_addr`, `$server_port` | Peer and local endpoints |
| `$content_type`, `$content_length`, `$1` … `$9` | Request metadata and regular expression captures |

## Content handlers

| Handler | Coverage |
|---|---|
| [Static files](../guides/files.md) | `root`, literal `alias`, `index`, HTML `autoindex`, `try_files`, `error_page`, `types`, `mime.types`, `etag`, `max_ranges 0/1` |
| [Reverse proxy](proxy.md) | `upstream`, `proxy_pass`, headers, buffering, TLS, cache and passive failure handling |
| [FastCGI](../guides/files.md) | TCP and Unix sockets, `fastcgi_param` and phase timeouts |
| [Lua](../guides/lua.md) | Access and content phases, inline and file handlers |
| Responses | `return`, `add_header`, `expires off/epoch/max` or durations such as `modified 1h30m`, `gzip`, `gzip_types`, `gzip_vary`, `gzip_min_length` and `gzip_comp_level` |
| [TLS](../guides/tls.md) | Certificates, TLS 1.2/1.3, HTTP/2 and QUIC |

## Hints and gaps

`sendfile`, `tcp_nopush` and hash table sizes are hints. `worker_cpu_affinity auto` leaves scheduling to the OS. `ssl_prefer_server_ciphers off` keeps PACE's cipher order. Explicit CPU masks, `ssl_session_cache shared:…`, `ssl_ciphers` and disabling upstream verification are rejected.

Plan separately for `limit_req`, `limit_conn`, `auth_basic`, `auth_request`, `real_ip_header`, dynamic proxy destinations, `resolver`, `proxy_next_upstream`, separate `proxy_connect_timeout` or `proxy_send_timeout`, `stream`, `mail` and binary modules. If the service depends on any of these, keep the existing deployment until those requirements are covered.
