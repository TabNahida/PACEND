<!-- source-hash: c71d92b77e2b -->

# PACED 第一课 · 启动站点，验证主机匹配

[English](03-gateway.md) · [PACED](../paced/README.zh.md)

两种 PACED 安装包都可以跟做。你将看到为什么请求同一地址会分别得到 200 和 404。准备两个终端、curl 和[解压后的安装包](../paced/README.zh.md)。先停止之前占用 8080 端口的示例。

## 1. 读懂示例

在程序旁找到 [static.toml](../../gateway/static.toml)，配置如下。

```toml
listen = "127.0.0.1:8080"
workers = 1

[[site]]
hosts = ["localhost", "127.0.0.1"]

[[site.files]]
prefix = "/"
directory = "public"
```

- `listen` 决定监听地址。`workers` 写在第一个表之前。本节在 Windows 等所有系统上都保持为 1。
- `[[site]]` 匹配 HTTP 的 Host 请求头。数字地址和域名可以选中同一站点。
- `[[site.files]]` 把 `/` 映射到 TOML 文件旁的 `public` 目录。访问 `/` 会读取 `public/index.html`。

## 2. 启动网关

在终端 A 执行对应平台的命令。如果已经按[源码构建步骤](../paced/README.zh.md)启动服务，直接进入第 3 步。使用集成包时，下面的 `./paced` 换成 `./pacend`。

**Linux、macOS 和 FreeBSD**

```sh
./paced --features
./paced check -c static.toml
./paced run -c static.toml
```

**Windows PowerShell**

```powershell
.\paced.exe --features
.\paced.exe check -c static.toml
.\paced.exe run -c static.toml
```

先看 JSON 中的 `gateway_only`。PACED 为 `true`，集成版为 `false`。两种独立包都有 `http1`，完整版还有 `tls`、`http2`、`http3` 和 `dns`。看到 `configuration OK` 后再启动。校验会检查配置中的目录，但不会占用端口。

## 3. 只改 Host 请求头

在终端 B 发送两个请求。PowerShell 中使用 `curl.exe`，避免调用 `curl` 别名。

```sh
curl -i http://127.0.0.1:8080/
curl -i -H "Host: other.invalid" http://127.0.0.1:8080/
```

第一个请求返回 200 和随包 HTML。第二个请求返回 404，因为 `other.invalid` 不在 `hosts` 中。两次连接都到达同一网关，测试域名无需配置 DNS。

## 4. 添加新主机名

按 Ctrl+C 停止网关。在同一目录将 `static.toml` 复制为 `local.toml`。把副本中的主机名一行改成 `hosts = ["localhost", "127.0.0.1", "other.invalid"]`。对 `local.toml` 重复第 2 步的 `check` 和 `run`，然后在终端 B 重试。

```sh
curl -i -H "Host: other.invalid" http://127.0.0.1:8080/
```

这次应返回 200。如果 `check` 失败，确认 `local.toml` 还在 `public` 目录旁边。进入下一课前请停止网关。

**下一课** · [配置代理，读取指标并排查 502](../../gateway/tutorial.zh.md) · [TOML 配置参考](../../gateway/README.zh.md)
