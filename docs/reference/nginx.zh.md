<!-- source-hash: 8868961b71e4 -->

# Nginx 指令

[English](nginx.md) · [PACEND](../pacend/README.zh.md)

这一页说明 PACEND 接受哪些 Nginx 指令，以及哪些地方和 Nginx 的行为不同。没有列出的指令，校验时会报错并给出文件名和行号。

```sh
./pacend -t -c conf/nginx.conf
./nginx -t -p "$PWD/conf" -c nginx.conf
```

前台运行的配置用第一条命令校验，作为服务运行的配置用第二条。两种方式的[区别](../pacend/README.zh.md)主要体现在下一节的指令上。

## 全局与进程

以下指令在两种方式下都能使用。

| 指令 | 可用的值 | 说明 |
|---|---|---|
| `include` | 文件和通配路径 | 相对路径从主配置文件所在目录算起 |
| `worker_processes` | `auto`、1 到 1024 | worker 是同一个进程里的线程，不是独立进程 |
| `worker_connections` | 1 到 10000000 | 乘以 worker 数，就是每个监听地址的 TCP 连接上限 |
| `worker_shutdown_timeout` | 时间 | 收到停机信号后，处理中的请求还能继续多久 |
| `worker_cpu_affinity` | `auto` | 需要 `tuning`，线程由操作系统调度 |
| `multi_accept`、`accept_mutex` | `off` | |

以下指令只能在[服务模式](../pacend/README.zh.md)下使用。前台运行时会报错，只有 `daemon off` 例外。

| 指令 | 可用的值 | 说明 |
|---|---|---|
| `user` | 用户名和可选的组名 | 非 root 启动时需要 `policy`，进程身份不变 |
| `pid`、`working_directory` | 路径 | |
| `daemon` | `on`、`off` | |
| `master_process` | `on` | |
| `error_log` | 文件或 `stderr` | 指定日志级别需要 `behavior`，不会按级别过滤。不支持 `syslog:`。 |
| `worker_priority`、`worker_rlimit_nofile` | 数字 | |
| `access_log` | `off`，或文件加格式和 `if=` | 前台运行时只接受 `off`。不支持 `syslog:`，路径中不能有变量。 |
| `log_format` | 任意模板 | 支持 `escape=default`、`json` 和 `none` |

## 站点与连接

| 指令 | 可用的值 | 与 Nginx 的差异 |
|---|---|---|
| `listen` | 端口，或 IP 地址加端口。可用参数有 `ssl`、`quic`、`http2`、`default_server`、`reuseport`、`backlog=`、`so_keepalive=`、`ipv6only=on` | 每个 `server` 都必须写。不支持主机名、Unix 套接字和 `proxy_protocol`。 |
| `server_name` | 完整域名、`*.example.com`、`_` | 不支持正则、`.example.com` 和 `example.*`。只有端口的默认站点可以省略。 |
| `client_max_body_size` | 大小，默认 1m | |
| `client_header_timeout` | 时间，默认 5s | 从新连接建立算到收完首个请求头，包括 TLS 握手 |
| `client_body_timeout` | 时间，默认 300s | 限制接收整个正文的时间，而不是两次读取的间隔 |
| `send_timeout` | 时间，默认 60s | |
| `keepalive_timeout` | 一个时间，默认 75s | 不支持第二个参数 |
| `keepalive_requests` | 数字，默认 1000 | |
| `tcp_nodelay` | `on` | 写 `off` 会报错 |
| `server_tokens` | `off` | 写 `on` 会报错 |

同一端口上的站点，正文大小、超时、长连接和 TLS 协议版本这些设置必须一致。统一写在 `http` 块里就不会冲突。同一端口有多个地址时，例如同时监听 IPv4 和 IPv6，每个地址对应的站点也要相同。

## 路由与重写

