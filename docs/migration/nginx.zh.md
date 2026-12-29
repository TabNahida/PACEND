<!-- source-hash: 5e78df60d2e5 -->

# 从 Nginx 迁移

[English](nginx.md) · [文档目录](../README.zh.md)

保留当前可执行文件和服务定义，便于回滚。PACEND 自行处理支持的指令，没有调用系统 Nginx 的回退路径。先按[兼容参考](../reference/nginx.zh.md)核对主文件及全部 include。

## 对齐安装布局

查看原服务的启动命令、环境和 `nginx -V` 输出。下表是 PACEND 兼容构建的默认值。绝对路径不受前缀影响。

| xmake 选项 | 默认值 |
|---|---|
| `--nginx_prefix` | `/usr/local/nginx` |
| `--nginx_conf` | `conf/nginx.conf` |
| `--nginx_pid` | `logs/nginx.pid` |
| `--nginx_error_log` | `logs/error.log` |
| `--nginx_access_log` | `logs/access.log` |

对于使用 `/etc/nginx` 的发行版，按实际目录调整下面的参数。测试时使用新程序的绝对路径，避免调用原有命令。

```sh
xmake f -c -m release -y --nginx_compat=y \
  --nginx_prefix=/usr/share/nginx --nginx_conf=/etc/nginx/nginx.conf \
  --nginx_pid=/run/nginx.pid --nginx_error_log=/var/log/nginx/error.log \
  --nginx_access_log=/var/log/nginx/access.log
xmake build -y pacend
xmake run pacend --nginx -V
xmake run pacend --nginx -t
```

## 在回环地址演练

1. 复制配置树到演练目录，使用独立的 PID、日志文件和空闲回环端口，检查绝对路径的 include，并创建可写的日志目录。
2. 用目标服务账号执行 `pacend --nginx -t -p PREFIX -c conf/nginx.conf`，逐条查看警告。再去掉 `-t` 启动。
3. 检查默认站点、具名站点、跳转、POST 正文、TLS、缓存绕过和源站故障。测试一次有效重载、一次无效重载和日志轮转。[运维指南](../guides/operations.zh.md)列出了预期行为。

## 切换与回滚

复用原监听地址或 PID 路径前，先停止旧服务。把测过的程序安装到固定路径，将原 `nginx` 命令链接到它，或把服务命令改为 `pacend --nginx`。使用服务管理器启动，核对 `-V`、实际响应和错误日志。替换软链接不会自动更换运行中的进程。

如验证失败，先排空 PACEND，再恢复旧程序或启动命令和配置，启动原服务，重复相同的探测。

## 已有验证记录

Debian 13 的 Nginx 1.26.3 软件包配置和默认站点曾在隔离环境中原样运行，IPv4 和 IPv6 均监听 80，重载前后工作用户都是 `www-data`。Nginx 1.28.0 源码示例也通过校验，并在临时回环端口验证了首页和错误页。自定义模块和本地策略仍需单独演练。
