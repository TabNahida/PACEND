# Nginx directives

[简体中文](nginx.zh.md) · [PACEND](../pacend/README.md)

This page describes the current `main` branch. If you installed v0.1.0-alpha.3, use the [Alpha 3 directive list](https://github.com/TabNahida/PACEND/blob/v0.1.0-alpha.3/docs/reference/nginx.md). The worker affinity, log filtering, TLS, redirect and HEAD cache changes below came after that release.

Unknown directives fail validation with a file name and line number.

```sh
./pacend -t -c conf/nginx.conf
./nginx -t -p "$PWD/conf" -c nginx.conf
```

Use the first command for a configuration that you run in the foreground, and the second for one that you run as a service. The [difference](../pacend/README.md) matters for the directives in the next section.

## Main and process settings

These are accepted in both modes.

| Directive | Accepted values | Notes |
|---|---|---|
| `include` | Files and patterns | Relative paths start at the directory of the main configuration file. |
| `worker_processes` | `auto`, 1 to 1024 | Workers are threads in one process, not separate processes. |
| `worker_connections` | 1 to 10000000 | Multiplied by the number of workers to give the TCP connection limit of each listening address |
| `worker_shutdown_timeout` | A time | How long active requests may continue after a stop signal |
| `worker_cpu_affinity` | `auto`, `auto MASK` or one binary mask per worker | Linux and FreeBSD bind PACE worker threads. On macOS only `auto` is accepted, with `tuning` and no pinning. |
| `multi_accept`, `accept_mutex` | `off` | |

For automatic binding, workers cycle through the CPUs available to the process. On Linux and FreeBSD, `worker_cpu_affinity auto 0101;` cycles through CPUs 0 and 2. With two workers, `worker_cpu_affinity 0001 0100;` selects those CPUs explicitly. Empty masks and unavailable CPUs fail validation.

These work only in [service mode](../pacend/README.md). In the foreground they are errors, except `daemon off`.

| Directive | Accepted values | Notes |
|---|---|---|
| `user` | User and optional group | Requires `policy` unless started as root |
| `pid`, `working_directory` | A path | |
| `daemon` | `on`, `off` | |
| `master_process` | `on` | |
| `error_log` | A file or `stderr`, optionally followed by a level | Default `error`. [Severity filtering](../guides/operations.md) applies to PACEND service messages. No `syslog:`. |
| `worker_priority`, `worker_rlimit_nofile` | A number | |
| `access_log` | `off`, or a file with format and `if=` | The foreground accepts only `off`. No `syslog:` and no variables in the path. |
| `log_format` | Any template | Supports `escape=default`, `json` and `none`. |

## Servers and connections

| Directive | Accepted values | Difference from Nginx |
|---|---|---|
| `listen` | Port, or IP address with port. `ssl`, `quic`, `http2`, `default_server`, `reuseport`, `backlog=`, `so_keepalive=`, `ipv6only=on` | Every `server` needs one. No host names, Unix sockets or `proxy_protocol`. |
| `server_name` | Exact names, `*.example.com`, `_` | No regular expressions, `.example.com` or `example.*`. Only the default server of a port may omit it. |
| `client_max_body_size` | A size, default 1m | |
| `client_header_timeout` | A time, default 5s | Covers a new connection up to its first request headers, including the TLS handshake |
| `client_body_timeout` | A time, default 300s | Covers the whole body, not the gap between two reads |
| `send_timeout` | A time, default 60s | |
| `keepalive_timeout` | One time, default 75s | The second parameter is not supported. |
| `keepalive_requests` | A number, default 1000 | |
| `tcp_nodelay` | `on` | `off` is an error. |
| `sendfile`, `tcp_nopush` | `off` | `on` still requires `tuning` and does not enable kernel file transfer or TCP corking. |
| `server_tokens` | `off` | `on` is an error. |

Servers on the same port must use the same body, timeout, keep-alive and TLS protocol settings. Set them once in the `http` block to avoid conflicts. If several addresses share a port, for example IPv4 and IPv6, each must serve the same set of servers.

## Locations and rewrites

| Directive | Accepted values | Difference from Nginx |
|---|---|---|
| `location` | `=`, prefix, `^~`, `~`, `~*`, `@name` | Nested locations need a plain prefix as the parent. |
| `internal` | No arguments | |
| `return` | A status from 200 to 599, with optional text or URL | `444` requires `behavior`. It is sent as an ordinary status and does not close the connection. |
| `rewrite` | `last`, `break`, `redirect`, `permanent` | At most 10 internal redirects per request |
| `if` | A variable, or `=`, `!=`, `~`, `~*`, `!~`, `!~*` | Holds exactly one `return` or `rewrite`. No file tests such as `-f`. |
| `set`, `map` | Strings and regular expressions. `map` also accepts `hostnames` and `volatile`. | [Example](../tutorial/02-proxy.md) |
| `allow`, `deny` | Addresses, networks, `all` | Compared with the direct peer. Behind a load balancer that is the balancer. |

Duplicate slashes in a path are merged. Paths with ambiguous dot segments or encoded separators are refused.

## Content and responses

| Directive | Accepted values | Difference from Nginx |
|---|---|---|
| `root`, `alias` | A fixed path | No variables. `alias` needs a plain prefix or exact location. |
| `index`, `try_files`, `error_page` | As in Nginx | |
| `autoindex` | `on`, `off` | HTML output only |
| `types`, `default_type`, `etag` | As in Nginx | `include mime.types` works. |
| `max_ranges` | 0 or 1 | One range per request |
| `expires` | `off`, `epoch`, `max`, a time, `modified` with a time | |
| `add_header` | Name, value and optional `always` | Headers managed by the protocol, such as `Connection` and `Content-Length`, are errors. |
| `gzip`, `gzip_types`, `gzip_vary`, `gzip_min_length`, `gzip_comp_level` | As in Nginx | |
| `pacend_status` | No arguments | Specific to PACEND. Returns [live counters](../guides/operations.md) as JSON. |

Related pages cover [static files and FastCGI](../guides/files.md), [Lua](../guides/lua.md) and [TLS](../guides/tls.md).

## Proxying

[Proxy and cache](proxy.md) explains how these work together.

| Directive | Accepted values | Difference from Nginx |
|---|---|---|
| `proxy_pass` | `http://` or `https://` with a fixed host | The only variable allowed is a trailing `$request_uri`. No Unix sockets. |
| `upstream` | `server`, `least_conn`, `keepalive`, `keepalive_timeout` | All active servers need equal settings. No `backup`, `ip_hash`, `zone` or unequal `weight`. |
| `proxy_http_version` | `1.1`, `2` | |
| `proxy_set_header` | Name and value | [Forwarding headers](proxy.md) are generated as a group. `Upgrade` and `Connection` require `behavior`. |
| `proxy_hide_header`, `proxy_intercept_errors` | As in Nginx | |
| `proxy_read_timeout` | A time, default 60s | Also covers connecting and sending |
| `proxy_buffering`, `proxy_request_buffering` | `on`, `off` | The default differs. See [buffering](proxy.md). |
| `proxy_ssl_verify`, `proxy_ssl_server_name` | `on` | Always on. `off` is an error. |
| `proxy_redirect` | `off` or two literal HTTP(S) URL prefixes | Rewrites `Location` and `Refresh`. The first match wins. No `default`, variables or regular expressions. |
| `proxy_ssl_trusted_certificate` | A PEM file | |
| `proxy_ssl_protocols` | `TLSv1.2`, `TLSv1.3` | Version selection for HTTPS origins |
| `proxy_ssl_certificate`, `proxy_ssl_certificate_key` | PEM files | Set both together for a client certificate. Relative paths start at the main configuration directory. |
| `proxy_cache_convert_head` | `on` | Cached locations use a GET for a bodyless HEAD and send only the headers. |
| `proxy_cache_path`, `proxy_cache`, `proxy_cache_valid`, `proxy_cache_methods` | See [caching](proxy.md) | `proxy_cache_path` requires `behavior`. The cache is held in memory and never written to disk. |

## FastCGI

| Directive | Accepted values | Difference from Nginx |
|---|---|---|
| `fastcgi_pass` | `host:port` or `unix:/path` | Opens a new connection for each request |
| `fastcgi_param` | Name, value and optional `if_not_empty` | |
| `fastcgi_index` | A file name | |
| `fastcgi_connect_timeout`, `fastcgi_send_timeout`, `fastcgi_read_timeout` | A time | Each covers its entire phase. |
| `fastcgi_pass_request_headers`, `fastcgi_pass_request_body` | `on`, `off` | |

## TLS and HTTP versions

| Directive | Accepted values | Difference from Nginx |
|---|---|---|
| `ssl_certificate`, `ssl_certificate_key` | PEM files | Relative paths start at the main configuration directory. |
| `ssl_protocols` | `TLSv1.2`, `TLSv1.3` | |
| `ssl_session_cache` | `off`, `none` | `shared:` is an error. Use session tickets. |
| `ssl_session_tickets`, `ssl_session_timeout` | As in Nginx | |
| `ssl_prefer_server_ciphers` | `on` | PACE uses server order. `off` requires `policy`. |
| `ssl_ecdh_curve` | `auto` or a colon-separated list | `X25519`, `prime256v1` (`secp256r1`, `P-256`), `secp384r1` (`P-384`). No duplicates. |
| `ssl_early_data` | `off` | |
| `http2`, `http3` | `on` | HTTP/2 is always available over TLS. |
| `http2_max_concurrent_streams`, `http3_max_concurrent_streams` | 1 to 10000 | |

## Lua

`access_by_lua_block`, `access_by_lua_file`, `content_by_lua_block` and `content_by_lua_file` are available. The [Lua guide](../guides/lua.md) lists the supported functions.

## Variables

These work in values for `return`, `rewrite`, `set`, `map`, `if`, `add_header`, `proxy_set_header`, `fastcgi_param` and `log_format`.

| Variable | Value |
|---|---|
| `$request_uri` | Original path with query string |
| `$uri` | Current path after rewrites |
| `$args`, `$query_string`, `$arg_NAME` | Query string, or one argument |
| `$is_args` | `?` if there is a query string |
| `$host`, `$http_host` | Host name without port, or the original `Host` header |
| `$http_NAME` | Any request header, such as `$http_user_agent` |
| `$request`, `$request_method`, `$server_protocol` | Request line, method, protocol version |
| `$scheme`, `$https` | `http` or `https`, and `on` over TLS |
| `$remote_addr`, `$remote_port` | Address and port of the direct peer |
| `$server_addr`, `$server_port` | Local address and port |
| `$content_type`, `$content_length` | Request headers |
| `$1` to `$9` | Captures from a regular expression |

Some variables exist only in one place.

| Where | Additional variables |
|---|---|
| `log_format` | `$status`, `$body_bytes_sent`, `$request_time`, `$time_local`, `$time_iso8601`, `$msec`, `$pid`, `$remote_user`, `$sent_http_NAME` |
| `fastcgi_param` | `$document_root`, `$fastcgi_script_name`, `$request_filename`, `$document_uri`, `$server_name`, `$nginx_version` |
| `proxy_set_header` | `$proxy_host` for `Host`, `$proxy_add_x_forwarded_for` for `X-Forwarded-For` |

`$remote_user` is always empty because PACEND has no HTTP authentication. `$cookie_NAME`, `$request_id` and `$upstream_*` are not available.

## Compatibility levels

Since Alpha 3, PACEND rejects the differences below by default. Check with `-t` under the account that will start the service. The error names the file, line, actual behavior and lowest level that would allow the setting. Choose the lowest acceptable level. Each level includes all preceding rows.

The check stops at the first difference. To see them all at once, run `-t` with `--compat-level policy`. It prints one warning per difference, each marked with the level it needs.

| `--compat-level` | What else is allowed |
|---|---|
| `strict` (0, default) | None of the differences below. |
| `tuning` (1) | `sendfile on` and `tcp_nopush on` leave file reads and TCP writes to PACE. On macOS, `worker_cpu_affinity auto` leaves scheduling to the OS. PACEND uses its own tables regardless of the `_hash_max_size` and `_hash_bucket_size` settings for `types`, `server_names`, `variables` and `map`. |
| `behavior` (2) | `proxy_cache_path` allocates a memory budget per location with no disk cache. `return 444` sends an HTTP response. PACE handles the upgrade headers listed below automatically. |
| `policy` (3) | `ssl_prefer_server_ciphers off` still uses server order. With a non-root master, `user` leaves the process identity unchanged. |

The header exceptions are `proxy_set_header Connection` with `""`, `upgrade` or a defined `$connection_upgrade` and `proxy_set_header Upgrade $http_upgrade`. Unknown directives, invalid arguments and unsupported controls such as `limit_req` still fail at every level.

On macOS, to leave CPU scheduling to the OS while keeping `worker_cpu_affinity auto`, use the same flag for checking and starting the service. Both commands warn even with `-q`. On Linux and FreeBSD, omit `--compat-level tuning` for this example.

```sh
mkdir -p conf/logs
./nginx -t -p "$PWD/conf" -c nginx.conf -g 'worker_cpu_affinity auto;' --compat-level tuning
./nginx -p "$PWD/conf" -c nginx.conf -g 'worker_cpu_affinity auto;' --compat-level tuning
```

Only the command line can set the level. An included file or `-g` cannot raise it. A reload uses the running master's level, regardless of flags on `-s reload`. A rejected reload keeps the previous configuration active. Restart to change the level. This option does not apply to TOML.

## Not supported

Each of these stops the configuration check. The right column says whether you can remove the line or need another solution.

| Directive | What to do |
|---|---|
| `use`, `pcre_jit`, `open_file_cache`, `reset_timedout_connection` | Remove. These only tune Nginx itself. |
| `client_body_buffer_size`, `client_header_buffer_size`, `large_client_header_buffers` | Remove. Buffers are managed by PACE. |
| `proxy_buffers`, `proxy_buffer_size`, `proxy_busy_buffers_size`, `gzip_buffers` | Remove. Buffers are managed by PACE. |
| `gzip_proxied`, `gzip_disable`, `gzip_http_version`, `gzip_static` | Remove, then check which responses are compressed. |
| `ssl_ciphers`, `ssl_dhparam`, `ssl_stapling` | Remove if PACE's fixed selection meets your policy. |
| `proxy_connect_timeout`, `proxy_send_timeout` | Remove. `proxy_read_timeout` covers the exchange. |
| `charset` | Put it into the type, as in `default_type "text/html; charset=utf-8"`. |
| `proxy_next_upstream`, `proxy_cache_key`, `proxy_cache_bypass`, `resolver` | No equivalent. Review whether the site depends on them. |
| `limit_req`, `limit_conn`, `limit_rate`, `limit_except`, `satisfy` | Enforce limits in front of PACEND or in the application. |
| `auth_basic`, `auth_request`, `ssl_client_certificate` | Authenticate in the application, or decide in a [Lua access script](../guides/lua.md). |
| `real_ip_header`, `set_real_ip_from` | No equivalent. `allow`, `deny` and logs see only the direct peer. |
| `geo`, `split_clients`, `sub_filter`, `mirror` | No equivalent. `map` covers some uses of `geo`. |
| `load_module`, `stream`, `mail`, `grpc_pass`, `uwsgi_pass` | Keep Nginx for these services. |

If your site depends on something without an equivalent, keep it on Nginx. The [migration guide](../migration/nginx.md) shows how to test side by side.