| 指令 | 可用的值 | 与 Nginx 的差异 |
|---|---|---|
| `location` | `=`、前缀、`^~`、`~`、`~*`、`@name` | 嵌套时，外层必须是普通前缀 |
| `internal` | 无参数 | |
| `return` | 200 到 599 的状态码，可带文本或 URL | `444` 需要 `behavior`，会作为普通状态码发出，不会断开连接 |
| `rewrite` | `last`、`break`、`redirect`、`permanent` | 每个请求最多内部跳转 10 次 |
| `if` | 单个变量，或用 `=`、`!=`、`~`、`~*`、`!~`、`!~*` 比较 | 块内只能有一条 `return` 或 `rewrite`。不支持 `-f` 等文件判断。 |
| `set`、`map` | 字符串和正则。`map` 还支持 `hostnames` 和 `volatile`。 | [示例](../tutorial/02-proxy.zh.md) |
| `allow`、`deny` | 地址、网段、`all` | 比较的是直接连接的对端。前面有负载均衡时，看到的是负载均衡的地址。 |

路径中的连续斜杠会合并。带有歧义的点路径或编码后的分隔符会被拒绝。

## 内容与响应

| 指令 | 可用的值 | 与 Nginx 的差异 |
|---|---|---|
| `root`、`alias` | 固定路径 | 不能用变量。`alias` 只能用在前缀或精确匹配的 location 中。 |
| `index`、`try_files`、`error_page` | 与 Nginx 相同 | |
| `autoindex` | `on`、`off` | 只输出 HTML |
| `types`、`default_type`、`etag` | 与 Nginx 相同 | 可以使用 `include mime.types` |
| `max_ranges` | 0 或 1 | 每个请求只支持一个范围 |
| `expires` | `off`、`epoch`、`max`、时间、`modified` 加时间 | |
| `add_header` | 名称、值和可选的 `always` | `Connection`、`Content-Length` 等由协议管理的头会报错 |
| `gzip`、`gzip_types`、`gzip_vary`、`gzip_min_length`、`gzip_comp_level` | 与 Nginx 相同 | |
| `pacend_status` | 无参数 | PACEND 自有的指令，以 JSON 返回[实时计数](../guides/operations.zh.md) |

详细用法见[静态文件与 FastCGI](../guides/files.zh.md)、[Lua](../guides/lua.zh.md) 和 [TLS](../guides/tls.zh.md)。

## 反向代理

这些指令如何配合使用，见[代理与缓存](proxy.zh.md)。

| 指令 | 可用的值 | 与 Nginx 的差异 |
|---|---|---|
| `proxy_pass` | `http://` 或 `https://` 加固定主机 | 唯一能用的变量是末尾的 `$request_uri`。不支持 Unix 套接字。 |
| `upstream` | `server`、`least_conn`、`keepalive`、`keepalive_timeout` | 启用的服务器设置必须相同。不支持 `backup`、`ip_hash`、`zone` 和不同的 `weight`。 |
| `proxy_http_version` | `1.1`、`2` | |
| `proxy_set_header` | 名称和值 | [转发头](proxy.zh.md)会作为一组统一生成。`Upgrade` 和 `Connection` 需要 `behavior`。 |
| `proxy_hide_header`、`proxy_intercept_errors` | 与 Nginx 相同 | |
| `proxy_read_timeout` | 时间，默认 60s | 连接和发送阶段也计算在内 |
| `proxy_buffering`、`proxy_request_buffering` | `on`、`off` | 默认行为不同，见[缓冲](proxy.zh.md) |
| `proxy_ssl_verify`、`proxy_ssl_server_name` | `on` | 始终开启，写 `off` 会报错 |
| `proxy_ssl_trusted_certificate` | PEM 文件 | |
| `proxy_cache_path`、`proxy_cache`、`proxy_cache_valid`、`proxy_cache_methods` | 见[缓存](proxy.zh.md) | `proxy_cache_path` 需要 `behavior`，缓存只保存在内存中，不写磁盘 |

## FastCGI

| 指令 | 可用的值 | 与 Nginx 的差异 |
|---|---|---|
| `fastcgi_pass` | `host:port` 或 `unix:/path` | 每个请求都新建一个连接 |
| `fastcgi_param` | 名称、值和可选的 `if_not_empty` | |
| `fastcgi_index` | 文件名 | |
| `fastcgi_connect_timeout`、`fastcgi_send_timeout`、`fastcgi_read_timeout` | 时间 | 各自限制对应阶段的总时长 |
| `fastcgi_pass_request_headers`、`fastcgi_pass_request_body` | `on`、`off` | |

