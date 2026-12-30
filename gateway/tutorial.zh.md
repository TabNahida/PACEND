<!-- source-hash: cadaec507323 -->

# PACED 第二课 · 配置代理，排查 502

[English](tutorial.md) · [TOML 配置参考](README.zh.md)

API 已经不可用，网关还会显示健康吗？先让网关直接返回一个文件，再通过代理读取另一个文件。停掉源站，看看哪些请求会失败。准备 Python 3.8+ 和 curl，在同一解压目录打开三个终端。先停止占用 8080 的示例。两种 PACED 安装包都可以跟做。

## 1. 在终端 A 启动源站

新建 `demo` 目录，保留随包文件。创建内容不同的两个页面，只把 `demo/origin` 交给 Python 托管。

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

保持源站运行。这个终端将显示 9001 端口实际收到的请求路径。

## 2. 在终端 B 启动 PACED

把以下内容保存为 `demo/example.toml`。文件路径按配置文件所在目录解析，所以挂载的是 `demo/public`。API 请求同时匹配 `/` 和 `/api`，更长的前缀优先，转发前 `strip_prefix` 会去掉 `/api`。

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

在包含 `demo` 的目录执行以下命令。PowerShell 中使用 `.\paced.exe`，集成包使用 `./pacend`。在源码仓库中可以用 `xmake run pacend`，并传入配置文件绝对路径。

```sh
./paced check -c demo/example.toml
./paced run -c demo/example.toml
```

## 3. 在终端 C 检查三个端口

PowerShell 中请使用 `curl.exe`。示例站点只配置了 `localhost`，所以访问 8080 时请保留 `Host: localhost`。

```sh
curl -fsS -H "Host: localhost" http://127.0.0.1:8080/
curl -fsS -H "Host: localhost" "http://127.0.0.1:8080/api/index.html?q=1"
curl -fsS http://127.0.0.1:9090/healthz
curl -fsS http://127.0.0.1:9090/metrics
```

| 请求 | 观察结果 |
|---|---|
| `8080/` | 返回 `local`。终端 A 没有新请求。 |
| `8080/api/index.html?q=1` | 返回 `upstream`。终端 A 出现 `GET /index.html?q=1`。 |
| `9090/healthz` | 网关的回环管理端口返回 `ok`。 |
| `9090/metrics` | 找到以 `paced_requests_total` 开头的行。重复请求，比较计数。 |

## 4. 只停止源站

在终端 A 按 Ctrl+C。保持终端 B 运行，在终端 C 发送以下请求。

```sh
curl -i -H "Host: localhost" http://127.0.0.1:8080/api/index.html
curl -i -H "Host: localhost" http://127.0.0.1:8080/
curl -i http://127.0.0.1:9090/healthz
```

API 返回 502，本地页面和健康检查都返回 200。健康检查反映的是网关自身状态。要同时监控源站，还应通过代理请求一条实际的业务路径。

在终端 B 按 Ctrl+C 停止 PACED。退出后打开 `demo/access.jsonl`，找到 `/api/index.html` 对应的 200 和 502 记录。源站收到了查询参数，网关日志中则省略了它们。

[日志字段与资源上限](README.zh.md) · [迁移现有服务](MIGRATION.zh.md)
