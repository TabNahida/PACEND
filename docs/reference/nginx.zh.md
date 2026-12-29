<!-- source-hash: d785b1a5df42 -->

# Nginx 指令兼容范围

[English](nginx.md) · [文档目录](../README.zh.md)

前台配置使用 `pacend -t -c FILE` 校验。迁移系统服务时，按[生产前缀](../migration/nginx.zh.md)再用 `pacend --nginx -t` 检查。部分指令只是兼容提示。切换前应查看警告并验证实际响应。

## 监听与进程

| 范围 | 支持的行为 |
|---|---|
| 全局与事件 | `include`、`worker_processes`、`worker_connections`。worker 是 PACE 线程。 |
| HTTP 站点 | `listen`、`default_server`、`server_name`、多地址、双栈、`backlog`、`so_keepalive`、`ipv6only=on`。双栈通配监听的站点集合需要一致。 |
| 限制 | `keepalive_timeout`、`keepalive_requests`、`client_max_body_size`、`client_header_timeout`、`client_body_timeout` 和 `send_timeout`。同端口站点共享请求限制。PACE 按连接和读写阶段计时。 |
| 主进程模式 | `daemon`、`pid`、文件型 `error_log`、`user`、`working_directory`、`worker_priority` 和 `worker_rlimit_nofile`。详见[运维指南](../guides/operations.zh.md)。 |

## 路由与重写

- 支持精确匹配 `location =`、最长前缀、`^~` 和 PCRE2 正则 `~`、`~*`。字面前缀下可嵌套 location。命名位置和 `internal` 可用于内部跳转。每次请求最多内部跳转 10 次。
- 路径会合并连续斜杠，拒绝存在歧义的点路径和编码分隔符。`allow` 和 `deny` 支持 IP 和网段。前面还有负载均衡器时，要核对直连来源地址。
- `map` 支持字符串、主机通配和正则。`set` 可用表达式构造变量。`if` 支持变量判断或比较，块内执行单条 `return` 或 `rewrite`。重写标志包括 `last`、`break`、`redirect` 和 `permanent`。[可运行的 map 示例](../tutorial/02-proxy.zh.md)

| 表达式 | 取值 |
|---|---|
| `$request_uri`、`$uri` | 原始 URI（含查询参数）、当前路由路径 |
| `$args`、`$query_string`、`$is_args`、`$arg_name` | 查询字符串、按需添加的 `?` 和单个参数 |
| `$host`、`$http_host`、`$http_x_tenant` | 解析后的主机名、原始 Host 字段、X-Tenant 字段 |
| `$request`、`$request_method`、`$scheme`、`$https`、`$server_protocol` | 请求行、方法和协议信息 |
| `$remote_addr`、`$remote_port`、`$server_addr`、`$server_port` | 对端与本地地址、端口 |
| `$content_type`、`$content_length`、`$1` 至 `$9` | 请求元数据与正则捕获 |

## 内容处理

| 处理方式 | 支持范围 |
|---|---|
| [静态文件](../guides/files.zh.md) | `root`、字面 `alias`、`index`、HTML `autoindex`、`try_files`、`error_page`、`types`、`mime.types`、`etag`、`max_ranges 0/1` |
| [反向代理](proxy.zh.md) | `upstream`、`proxy_pass`、请求头、缓冲、TLS、缓存与被动故障处理 |
| [FastCGI](../guides/files.zh.md) | TCP 与 Unix 套接字、`fastcgi_param` 和阶段超时 |
| [Lua](../guides/lua.zh.md) | 访问与内容阶段，内联或外部文件 |
| 响应 | `return`、`add_header`、`expires off/epoch/max` 或 `modified 1h30m` 等时长、`gzip`、`gzip_types`、`gzip_vary`、`gzip_min_length` 和 `gzip_comp_level` |
| [TLS](../guides/tls.zh.md) | 证书、TLS 1.2/1.3、HTTP/2 和 QUIC |

## 兼容提示与缺口

`sendfile`、`tcp_nopush` 和哈希表尺寸只作为提示。`worker_cpu_affinity auto` 由操作系统调度，`ssl_prefer_server_ciphers off` 保留 PACE 的密码套件顺序。显式 CPU 掩码、`ssl_session_cache shared:…`、`ssl_ciphers` 和关闭上游验证都会报错。

当前缺少 `limit_req`、`limit_conn`、`auth_basic`、`auth_request`、`real_ip_header`、动态代理目标、`resolver`、`proxy_next_upstream`、独立的 `proxy_connect_timeout` 和 `proxy_send_timeout`、`stream`、`mail` 与二进制模块。若业务依赖这些功能，应保留原部署，待依赖得到满足后再切换。
