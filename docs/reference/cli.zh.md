<!-- source-hash: f0161ee95273 -->

# 命令行与路径解析

[English](cli.md) · [文档目录](../README.zh.md)

先根据可执行文件名判断是否进入兼容模式，再由子命令选择 TOML 或集成版前台服务。文件扩展名不会改变解析器。

## 前台运行 Nginx 配置

```sh
pacend -t -c conf/nginx.conf
pacend -p "$PWD/conf" -c nginx.conf
```

`pacend` 默认读取当前目录的 `conf/nginx.conf`。指定 `-p` 时，相对的主配置路径和资源路径基于该前缀。省略时，资源路径基于主配置目录。相对的 include 始终基于主配置目录。

| 选项 | 用途 |
|---|---|
| `-t`、`--check-config` | 解析、校验，不绑定端口。加 `-q` 抑制提示信息。 |
| `-c FILE`、`--config FILE` | 选择主配置。 |
| `-v`、`-V` | 显示程序版本、PACE 版本和 LuaJIT 启用情况。 |

## Nginx 服务命令

以 `--nginx_compat=y` 构建，使用 `nginx`、`openresty` 这个程序名或执行 `pacend --nginx`。`openresty` 这个名称只选择兼容入口，脚本能力取决于是否编入 Lua。

| 选项 | 用途 |
|---|---|
| `-V` | 查看编译时前缀、PID 等路径。 |
| `-p PREFIX -c FILE` | 在前缀下查找主配置。 |
| `-t`、`-T`、`-q` | 检查、检查并输出配置原文、抑制成功提示。原文可能包含凭据。 |
| `-g 'DIRECTIVES'`、`-e FILE` | 补充全局指令或指定错误日志。 |
| `-s reload\|reopen\|quit\|stop` | 控制持有该 PID 文件的主进程。 |

[部署路径与回滚](../migration/nginx.zh.md) · [信号语义](../guides/operations.zh.md)

## TOML 命令

以下命令从 PACED 解压目录执行。Windows 使用 `.\paced.exe`，PACEND 集成包使用 `./pacend`。在源码仓库中，示例配置位于 `gateway/`。

```sh
./paced --version
./paced --features
./paced check -c static.toml
./paced run -c static.toml
```

TOML 内部的路径相对配置文件解析。`check` 检查目录、证书和编译能力，不连接上游、打开日志或绑定端口。`run` 前台启动。成功返回 0，配置或运行失败返回 1，网关命令格式错误返回 2。

`--features` 输出 JSON。`version` 是应用版本，`pace_version` 是链接的库版本，`gateway_only` 表明是否为独立版，`crypto` 和 `features` 描述网关能力。集成版是否支持 Lua 可用 `-v` 检查。
