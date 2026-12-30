<!-- source-hash: 556cc2eee5d9 -->

# 从 Nginx 迁移

[English](nginx.md) · [PACEND](../pacend/README.zh.md)

如果现有的 Nginx 配置只用到了[支持的指令](../reference/nginx.zh.md)，就可以交给 PACEND 接管。这篇指南先检查这一点，再用副本演练，最后才切换服务。在最后一步之前，你的 Nginx 会一直照常运行，随时可以退回去。

你需要一个 [`integrated` 安装包](../install.zh.md)。

## 1. 检查配置

用安装包里的 `nginx` 命令检查你实际使用的配置。开头的 `./` 不能省略，只写 `nginx` 会启动系统里已经安装的那个。

```sh
sudo ./nginx -t -p /etc/nginx -c /etc/nginx/nginx.conf
```

这一步只读取文件。遇到第一条不支持的指令时会停下，并给出文件名和行号。可以在[不支持的指令](../reference/nginx.zh.md)中查找，确认能否删除。如果报错里列出了[兼容级别](../reference/nginx.zh.md#兼容级别)，请先确认能否接受实际行为。例如，`--compat-level tuning` 可以让 `sendfile on` 留在配置里并给出警告。服务启动命令也要带上这个选项。只替换软链接仍会使用 `strict`。

如果站点依赖某个没有替代办法的功能，这部分就继续使用 Nginx。

## 2. 用副本演练

**第 1 步** · 复制整个配置目录。在副本中，把 `listen` 改成 1024 以上的空闲端口，把 `pid` 和日志文件改到新的路径，并修正使用绝对路径的 `include`。PID 文件和日志所在的目录要提前建好，缺少时校验不会提示。

**第 2 步** · 用将来运行服务的账户启动副本。

```sh
./nginx -t -p /srv/pacend-test -c nginx.conf
./nginx -p /srv/pacend-test -c nginx.conf
```

**第 3 步** · 对你关心的部分，比较两台服务器的响应。

- 默认站点、每个域名，以及未知主机名
- 重定向、错误页面和 POST 请求
- 应用收到的 `Host` 和 `X-Forwarded-For`，因为 [PACEND 会丢弃传入的转发链](../reference/proxy.zh.md)
- 源站停止时的表现
- 每张证书对应的 HTTPS

**第 4 步** · 试一次[重载和日志轮转](../guides/operations.zh.md)，并故意写错配置再重载一次。最后用 `-s quit` 停掉副本。

## 3. 切换

主进程、PID 文件和信号的用法都和 Nginx 一样，所以现有的服务定义通常只需要换一个程序路径。把 PACEND 以自己的名字安装，原来的 Nginx 保留不动。

```sh
sudo install -m 755 pacend /usr/local/bin/pacend
```

在服务定义中，把 Nginx 程序换成 `/usr/local/bin/pacend --nginx`，并用 `-p` 和 `-c` 明确写出路径，当前安装使用的值可以用 `nginx -V` 查看。然后停止 Nginx，启动修改后的服务。两者不能同时使用相同的端口，所以会有短暂的中断。

最后确认响应请求的是 PACEND。`/usr/local/bin/pacend --nginx -V` 会显示版本，错误日志中不应出现新的消息。

## 4. 回滚

停止 PACEND，恢复原来的服务定义，启动 Nginx，再用之前的请求确认一切恢复正常。在 PACEND 稳定运行一段时间之前，请保留旧程序和旧的服务定义。

## 匹配发行版的路径

不写 `-p` 和 `-c` 时，PACEND 使用 `/usr/local/nginx` 下的内置路径。想直接替换发行版的软件包，可以[从源码构建](../reference/build.zh.md)，填入该软件包的路径，这些路径可以用 `nginx -V` 查看。

| 选项 | 默认值 |
|---|---|
| `--nginx_prefix` | `/usr/local/nginx` |
| `--nginx_conf` | `conf/nginx.conf` |
| `--nginx_pid` | `logs/nginx.pid` |
| `--nginx_error_log` | `logs/error.log` |
| `--nginx_access_log` | `logs/access.log` |

下面的例子对应常见的 `/etc/nginx` 目录布局。

```sh
xmake f -c -m release -y --nginx_compat=y \
  --nginx_prefix=/usr/share/nginx --nginx_conf=/etc/nginx/nginx.conf \
  --nginx_pid=/run/nginx.pid --nginx_error_log=/var/log/nginx/error.log \
  --nginx_access_log=/var/log/nginx/access.log
xmake build -y pacend
xmake run pacend --nginx -V
```

## 已经测试过的配置

Debian 13 软件包中 Nginx 1.26.3 的配置和默认站点，不经修改就能在 80 端口运行，IPv4 和 IPv6 都正常，也测试了以 `www-data` 身份重载。Nginx 1.28.0 源码中的示例配置通过了校验，并能正常返回页面。使用其他模块的配置需要自行测试。
