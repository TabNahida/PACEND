<!-- source-hash: e489a652a575 -->

# PACED 第二课 · 配置代理，排查 502

[English](tutorial.md) · [TOML 配置参考](README.zh.md)

网关自身正常，不代表它后面的服务也正常。这一课由网关直接提供一个页面，同时代理另一个页面，然后停掉源站，看看哪些请求会失败。

你需要在解压后的目录中打开三个终端，并准备好 Python 3.8 或更新版本和 curl。PACED 的两种构建都能使用。如果 8080 端口还被占用，例如上一课的网关还没停，请先停掉。

## 1. 在终端 A 启动源站

创建两个内容不同的页面，再用 Python 提供其中一个。这个 Python 服务器扮演你的应用。

**Linux、macOS 和 FreeBSD**

```sh
mkdir -p demo/public demo/origin
printf 'local\n' > demo/public/index.html
printf 'upstream\n' > demo/origin/index.html
python3 -m http.server 9001 --bind 127.0.0.1 --directory demo/origin
```

**Windows PowerShell**

```powershell
New-Item -ItemType Directory -Path demo/public, demo/origin
Set-Content demo/public/index.html local -Encoding ascii
Set-Content demo/origin/index.html upstream -Encoding ascii
py -3 -m http.server 9001 --bind 127.0.0.1 --directory demo/origin
```

让它保持运行。它会打印收到的每个请求，第 3 步会用到。

## 2. 在终端 B 启动网关

把下面的内容保存为 `demo/example.toml`。

```toml
listen = "127.0.0.1:8080"
workers = 1
drain_timeout_ms = 5000

[observability]
listen = "127.0.0.1:9090"
access_log = "access.jsonl"

[[site]]
hosts = ["localhost"]

[[site.files]]
prefix = "/"
directory = "public"

[[site.proxy]]
prefix = "/api"
strip_prefix = true
upstreams = ["http://127.0.0.1:9001"]
```

- 这个站点有两条路由。两个表都以 `site.` 开头，表示它们属于上方的 `[[site]]`，这些名称是[固定的](README.zh.md#各个表如何组合)。
- `/api/…` 同时匹配两个前缀，较长的那个优先。
- `strip_prefix` 会在转发前去掉 `/api`，因为源站并不知道有这个前缀。
- `[observability]` 另开一个端口，用于健康检查和指标，同时写访问日志。
- `public` 和 `access.jsonl` 都相对于 TOML 文件，所以都在 `demo` 目录里。

在包含 `demo` 的目录中校验并启动。Windows 上使用 `.\paced.exe`，PACEND 安装包使用 `./pacend`。

```sh
./paced check -c demo/example.toml
./paced run -c demo/example.toml
```

## 3. 在终端 C 比较各个端口

PowerShell 中用 `curl.exe` 代替 `curl`。

```sh
curl -fsS -H "Host: localhost" http://127.0.0.1:8080/
curl -fsS -H "Host: localhost" "http://127.0.0.1:8080/api/index.html?q=1"
curl -fsS http://127.0.0.1:9090/healthz
curl -fsS http://127.0.0.1:9090/metrics
```

| 请求 | 看什么 |
|---|---|
| `8080/` | 返回 `local`。终端 A 没有新输出，因为文件是网关自己读取的。 |
| `8080/api/index.html?q=1` | 返回 `upstream`。终端 A 显示 `GET /index.html?q=1`，已经没有 `/api`。 |
| `9090/healthz` | 返回 `ok` |
| `9090/metrics` | 找到以 `paced_requests_total` 开头的行，再发一次请求，数字会增加。 |

这里要指定 `Host` 请求头，因为站点只列出了 `localhost`，而 URL 中写的是 IP 地址。

## 4. 只停源站

在终端 A 按 Ctrl+C，让网关继续运行，再从终端 C 发送三个请求。

```sh
curl -i -H "Host: localhost" http://127.0.0.1:8080/api/index.html
curl -i -H "Host: localhost" http://127.0.0.1:8080/
curl -i http://127.0.0.1:9090/healthz
```

API 请求返回 502，本地页面和健康检查仍然返回 200。

所以只做健康检查是不够的。`/healthz` 只说明网关在运行，想及时发现源站故障，还要监控一个真正经过代理的请求。

## 5. 查看日志

在终端 B 按 Ctrl+C，打开 `demo/access.jsonl`，每一行对应一个请求。找到 `/api/index.html` 的两条记录，状态码分别是 200 和 502。第一个请求其实带有 `?q=1`，但日志里没有，因为查询参数常常包含隐私数据，所以不会记录。

**接下来** · [全部配置项](README.zh.md) · [全部指标和日志字段](observability.zh.md) · [作为服务运行](deploy.zh.md)
