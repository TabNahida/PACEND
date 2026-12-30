<!-- source-hash: 36e6263183c0 -->

# 命令行

[English](cli.md) · [文档首页](../README.zh.md)

这一页列出两个程序的命令和选项。程序根据自己的文件名和第一个参数决定做什么，和配置文件的扩展名无关。

| 命令 | 读取 | 运行方式 |
|---|---|---|
| `pacend -c FILE` | Nginx 配置 | 前台进程 |
| `nginx`、`openresty`、`pacend --nginx` | Nginx 配置 | 带主进程的服务 |
| `pacend run -c FILE`、`paced run -c FILE` | TOML | 前台进程 |

## 前台运行 Nginx 配置

```sh
./pacend -t -c conf/nginx.conf
./pacend -c conf/nginx.conf
```

| 选项 | 说明 |
|---|---|
| `-c FILE`、`--config FILE` | 配置文件，默认是 `conf/nginx.conf` |
| `-p PREFIX` | 查找配置文件和资源的起始目录 |
| `-t`、`--check-config` | 只校验配置，不占用端口 |
| `-q` | 隐藏校验成功的提示，保留警告 |
| `--compat-level LEVEL` | [按级别允许配置差异](nginx.zh.md#兼容级别)，默认 `strict` |
| `-v`、`-V` | 输出 PACEND 和 PACE 的版本，以及是否包含 LuaJIT |

## 作为服务运行 Nginx 配置

安装包中的 `nginx` 和 `openresty` 都是指向 `pacend` 的链接，三种写法的选项相同。从源码构建时，需要开启 [`--nginx_compat=y`](build.zh.md)。

```sh
mkdir -p conf/logs
./nginx -t -p "$PWD/conf" -c nginx.conf
./nginx -p "$PWD/conf" -c nginx.conf
./nginx -p "$PWD/conf" -c nginx.conf -s quit
```

PID 文件和错误日志默认写到前缀下的 `logs` 目录，所以要先创建它，目录不存在时校验也不会提示。自带的示例设置了 `daemon off`，会一直占用当前终端，最后一条命令要在第二个终端中执行。去掉这一行后，服务器会转到后台运行。

| 选项 | 说明 |
|---|---|
| `-p PREFIX` | 相对路径的起始目录 |
| `-c FILE` | 配置文件，相对于前缀 |
| `-t` | 校验配置 |
| `-T` | 校验并完整输出配置，其中可能包含密钥等敏感信息 |
| `-q` | 隐藏校验成功的提示，保留警告 |
| `--compat-level LEVEL` | [按级别允许配置差异](nginx.zh.md#兼容级别)，默认 `strict` |
| `-g 'DIRECTIVES'` | 追加全局指令 |
| `-e FILE` | 读取配置之前使用的错误日志 |
| `-s SIGNAL` | 向运行中的服务器发送 `reload`、`reopen`、`quit` 或 `stop` |
| `-v`、`-V` | 输出版本，`-V` 还会显示内置路径 |

`-s` 通过 PID 文件找到服务器，所以要重复启动时的 `-p`、`-c` 和 `-g` 选项。各个信号的作用见[运行、重载与监控](../guides/operations.zh.md)。

## TOML

```sh
./paced check -c static.toml
./paced run -c static.toml
```

| 命令 | 说明 |
|---|---|
| `check -c FILE` | 校验配置、目录和证书，不打开端口和日志，也不连接源站 |
| `run -c FILE` | 在前台运行 |
| `--version` | 输出版本和加密库 |
| `--features` | 以 JSON 输出这个构建支持的功能 |

`pacend` 也接受同样的命令。Windows 上的程序名是 `.\paced.exe`。

`--features` 的内容包括程序版本 `version`、HTTP 库版本 `pace_version`、`gateway_only`（PACED 为 `true`）、`crypto`，以及 `features`，例如 `["http1","tls","http2","http3","dns"]`。其中不包含 Lua，可以用 `pacend -v` 查看。

| 退出码 | 说明 |
|---|---|
| 0 | 成功 |
| 1 | 配置无效，或服务器运行失败 |
| 2 | 命令用法错误 |

## 相对路径从哪里算起

| | 配置文件 | 配置中的路径 | `include` |
|---|---|---|---|
| 前台 | 当前目录，或 `-p` | 配置文件所在目录，或 `-p` | 主配置文件所在目录 |
| 服务 | `-p`，或内置前缀 | 同一前缀 | 主配置文件所在目录 |
| TOML | 当前目录 | TOML 文件所在目录 | 不支持 |

证书路径始终从主配置文件所在目录算起。
