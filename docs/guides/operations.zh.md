<!-- source-hash: 4ea5928148e7 -->

# 运行、重载与监控

[English](operations.md) · [文档首页](../README.zh.md)

这篇指南介绍服务器运行期间的日常操作：修改配置、更新证书、轮转日志和查看计数。具体怎么做，取决于服务器是如何启动的。

## 先确认启动方式

| 启动命令 | 修改配置后 | 更新证书后 |
|---|---|---|
| `pacend -c FILE` | 重启 | 发送 `SIGHUP` |
| `paced run -c FILE` 或 `pacend run -c FILE` | 重启 | 发送 `SIGHUP` |
| `nginx` 或 `pacend --nginx` | `-s reload` | `-s reload` |

只有最后一种，也就是[服务模式](../pacend/README.zh.md)，可以不停机加载新配置。其他方式都要先校验再重启。

`SIGHUP` 有两个例外。PACED 的 `minimal` 构建不含 TLS，收到这个信号会直接退出。Windows 没有这个信号，需要按 Ctrl+C 停止 PACED，再重新启动。

## 在服务模式下重载

要使用和启动时相同的前缀与配置文件，因为它们用来找到正在运行的服务器。请把 `/srv/pacend` 换成你的路径。

```sh
./nginx -t -p /srv/pacend -c conf/nginx.conf &&
  ./nginx -p /srv/pacend -c conf/nginx.conf -s reload
```

如果启动时使用了 `--compat-level`，校验命令也要带上相同的选项。否则校验会比重载更严格，因为重载始终沿用启动时的级别。

新配置会在另一个进程中启动，准备好以后接管新连接，旧进程处理完手上的请求再退出。这段时间里两个进程都会占用内存。

**即使新配置无法启动，重载命令也会显示成功**，因为它只负责送达信号。这时旧配置会继续运行，默认级别下错误日志中会出现 `reload failed, keeping previous configuration`。每次重载后都应该查看日志，并请求一个改动过的页面。

修改 `pid`、`daemon` 和 `error_log` 后需要完整重启。

Alpha 3 之后的 `main` 分支会记录达到或高于 `error_log` 指定级别的服务日志。级别从低到高是 `debug`、`info`、`notice`、`warn`、`error`（默认）、`crit`、`alert`、`emerg`。例如，`error_log logs/error.log notice;` 会记录成功的重载。默认级别只记录失败的重载。命令行校验信息和兼容警告不受这个级别限制。

## 重载证书

服务器在前台运行时，直接向进程发送信号，例如 `kill -HUP PID`。PACED 成功后会输出 `certificates reloaded`。新文件无效时，会继续使用旧证书。验证时要新建连接，因为已有连接仍然使用旧证书。

## 停止

Ctrl+C、`SIGTERM` 和 `-s quit` 都会等待处理中的请求完成。等待时间在 Nginx 配置中由 `worker_shutdown_timeout` 决定，在 TOML 中由 `drain_timeout_ms` 决定。使用服务管理器时，它的停止时限要设得更长，否则进程会被提前结束。

`-s stop` 开始时同样会正常停机，再发送一次就会立刻结束剩余的进程。

## 轮转日志

在服务模式下，先改名，再通知服务器打开新文件。

```sh
mv /srv/pacend/logs/access.log /srv/pacend/logs/access.log.1
./nginx -p /srv/pacend -c conf/nginx.conf -s reopen
```

运行 TOML 的网关会一直写入改名后的文件，直到重启。

访问日志由后台写入。磁盘跟不上时，会丢弃新的日志，不会拖慢请求。服务模式会在日志级别允许时给出警告，使用 TOML 时可以通过[指标](../../gateway/observability.zh.md)查看丢弃的数量。

## 权限

以 root 启动服务模式并设置了 `user` 时，服务器会先以 root 身份打开端口、读取证书，再切换到指定用户。这个用户要能读取站点文件，也要能写日志。非 root 主进程遇到 `user` 默认会报错。使用 [`--compat-level policy`](../reference/nginx.zh.md#兼容级别) 后会给出警告，进程身份不变。

安装后遇到的问题大多出在这里，所以请用真正的服务账户测试，不要用你自己的账户。

## 监控服务器

使用 Nginx 配置时，`pacend_status` 以 JSON 返回计数，[示例配置](../../conf/nginx.conf)把它放在 `/status`。用于公开站点之前，要先限制访问。

```sh
curl http://127.0.0.1:8080/status
```

| 字段 | 说明 |
|---|---|
| `workers` | 工作线程数 |
| `requests`、`active` | 累计请求数和正在处理的请求数 |
| `accepted`、`rejected` | 已接受的 TCP 连接数，以及因达到上限而拒绝的连接数 |
| `quic_accepted`、`quic_active` | HTTP/3 连接的累计数和当前数 |

重启后计数会归零。重载后也一样，因为换成了新的进程。

TOML 网关则提供[健康检查、Prometheus 指标和 JSON 日志](../../gateway/observability.zh.md)。无论哪种方式，都应该另外用真实请求监控每个重要的源站，因为服务器正常时，源站仍可能已经停止工作。
