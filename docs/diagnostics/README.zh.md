<!-- source-hash: 1b562a39a0a2 -->

# 故障排查

[English](README.md) · [文档目录](../README.zh.md)

使用部署时的可执行文件、账号和工作目录复现。记录 `pacend --features` 和[启动命令](../reference/cli.zh.md)。分享配置和日志前清除敏感信息。

## 启动与重载

| 现象 | 优先检查 |
|---|---|---|
| TOML 被报为未知指令 | 使用 `pacend check -c FILE`。程序名为 `nginx` 时会进入兼容模式。 |
| 找不到 include 或证书 | 核对 `-p` 和主配置目录。TOML 路径相对配置文件解析。 |
| 校验通过却无法启动 | 检查 TCP 和 UDP 端口占用、日志权限与 PID 目录。校验阶段不绑定端口。 |
| `no PACEND master owns` | 对照运行中主进程的 PID 路径和前缀。过期 PID 文件不能用于发送信号。 |
| SIGHUP 后内容没变 | 确认[入口是否重载配置](../guides/operations.zh.md)，查看错误日志中新进程是否启动失败。 |

## 请求链路

1. 遇到 404 时显式发送配置中的 Host，检查所选站点、精确 location 和最终文件路径。TLS 场景用 [curl 的 --resolve](../guides/tls.zh.md) 同时测试 SNI。
2. 遇到 502 时从网关机器直连源站。检查构建是否支持 DNS、实际转发的 URI 和上游 CA。用[回环代理示例](../tutorial/02-proxy.zh.md)单独检查改写逻辑。
3. 收到不完整的 200 时比较实际字节数与 Content-Length。[流式转发](../reference/proxy.zh.md)发出响应头后，源站故障可能导致连接关闭，此时状态码无法更改。
4. 吞吐下降时先检查协商协议、错误数、正文大小、日志和 CPU 分配，再调整缓冲。参见[配对测试](../performance/README.zh.md)。
