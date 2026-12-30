<!-- source-hash: e59ad77b55f7 -->

# 故障排查

[English](diagnostics.md) · [文档首页](README.zh.md)

请按现象查找。测试时要使用和服务相同的程序、配置和账户，因为很多问题只在那种环境下出现。向别人求助时，请附上 `./pacend -v` 或 `./paced --features` 的输出，并删掉配置中的密码和密钥。

## 服务器无法启动

| 看到什么 | 原因和解决办法 |
|---|---|
| `unknown or misplaced directive` | PACEND 不认识这条指令，或者它写错了位置，可以[查指令表](reference/nginx.zh.md) |
| `user`、`pid`、`error_log` 或 `log_format` 出现同样的提示 | 这些指令需要[服务模式](pacend/README.zh.md)，请用 `./nginx` 代替 `./pacend` |
| TOML 文件出现同样的提示 | 使用 `./pacend run -c FILE`。不写 `run` 时，PACEND 会按 Nginx 配置解析。 |
| `To accept this difference, specify --compat-level …` | 从 Alpha 3 起，PACEND 会拒绝无法按原意执行的设置。可以删掉这一行，或者用[兼容级别](reference/nginx.zh.md#兼容级别)放行。 |
| `unknown_key` | TOML 中的名称拼写有误，全局配置写到了某个 `[表]` 后面，或者把 `site` 这样的[固定表名](../gateway/README.zh.md#各个表如何组合)换成了别的 |
| `syntax_error`，指向 `[site]` | 可以重复的表要用双方括号，写成 `[[site]]` |
| 找不到文件、目录或证书 | 相对路径的[起始目录](reference/cli.zh.md)和你想的不同 |
| 校验通过，启动却失败 | 端口被占用，或者日志、PID 所在的目录不存在或不可写。校验不检查这些。 |
| Windows 上不接受 `workers` 的值 | 检查[安装版本](install.zh.md)。Windows 版 Alpha 2 要求 `workers = 1`，Alpha 3 支持多个 TCP worker。 |
| 端口权限不足 | 很多系统上，1024 以下的端口需要 root 权限，请换成更大的端口号 |

## 修改没有生效

- **前台和 TOML** · 修改配置后需要重启，`SIGHUP` 只会重载证书。
- **服务模式** · 即使新配置无法启动，`-s reload` 也会显示成功。请在错误日志中查找 `reload failed`。
- **`no PACEND master owns`** · 命令找错了 PID 文件的位置，或者服务器没有运行。请重复启动时的 `-p` 和 `-c` 选项。
- **内容还是旧的** · 检查缓存。网关和浏览器各有一份，网关的缓存最多会保留一分钟。

## 文件存在却返回 404

1. 检查主机名。TOML 网关对 `hosts` 之外的主机名都返回 404，可以用 `curl -H "Host: your.name"` 测试。
2. 检查路由。`location = /health` 不匹配 `/health/`，TOML 中则是最长的前缀优先。
3. 检查磁盘上的路径。[`root` 和 `alias`](guides/files.zh.md) 的拼接方式不同。
4. 检查是不是符号链接，服务器不会跟随符号链接。
5. 如果是代理路由，404 可能来自源站，要看源站实际收到了什么路径。

使用 HTTPS 时，请用[带 `--resolve` 的 curl](guides/tls.zh.md)，这样 TLS 握手中的主机名也是正确的。

## 502 或 504

502 表示连不上源站，或者源站的响应无效。504 表示源站响应太慢。

1. 在同一台机器上，用同一个账户直接访问源站。
2. 如果访问正常，再对照配置中的地址、端口和路径。[代理教程](tutorial/02-proxy.zh.md)演示了路径是怎么变化的。
3. 源站使用 HTTPS 时，检查证书是否匹配配置中的主机名，以及签发机构是否受信任。
4. 用域名指定源站时，检查你的构建是否支持 DNS。`minimal` 不支持。

源站出错后会被暂时跳过，所以它恢复之后，可能还会出现几次 502。

## 某个文件返回 500

超过 8 MiB 的文件无法提供。使用 TOML 时可以调大 `max_file_bytes`。提供下载时，更好的办法是代理到另一台服务器。

## 下载提前结束

状态码是 200 但内容不完整，说明源站在[流式响应](reference/proxy.zh.md)的过程中中断了，而状态码在那之前已经发出。请查看源站日志，并把收到的字节数和 `Content-Length` 对比。

## 速度比预期慢

先查看错误、响应大小和实际使用的 HTTP 版本，再考虑调整缓冲设置。[性能说明](performance.zh.md)介绍了如何公平地比较两份配置。
