<!-- source-hash: d3fa377cd381 -->

# PACED 第一课 · 启动站点，验证 Host 匹配

[English](03-gateway.md) · [PACED](../paced/README.zh.md)

这一课运行自带的 TOML 站点，并弄清一个问题：为什么请求同一个地址，有时返回 200，有时返回 404？答案是主机名，它决定了由哪个站点来处理请求。

你需要两个终端、curl，以及[解压好的 PACED 安装包](../install.zh.md)，`full` 和 `minimal` 都可以。使用 PACEND 安装包也能跟做，把 `./paced` 换成 `./pacend` 即可。

## 1. 读懂配置

打开解压目录里的 [static.toml](../../gateway/static.toml)。

```toml
listen = "127.0.0.1:8080"
workers = 1

[[site]]
hosts = ["localhost", "127.0.0.1"]

[[site.files]]
prefix = "/"
directory = "public"
```

- `listen` 是监听的地址和端口，`workers` 是线程数。它们对整个网关生效，所以写在第一个表之前。
- `[[site]]` 开始一个站点，`hosts` 列出它响应哪些主机名。
- `[[site.files]]` 对外提供 `public` 目录，这个目录就在 TOML 文件旁边。

## 2. 校验并启动

在终端 A 中执行。

**Linux、macOS 和 FreeBSD**

```sh
./paced check -c static.toml
./paced run -c static.toml
```

**Windows PowerShell**

```powershell
.\paced.exe check -c static.toml
.\paced.exe run -c static.toml
```

`check` 应当输出 `configuration OK`。随后 `run` 会输出监听地址，并一直在前台运行。

> 如果你是[从源码构建](../reference/build.zh.md)的，把 `./paced` 换成 `xmake run pacend`，配置文件写完整路径，例如 `"$PWD/gateway/static.toml"`。

## 3. 只改主机名

在终端 B 中发送两个请求。PowerShell 中要输入 `curl.exe`，避免用到内置的别名。

```sh
curl -i http://127.0.0.1:8080/
curl -i -H "Host: other.invalid" http://127.0.0.1:8080/
```

第一个返回 200 和 HTML 页面。第二个访问的是同一个地址、同一个路径，却返回 404，因为它声称要找 `other.invalid`，而没有站点列出这个名字。

浏览器会根据地址栏自动填写 `Host` 请求头。用 curl 可以自己指定，因此域名还没有生效时，也能提前测试站点。

## 4. 添加主机名

在终端 A 按 Ctrl+C，在同一目录下把 `static.toml` 复制为 `local.toml`，加上新的主机名。

```toml
listen = "127.0.0.1:8080"
workers = 1

[[site]]
hosts = ["localhost", "127.0.0.1", "other.invalid"]

[[site.files]]
prefix = "/"
directory = "public"
```

改用 `local.toml` 重新校验并启动，再发送第二个请求，这次会返回 200。

## 5. 故意写错

停止网关，把 `local.toml` 中的 `directory` 改成 `directori`，再执行 `check`。错误信息会指出这个名字的位置。改回来以后，再把 `"public"` 改成 `"missing"`。这次 `check` 会提示目录有问题，因为它还会确认配置引用的文件确实存在。

**下一课** · [配置代理，排查 502](../../gateway/tutorial.zh.md)
