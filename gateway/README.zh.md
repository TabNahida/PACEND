<!-- source-hash: 2d0788ad3cf2 -->

# PACED · TOML 配置参考

[English](README.md) · [第一课](https://pacend.tab.homes/zh/tutorial/03-gateway/) · [代理教程](tutorial.zh.md) · [指标与日志](observability.zh.md) · [systemd 服务](deploy.zh.md)

这一页列出网关的全部配置项。命令以 `paced` 为例，使用 PACEND 安装包时把 `./paced` 换成 `./pacend`，Windows 上写 `.\paced.exe`。TOML 写法在各处都一样。

```sh
./paced check -c static.toml
./paced run -c static.toml
```

`check` 会读取配置、目录和证书，没有问题就输出 `configuration OK`。它不占用端口，不创建日志，也不连接源站，每次改完配置都可以先跑一遍。

## 完整示例

下面的网关在同一个端口提供 HTTPS 和 HTTP/3。页面来自 `public` 目录，`/api` 下的请求转发给两个源站。运行它需要 `full` 或 PACEND，以及你自己的证书文件。

```toml
listen = "0.0.0.0:8443"
workers = 1
http3 = true
max_request_bytes = 10485760

[tls]
certificate = "certs/chain.pem"
key = "certs/key.pem"

[observability]
listen = "127.0.0.1:9090"
access_log = "access.jsonl"

[[site]]
hosts = ["app.example.com"]

[[site.files]]
prefix = "/"
directory = "public"

[[site.proxy]]
prefix = "/api"
strip_prefix = true
upstreams = ["http://10.0.0.11:9001", "http://10.0.0.12:9001"]
balance = "least_connections"
forwarded = "x_forwarded"
```

记住三条规则，可以避开大部分错误。

- **顺序有影响。** `listen`、`workers` 这类配置必须写在第一个 `[表]` 之前。按 TOML 的规则，写在 `[tls]` 后面的内容都属于 `tls`。
- **路径从配置文件算起。** 上面的 `public` 指 TOML 文件旁边的目录，和你在哪里执行命令无关。
- **不认识的名字会报错。** 配置项或表名写错时 `check` 会失败，不会被忽略。

## 各个表如何组合

表名是固定的。`site` 是网关规定的关键字，不是让你替换成自己站点名称的占位符。`[[abc]]` 加 `[[abc.proxy]]` 虽然符合 TOML 语法，网关却不认识，会报 `unknown_key`。区分不同站点靠的是 `hosts`。

| 表 | 数量 | 用途 |
|---|---|---|
| `[tls]` | 最多一个 | 监听端口使用的证书 |
| `[observability]` | 最多一个 | [指标与日志](observability.zh.md) |
| `[[site]]` | 一个或多个 | 一个站点和它的主机名 |
| `[site.tls]` | 每个站点最多一个 | 只用于这个站点的证书 |
| `[[site.files]]` | 每个站点不限 | 提供文件的路由 |
| `[[site.proxy]]` | 每个站点不限 | 转发请求的路由 |

双方括号表示这个表可以重复，每写一次就增加一项。单方括号表示这个表只有一份。两种写法不能互换。

以 `site.` 开头的表，属于它上方最近的 `[[site]]`。要增加站点，就再写一次 `[[site]]`，后面接上它自己的路由。下面的例子有两个站点，第二个站点有两条代理路由。

```toml
listen = "127.0.0.1:8080"

[[site]]
hosts = ["www.example.com", "example.com"]

[[site.files]]
prefix = "/"
directory = "public"

[[site]]
hosts = ["api.example.com"]

[[site.proxy]]
prefix = "/v1"
upstreams = ["http://127.0.0.1:9001"]

[[site.proxy]]
prefix = "/v2"
upstreams = ["http://127.0.0.1:9002"]
```

站点和路由的先后顺序没有影响，网关是根据主机名和前缀来选择的。出现以下错误时，通常是结构写错了。

| `check` 的报错 | 原因 |
|---|---|
| `unknown_key`，指向某个表 | 表名不存在，例如 `[[abc]]`，或者漏写了 `site.`，例如 `[[files]]` |
| `unknown_key`，指向 `hosts` | `hosts` 写在了 `[[site.files]]` 或 `[[site.proxy]]` 后面，应当紧跟在 `[[site]]` 下面 |
| `syntax_error`，指向 `[site]` 或 `[site.proxy]` | 应该用双方括号的地方写成了单方括号 |
| `hosts: expected a nonempty array` | 站点没有写 `hosts`，或者路由写到了所属 `[[site]]` 的上方 |
| `host name already belongs to a site` | 两个站点写了同一个主机名 |
| `duplicate mount` | 同一站点的两条路由使用了相同的 `prefix` |

### 和 Nginx 对比

熟悉 Nginx 的话，可以把 `[[site]]` 看作 `server` 块，把 `hosts` 看作 `server_name`。站点数量不限，但有几处不同。

| | Nginx 配置 | TOML |
|---|---|---|
| 多个域名 | 多个 `server` 块 | 多个 `[[site]]` |
| 每个站点用自己的证书 | 支持 | 支持，使用 `[site.tls]`，同时要保留顶层的 `[tls]` |
| 不同站点监听不同端口 | 支持 | 不支持，所有站点共用一个 `listen` |
| 拆成多个文件 | 支持，使用 `include` | 支持，使用 `include`（Alpha 3 之后的 `main`） |
| 没有站点列出请求的主机名 | 交给默认站点 | 返回 404 |

需要不同端口时，可以用 [PACEND](https://pacend.tab.homes/zh/pacend/) 运行 `nginx.conf`。只是端口不同的话，也可以每个端口启动一个网关，各用一份 TOML 文件。

## 把站点拆到多个文件

从 Alpha 3 之后的 `main` 分支开始，PACED 和 PACEND 都可以从多个 TOML 文件加载站点。`-c` 仍然只指定一个入口文件。在 `public` 旁边新建 `sites` 目录，保存以下三个文件。

**`gateway.toml`**

```toml
listen = "127.0.0.1:8080"
include = ["sites/*.toml"]
```

**`sites/www.toml`**

```toml
[[site]]
hosts = ["localhost", "127.0.0.1"]

[[site.files]]
prefix = "/"
directory = "../public"
```

**`sites/api.toml`**

```toml
[[site]]
hosts = ["api.example.com"]

[[site.proxy]]
prefix = "/"
upstreams = ["http://127.0.0.1:9001"]
```

对入口文件执行校验和启动。访问 `http://127.0.0.1:8080/` 可以看到 `public/index.html`。带 `Host: api.example.com` 的请求会转发到 9001 端口，测试这条路由前请先启动源站。

```sh
./paced check -c gateway.toml
./paced run -c gateway.toml
```

- 把 `listen`、worker 设置、各项限制、`[tls]` 和 `[observability]` 留在入口文件里。`include` 写在第一个表之前。子文件可以写完整的 `[[site]]` 及其路由和证书，也可以继续引用其他文件。
- 可以用 `include = "sites/www.toml"` 引入单个文件，也可以写成路径数组。文件名中可以有一个 `*`，只匹配当前指定目录内的文件。`*.toml` 跳过点开头的隐藏文件。所有相对路径，包括证书路径，都从写下这条配置的文件所在目录算起。
- 每个文件先加载自己的站点，再按列表顺序加载引用的文件。同一个通配符匹配的文件按文件名排序。文件缺失、通配符没有匹配、重复引用、循环引用或嵌套超过 32 层都会报错。不同文件里的站点也不能用相同的主机名。
- 修改后先执行 `check`，再重启网关。重载证书不会重新读取 TOML 文件。

## 请求如何找到路由

1. 先用 `Host` 请求头选站点。完整域名优先于通配，较长的通配优先于较短的。`*.example.com` 匹配任意层级的子域名，但不包括 `example.com` 本身。没有站点列出这个主机名时，返回 404。
2. 在站点内选最长的匹配 `prefix`，代理路由和文件路由一起比较。前缀按完整的路径段匹配，所以 `/api` 能匹配 `/api/users`，不会匹配 `/apiary`。
3. 代理路由从 `upstreams` 中选一个源站，文件路由在 `directory` 下查找对应文件。

使用 HTTPS 时，如果证书不包含请求的主机名，可能在选站点之前就返回 421。

## 监听配置

这些配置写在文件最上方。

| 配置项 | 默认值 | 说明 |
|---|---|---|
| `include` | 无 | 一个文件路径或路径数组，见[把站点拆到多个文件](#把站点拆到多个文件) |
| `listen` | 必填 | 一个 IP 地址加端口，例如 `127.0.0.1:8080` 或 `[::1]:8080`。通配地址可能同时接受 IPv4 和 IPv6。 |
| `workers` | 1 | 工作线程数，1 到 256。Windows 版 Alpha 3 支持多个 TCP worker，[Alpha 2 只能用 1](https://pacend.tab.homes/zh/install/#版本差异与-windows-worker-限制)。 |
| `http3` | `false` | 同时监听相同端口的 UDP，并告知客户端可以使用 HTTP/3。需要配置 `[tls]`。 |
| `max_connections` | 不限 | 所有 worker 合计的 TCP 连接数，最大 10000000，不计 QUIC 连接 |
| `max_requests_per_connection` | 1000 | 一个连接处理多少个请求后关闭，最大 10000000 |
| `max_request_bytes` | 见下文 | 请求正文的大小上限，最大 2147483647 |

不设置 `max_request_bytes` 时，需要缓冲的正文最多 1 MiB，流式上传没有上限。设置后，两种情况使用同一个上限。

超时的单位都是毫秒，取 1 到 86400000（一天）之间的整数。

| 配置项 | 默认值 | 限制什么 |
|---|---|---|
| `accept_timeout_ms` | 5000 | 新连接从建立、TLS 握手到收完首个请求头的时间 |
| `request_timeout_ms` | 300000 | 接收一个完整请求的时间 |
| `send_timeout_ms` | 60000 | 客户端一直不接收响应数据时，最多等多久 |
| `drain_timeout_ms` | 30000 | 收到停机信号后，留给处理中请求的时间 |

## TLS

`[tls]` 写在监听配置之后的任意位置都可以。有这个表，端口就提供 HTTPS，没有则是明文 HTTP。HTTP/2 会自动协商。

| 配置项 | 说明 |
|---|---|
| `certificate` | PEM 文件，依次包含站点证书和中间证书 |
| `key` | PEM 文件，内容是未加密的私钥 |

某个站点要用单独的证书时，在对应的 `[[site]]` 下面添加 `[site.tls]`，同时写上这两项。顶层的 `[tls]` 仍然需要保留，用于其他域名。

证书续期后可以[直接重载，不用重启](https://pacend.tab.homes/zh/guides/operations/)。

## 站点

| 配置项 | 说明 |
|---|---|
| `hosts` | 必填。域名、通配域名或 IP 地址的列表，不带端口。同一个名字只能出现在一个站点中。 |

每个站点至少要有一条 `[[site.files]]` 或 `[[site.proxy]]` 路由。

## 文件路由

| `[[site.files]]` | 默认值 | 说明 |
|---|---|---|
| `prefix` | 必填 | 对外的 URL 路径，例如 `/` 或 `/assets` |
| `directory` | 必填 | 要读取的目录，执行 `check` 时必须已经存在 |
| `index` | `"index.html"` | 访问目录时返回的文件，设为空字符串则关闭 |
| `max_file_bytes` | 8388608 | 超过这个大小的文件不提供 |
| `cache_control` | `"no-cache"` | 发给客户端的 `Cache-Control` 响应头，设为空字符串则不发送 |
| `cache_bytes` | 0 | 网关内部缓存文件的内存预算，0 表示关闭 |

文件会整个读入内存，所以这种路由适合网页和静态资源，不适合大文件下载。目录里的所有内容都会公开，配置、日志和私钥要放到别处。

## 代理路由

| `[[site.proxy]]` | 默认值 | 说明 |
|---|---|---|
| `prefix` | 必填 | 要转发的 URL 路径 |
| `upstreams` | 必填 | 源站 URL 列表，例如 `http://127.0.0.1:9001` 或 `https://api.internal`。使用域名、HTTPS 或 HTTP/2 时需要 `full` 或 PACEND。 |
| `strip_prefix` | `false` | 转发前去掉 `prefix`。以 `/api` 为例，请求 `/api/users` 时源站收到 `/users`。 |
| `balance` | `"round_robin"` | 设为 `"least_connections"` 时，请求发给当前最空闲的源站 |
| `upstream_ca` | 系统根证书 | 验证 HTTPS 源站时信任的 CA，PEM 格式，修改后需要重启 |

WebSocket、SSE 和流式上传直接使用普通的代理路由，不需要额外配置。

### 发给源站的请求头

默认情况下，源站看到的 `Host` 是它自己的地址，也不会收到客户端身份信息。客户端带来的 `X-Forwarded-For` 等请求头会被删掉，因为任何人都能伪造它们。

| 配置项 | 默认值 | 说明 |
|---|---|---|
| `preserve_host` | `false` | 把客户端请求的主机名原样传给源站 |
| `upstream_authority` | 未设置 | 始终发送固定的主机名，例如 `"backend:8080"`。不能和 `preserve_host = true` 同时使用，也不会改变实际连接的地址和 TLS 证书校验的名字。 |
| `forwarded` | `"none"` | 设为 `"x_forwarded"`、`"forwarded"` 或 `"both"`，把客户端信息告诉源站 |
| `trusted_proxies` | 无 | 可信网段，例如 `["10.0.0.0/8"]`。来自这些地址的转发头会保留并追加。需要先设置 `forwarded`。 |

只有网关前面还有另一层代理时才需要设置 `trusted_proxies`。客户端直连时请不要写。

### 连接与故障

连接数上限按每个 worker、每个源站分别计算。例如 4 个 worker、2 个源站，使用默认值 64，网关最多会建立 4 × 2 × 64 = 512 个连接。

| 配置项 | 默认值 | 说明 |
|---|---|---|
| `max_connections` | 64 | 并发连接数，1 到 1000000 |
| `max_idle_connections` | 16 | 保留多少空闲连接供复用，0 到 `max_connections`。`max_connections` 小于 16 时，默认值随之降低。 |
| `max_tunnels` | 32 | 同时存在的 WebSocket 等升级连接数，0 到 1000000，设为 0 则拒绝升级 |
| `max_response_bytes` | 8388608 | 响应正文的大小上限。流式响应超出时，客户端连接会被中断。 |
| `fail_timeout_ms` | 1000 | 源站出错后，暂停向它转发多久 |

### 超时

| 配置项 | 默认值 | 限制什么 |
|---|---|---|
| `timeout_ms` | 30000 | 缓冲响应的整个往返过程，或流式响应等待响应头的时间 |
| `idle_timeout_ms` | 30000 | 空闲连接超过这个时长后不再复用 |
| `stream_idle_timeout_ms` | 60000 | 流式响应中途没有数据的时间 |
| `stream_timeout_ms` | 不限 | 流式响应的总时长，有数据传输时也计算 |
| `tunnel_idle_timeout_ms` | 300000 | 升级后的连接没有数据的时间 |
| `tunnel_timeout_ms` | 不限 | 升级后的连接的总时长 |

### 流式转发大响应

| 配置项 | 默认值 | 说明 |
|---|---|---|
| `relay_threshold` | 0 | 响应达到这个字节数时，边接收边转发。0 表示始终先缓冲。 |
| `cache_bytes` | 0 | 在内存中缓存这条路由的公开 GET 响应，0 表示关闭 |

先缓冲的好处是源站中途出错时，网关还来得及返回 502。边收边发更省内存，也能更早开始传输，但出错时 200 状态码已经发出，客户端只会看到连接中断。需要传输大文件时，可以从 `131072` 开始尝试。

流式转发只用于满足以下条件的请求：GET 且没有正文，响应为 200 且长度已知，两端都是明文 HTTP/1.1，路由没有开启缓存。它支持 Linux、macOS 和 FreeBSD。不满足条件的响应按原来的方式处理。

## 内存缓存

文件路由和代理路由的缓存相互独立，限制相同：每个条目最多保留 60 秒，大小不超过 1 MiB。因此文件修改或删除后，旧内容最多还会出现一分钟。预算只计算条目本身，不等于进程的总内存。

`cache_bytes` 控制网关内部的缓存，`cache_control` 告诉浏览器可以缓存什么，两者互不影响。

## 修改运行中的网关

TOML 改动在重启后生效。重启前先执行 `check`，避免因为配置写错导致服务中断。证书可以[通过信号重载](https://pacend.tab.homes/zh/guides/operations/)。命令行选项和退出码见[命令行参考](https://pacend.tab.homes/zh/reference/cli/)。
