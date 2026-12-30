<!-- source-hash: 82d5a5fa8f86 -->

# PACEND · Nginx 配置与 Lua

[English](README.md) · [文档目录](../README.zh.md)

PACEND 是一个直接读取 `nginx.conf` 的 Web 服务器，可以托管静态文件、反向代理、对接 FastCGI，也能运行 LuaJIT 脚本。它不需要安装 Nginx，也不会去调用 Nginx。

PACEND 实现了 Nginx 的一个子集。未知指令一定会报错。遇到 `sendfile on` 这类能识别却无法执行的设置时，默认也会报错。请按报错里的文件名和行号核对配置，再查阅[兼容级别](../reference/nginx.zh.md#兼容级别)，决定是否放宽限制。

## 上手步骤

1. [安装 `integrated` 压缩包](../install.zh.md)，或者[从源码构建](../reference/build.zh.md)。
2. [启动站点，修改路由](../tutorial/01-first-site.zh.md)，熟悉校验、启动和停止的流程。
3. [追踪反向代理](../tutorial/02-proxy.zh.md)，看清路径在转发过程中怎么变化。

试用 PACEND 不会影响同一台机器上的 Nginx 服务。示例只使用回环地址和普通用户可用的端口。

## 前台运行还是服务模式

同一个程序有两种运行方式，能接受的配置略有不同。

| | 前台运行 | 服务模式 |
|---|---|---|
| 启动命令 | `./pacend -c conf/nginx.conf` | `./nginx`、`./openresty` 或 `./pacend --nginx` |
| 进程 | 单个进程，留在当前终端 | 主进程加可替换的子进程，和 Nginx 类似 |
| 改完配置后 | 重启 | 执行 `-s reload`，处理中的请求由旧进程收尾 |
| `user`、`pid`、`error_log`、`log_format`、日志文件 | 会报错 | 支持 |
| 适合 | 试用、容器、systemd | 替换现有的 Nginx 服务 |

发行版自带的 `nginx.conf` 几乎都写了 `user` 和 `pid`，所以要用服务模式校验。压缩包里的 `nginx` 和 `openresty` 都是指向 `pacend` 的链接。运行时记得写成 `./nginx`，否则终端可能会启动系统里安装的 Nginx。

```sh
./nginx -t -p "$PWD/conf" -c nginx.conf
```

## 接下来看什么

- **迁移站点** · 先核对[支持的指令](../reference/nginx.zh.md)，再按[迁移步骤](../migration/nginx.zh.md)操作。
- **运行 Lua** · 启动 `./pacend -c conf/openresty.conf`，对照 [Lua 指南](../guides/lua.zh.md)阅读。
- **准备上线** · 配置 [TLS 与 HTTP/3](../guides/tls.zh.md)，了解怎么[重载配置和轮转日志](../guides/operations.zh.md)。
- **改用 TOML** · PACEND 也支持 `./pacend check` 和 `./pacend run`，配置写法见 [PACED](../paced/README.zh.md)。
