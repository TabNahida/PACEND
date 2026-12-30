<!-- source-hash: 43c6bae87eb9 -->

# PACED · 独立 TOML 网关

[English](README.md) · [文档目录](../README.zh.md) · [用 Nginx 配置 PACEND](../pacend/README.zh.md)

`paced` 通过 TOML 配置静态文件和请求转发。两种构建共用配置格式，编入的功能不同。选包时要同时考虑客户端和源站。

## 选择安装包

| 需求 | 安装包 | 检查 `--features` 输出 |
|---|---|---|
| 仅明文 HTTP/1.1，托管本地文件或使用数字地址回源 | `paced-…-minimal` | `http1` 和 `"crypto":"none"` |
| 域名解析、HTTPS、HTTP/2 或 HTTP/3 | `paced-…-full` | `dns`、`tls`、`http2` 和 `http3` |

[下载对应平台的压缩包和校验文件](https://github.com/TabNahida/PACEND/releases/tag/v0.1.0-alpha.2)。校验后解压，在含 `paced` 或 `paced.exe` 以及 `static.toml` 的目录开始[第一课](../tutorial/03-gateway.zh.md)。

**Windows x64。** v0.1.0-alpha.2 的两个 ZIP 使用 PACE 1.4.1，只支持 `workers = 1`。当前源码使用 PACE 1.5.0-alpha.1，支持将 TCP 连接分给多个 worker。Windows 上自动模式的 HTTP/3 仍由首个 worker 处理。教程在所有平台都用单 worker。

## 从源码构建

安装[构建工具](../reference/build.zh.md)后，在 Unix 的仓库根目录执行以下命令。精简版改用 `--gateway_profile=minimal`。生成的可执行文件名为 `paced`，xmake 构建目标名仍为 `pacend`。

```sh
xmake f -y -m release --gateway_profile=full
xmake build -y pacend
xmake run pacend --features
xmake run pacend check -c "$PWD/gateway/static.toml"
xmake run pacend run -c "$PWD/gateway/static.toml"
```

Windows 请按 [MSVC 构建步骤](../reference/build.zh.md)编译，在仓库根目录运行 `.\build\windows\x64\release\paced.exe check -c gateway\static.toml`。将 `check` 改为 `run` 即可启动服务。

## 跟踪请求

1. [托管文件，验证主机匹配](../tutorial/03-gateway.zh.md)。检查已启用的功能，再主动触发一次 404。
2. [添加代理，观察回源故障](../../gateway/tutorial.zh.md)。查看源站收到的请求，比较 502 与网关健康检查结果。
3. 查阅 [TOML 配置与指标](../../gateway/README.zh.md)，或[从 paced 1.4.1 迁移](../../gateway/MIGRATION.zh.md)。