## TLS 与 HTTP 版本

| 指令 | 可用的值 | 与 Nginx 的差异 |
|---|---|---|
| `ssl_certificate`、`ssl_certificate_key` | PEM 文件 | 相对路径从主配置文件所在目录算起 |
| `ssl_protocols` | `TLSv1.2`、`TLSv1.3` | |
| `ssl_session_cache` | `off`、`none` | 写 `shared:` 会报错，请使用会话票据 |
| `ssl_session_tickets`、`ssl_session_timeout` | 与 Nginx 相同 | |
| `ssl_prefer_server_ciphers` | `on`、`off` | 需要 `policy`，密码套件顺序由 PACE 决定 |
| `ssl_early_data` | `off` | |
| `http2`、`http3` | `on` | 启用 TLS 后始终支持 HTTP/2 |
| `http2_max_concurrent_streams`、`http3_max_concurrent_streams` | 1 到 10000 | |

## Lua

支持 `access_by_lua_block`、`access_by_lua_file`、`content_by_lua_block` 和 `content_by_lua_file`。可用的函数见 [Lua 指南](../guides/lua.zh.md)。

## 变量

以下变量可以用在 `return`、`rewrite`、`set`、`map`、`if`、`add_header`、`proxy_set_header`、`fastcgi_param` 和 `log_format` 的值中。

| 变量 | 取值 |
|---|---|
| `$request_uri` | 原始路径，包含查询参数 |
| `$uri` | 重写之后的当前路径 |
| `$args`、`$query_string`、`$arg_NAME` | 全部查询参数，或其中一个 |
| `$is_args` | 有查询参数时为 `?` |
| `$host`、`$http_host` | 不带端口的主机名，或原始的 `Host` 请求头 |
| `$http_NAME` | 任意请求头，例如 `$http_user_agent` |
| `$request`、`$request_method`、`$server_protocol` | 请求行、方法、协议版本 |
| `$scheme`、`$https` | `http` 或 `https`，使用 TLS 时后者为 `on` |
| `$remote_addr`、`$remote_port` | 直接连接的对端地址和端口 |
| `$server_addr`、`$server_port` | 本地地址和端口 |
| `$content_type`、`$content_length` | 对应的请求头 |
| `$1` 至 `$9` | 正则捕获的内容 |

有些变量只能用在特定位置。

| 位置 | 额外的变量 |
|---|---|
| `log_format` | `$status`、`$body_bytes_sent`、`$request_time`、`$time_local`、`$time_iso8601`、`$msec`、`$pid`、`$remote_user`、`$sent_http_NAME` |
| `fastcgi_param` | `$document_root`、`$fastcgi_script_name`、`$request_filename`、`$document_uri`、`$server_name`、`$nginx_version` |
| `proxy_set_header` | `Host` 可用 `$proxy_host`，`X-Forwarded-For` 可用 `$proxy_add_x_forwarded_for` |

PACEND 没有 HTTP 认证功能，所以 `$remote_user` 始终为空。`$cookie_NAME`、`$request_id` 和 `$upstream_*` 都不可用。

## 兼容级别

从 Alpha 3 起，PACEND 默认拒绝下表中的差异。请用实际启动服务的账号运行 `-t`。报错会指出文件、行号、实际行为和允许该设置的最低级别。每一级都包含前面的级别，请只放宽到能接受的那一级。

校验遇到第一处差异就会停下。想一次看到全部差异，可以给 `-t` 加上 `--compat-level policy`，它会为每处差异输出一条警告，并标出所需的级别。

