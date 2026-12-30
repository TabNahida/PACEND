<!-- source-hash: 00f7b9adfd6f -->

# 管理运行中的服务

[English](operations.md) · [文档目录](../README.zh.md)

## 按启动方式选择控制命令

| 启动方式 | SIGHUP | 配置变更 |
|---|---|---|
| `pacend -c FILE` | 重载证书 | 重启前台服务 |
| `paced run -c FILE` 或 `pacend run -c FILE` | 重载证书 | 检查 TOML 后重启 |
| `pacend --nginx` 或 `nginx` | 启动新一代服务进程 | 检查后发送 `-s reload` |

上表的信号适用于 Unix。Windows 中按 Ctrl+C 停止 PACED，执行 `.\paced.exe check -c static.toml` 校验后再用 `run` 启动。

仅对启用了 TLS 的网关发送 SIGHUP。未编入 TLS 的程序收到该信号可能退出。

兼容构建需要沿用启动时的前缀、主配置和全局指令。将两条命令中的前缀替换为实际目录。

```sh
pacend --nginx -p /srv/pacend -c conf/nginx.conf -t &&
  pacend --nginx -p /srv/pacend -c conf/nginx.conf -s reload
```

- 信号发送成功只表示已送达。检查错误日志，用新连接请求改动的路由。新一代启动失败时旧服务继续工作。修改 `pid`、`daemon` 或 `error_log` 需重启。
- 日志轮转后发送 `-s reopen`。`-s quit` 和 `-s stop` 都会启动停机流程。排空请求期间再次停止可能强制结束剩余子进程。
- 确认服务能读密钥和站点文件，能写日志和 PID 文件。降权后检查实际运行账户的权限。以 root 启动且配置了 `user` 时，服务子进程先绑定端口、加载证书，再降权。降权后的用户仍需能读取站点文件、重新打开日志。非 root 启动时会提示忽略 `user`。

## 核对日志和请求

兼容模式支持 `log_format`、combined、多个 `access_log` 目标、条件日志、覆盖和 `off`。内部跳转按初始路径记录一次。异步队列满时会报告并丢弃新记录。错误日志暂不按级别过滤。

TOML 网关使用 JSONL。用 DynamicUser 运行 [systemd 单元](../../gateway/pacend.service)时检查 `LogsDirectory` 的归属。为 `drain_timeout_ms` 预留足够的停机时间，避免 systemd 提前强制结束进程。

## 查看计数

管理端点应放在回环地址或限制访问。[示例](../../conf/nginx.conf)中 `/status` 使用 `pacend_status`。`workers` 表示线程数，`requests` 统计观察到的请求，`active` 是当前连接数，`accepted` 和 `rejected` 是连接计数。QUIC 单列 `quic_active` 和 `quic_accepted`。更换进程后重新计数。

TOML 模式详见[指标字典](../../gateway/README.zh.md)和[探测教程](../../gateway/tutorial.zh.md)。除了检查网关健康状态，还应实际请求一条回源路由。
