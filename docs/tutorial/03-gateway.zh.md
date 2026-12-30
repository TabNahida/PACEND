<!-- source-hash: 05c296205988 -->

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
- `[[site]]` 开始一个站点，`hosts` 列出它响应哪些主机名。`site` 这个词是固定的，不要换成自己起的名字。
- `[[site.files]]` 给上方的站点添加一条路由。这里对外提供 `public` 目录，它就在 TOML 文件旁边。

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

## 5. 给新主机名单独的站点

到目前为止，两个主机名显示的是同一个页面。要让 `other.invalid` 有自己的内容，先在 `public` 旁边创建 `second` 目录，里面放一个 `index.html`，内容只写 `second`。然后修改 `local.toml`。

```toml
listen = "127.0.0.1:8080"
workers = 1

[[site]]
hosts = ["localhost", "127.0.0.1"]

[[site.files]]
prefix = "/"
directory = "public"

[[site]]
hosts = ["other.invalid"]

[[site.files]]
prefix = "/"
directory = "second"
```

第二个站点同样以 `[[site]]` 开头，双方括号的意思就是"再来一个"。每个 `[[site.files]]` 都属于它上方的 `[[site]]`，所以两条路由虽然都写了 `/`，也不会冲突。

校验并重启，再发送第 3 步的两个请求。第一个仍然返回原来的页面，第二个现在返回 `second`。

## 6. 故意写错

停止网关，每次只做下面的一处修改，然后执行 `check`。试下一处之前，先把上一处改回来。

| 修改 `local.toml` | `check` 的提示 |
|---|---|
| 把第二个 `[[site]]` 改成 `[[abc]]` | `unknown_key`。只能使用[参考页列出的表名](../../gateway/README.zh.md#各个表如何组合)。 |
| 把 `directory` 改成 `directori` | `unknown_key`，并指出拼错的位置 |
| 把 `"public"` 改成 `"missing"` | `No such file or directory` |

最后一种情况说明，`check` 不只是读取 TOML 文件，还会确认配置引用的目录确实存在。

## 7. 把第二个站点移到单独的文件

这一步需要 Alpha 3 之后的 `main` 版本。在 `local.toml` 旁边创建 `sites` 目录，把第二个 `[[site]]` 和它后面的所有内容剪切到 `sites/other.toml`。把里面的 `directory = "second"` 改成 `directory = "../second"`，因为路径从子文件所在目录算起。

在 `local.toml` 的 `workers = 1` 下面加一行 `include = ["sites/*.toml"]`。仍然用 `local.toml` 校验和启动，重复第 3 步的两个请求，结果应与第 5 步相同。更多例子见[把站点拆到多个文件](../../gateway/README.zh.md#把站点拆到多个文件)。

**下一课** · [配置代理，排查 502](../../gateway/tutorial.zh.md)