| `--compat-level` | 这一级额外允许的差异 |
|---|---|
| `strict`（0，默认） | 不允许下列差异。 |
| `tuning`（1） | `sendfile` 和 `tcp_nopush` 不改变 PACE 读取文件和写入 TCP 的方式。`worker_cpu_affinity auto` 仍由操作系统调度线程。`types`、`server_names`、`variables` 和 `map` 的 `_hash_max_size`、`_hash_bucket_size` 设置不影响 PACEND 的查找表。 |
| `behavior`（2） | `error_log` 只使用日志目的地，不按指定级别过滤。`proxy_cache_path` 为每个 location 单独分配内存预算，不写磁盘。`proxy_cache_methods` 不能让 HEAD 命中缓存。`return 444` 会发出 HTTP 响应。下方列出的升级请求头由 PACE 自动处理。 |
| `policy`（3） | `ssl_prefer_server_ciphers` 无论开关，密码套件顺序都由 PACE 决定。主进程以非 root 身份启动时，`user` 不改变进程身份。 |

请求头例外仅限 `proxy_set_header Connection` 的值为 `""`、`upgrade` 或已定义的 `$connection_upgrade`，以及 `proxy_set_header Upgrade $http_upgrade`。未知指令、参数错误和 `limit_req` 等不支持的控制指令在所有级别下都会报错。

例如，想保留自动绑核的配置，同时接受由操作系统调度线程，校验和启动时都要带上相同的选项。即使加了 `-q`，两条命令也会给出警告。这里也可以写成 `--compat-level=1`。

```sh
mkdir -p conf/logs
./nginx -t -p "$PWD/conf" -c nginx.conf -g 'worker_cpu_affinity auto;' --compat-level tuning
./nginx -p "$PWD/conf" -c nginx.conf -g 'worker_cpu_affinity auto;' --compat-level tuning
```

只有命令行能设置级别。配置文件、`include` 和 `-g` 都不能自行放宽限制。重载沿用主进程启动时的级别，给 `-s reload` 加参数也无法改变它。重载失败时旧配置继续生效。要改变级别，请重启服务。此选项不适用于 TOML。

## 不支持的指令

出现以下指令时校验会失败。右栏说明可以直接删掉，还是需要另想办法。

| 指令 | 怎么处理 |
|---|---|
| `use`、`pcre_jit`、`open_file_cache`、`reset_timedout_connection` | 删掉。它们只用来调整 Nginx 自身。 |
| `client_body_buffer_size`、`client_header_buffer_size`、`large_client_header_buffers` | 删掉。缓冲由 PACE 管理。 |
| `proxy_buffers`、`proxy_buffer_size`、`proxy_busy_buffers_size`、`gzip_buffers` | 删掉。缓冲由 PACE 管理。 |
| `gzip_proxied`、`gzip_disable`、`gzip_http_version`、`gzip_static` | 删掉，然后检查哪些响应会被压缩。 |
| `ssl_ciphers`、`ssl_dhparam`、`ssl_ecdh_curve`、`ssl_stapling` | 如果 PACE 固定的选择符合你的安全要求，就删掉。 |
| `proxy_connect_timeout`、`proxy_send_timeout` | 删掉。`proxy_read_timeout` 已经涵盖整个过程。 |
| `proxy_redirect` | 值为 `off` 时删掉。其他情况需要让源站在 `Location` 中直接返回对外的 URL。 |
| `charset` | 写进类型里，例如 `default_type "text/html; charset=utf-8"`。 |
| `proxy_next_upstream`、`proxy_cache_key`、`proxy_cache_bypass`、`resolver` | 没有对应功能，请确认站点是否依赖它们。 |
| `limit_req`、`limit_conn`、`limit_rate`、`limit_except`、`satisfy` | 在 PACEND 前面一层或应用中限制。 |
| `auth_basic`、`auth_request`、`ssl_client_certificate` | 在应用中认证，或用 [Lua 访问脚本](../guides/lua.zh.md)判断。 |
| `real_ip_header`、`set_real_ip_from` | 没有对应功能。`allow`、`deny` 和日志只能看到直接连接的对端。 |
| `geo`、`split_clients`、`sub_filter`、`mirror` | 没有对应功能，`geo` 的部分用法可以改用 `map`。 |
| `load_module`、`stream`、`mail`、`grpc_pass`、`uwsgi_pass` | 这类服务请继续使用 Nginx。 |

如果站点依赖某个没有替代办法的功能，建议继续留在 Nginx 上。[迁移指南](../migration/nginx.zh.md)介绍了怎么并行测试。
