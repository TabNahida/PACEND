<!-- source-hash: 90f492aabb5c -->

# PACEND · Nginx 配置与 Lua

[English](README.md) · [文档目录](../README.zh.md) · [用 TOML 配置 PACED](../paced/README.zh.md)

PACEND 直接读取 Nginx 配置文件。可以先在回环端口上试跑，保留原有 Nginx 服务。迁移前请核对[指令兼容范围](../reference/nginx.zh.md)和 [Lua 支持范围](../guides/lua.zh.md)。

## 选择安装方式

**下载预编译包。** 从[下载页](https://github.com/TabNahida/PACEND/releases/tag/v0.1.0-alpha.2)选择适用于 Linux、macOS 或 FreeBSD 的 `pacend-…-integrated.tar.gz`。用配套的 `.sha256` 文件校验并解压，进入含 `pacend` 和 `conf/` 的目录，开始[第一课](../tutorial/01-first-site.zh.md)。

**从源码构建。** 安装 [C++23 构建工具](../reference/build.zh.md)，在仓库根目录执行以下命令。

```sh
xmake f -y -m release --gateway_profile=integrated --nginx_compat=y
xmake build -y pacend
xmake run pacend -t -c "$PWD/conf/nginx.conf"
xmake run pacend -c "$PWD/conf/nginx.conf"
```

最后一条命令在前台运行。接着按[第一课](../tutorial/01-first-site.zh.md)发送请求。后续示例中，把 `./pacend` 换成 `xmake run pacend`，并在 `-c` 后使用配置文件的绝对路径。

## 按场景选择命令

| 目标 | 命令 | 延伸阅读 |
|---|---|---|
| 在终端校验并运行 | 先 `./pacend -t -c conf/nginx.conf`，再 `./pacend -c conf/nginx.conf` | [修改路由](../tutorial/01-first-site.zh.md) · [跟踪代理请求](../tutorial/02-proxy.zh.md) |
| 确认 Nginx 目录布局 | 随包示例用 `./nginx -t -p "$PWD/conf" -c nginx.conf` | [前缀、重载与回滚](../migration/nginx.zh.md) |
| 运行 LuaJIT 示例 | `./pacend -c conf/openresty.conf` | [读取请求与生成 JSON](../guides/lua.zh.md) |
| 用同一程序运行 TOML 站点 | 解压目录中先 `./pacend check -c static.toml`，再 `./pacend run -c static.toml` | [PACED 教程](../paced/README.zh.md) |

发行包中的 `nginx` 和 `openresty` 都链接到 PACEND。显式写成 `./nginx` 能避免误用 PATH 中的系统 Nginx。发送控制信号前请确认[命令行模式](../reference/cli.zh.md)。
