<!-- source-hash: d390af7cd0cf -->

# 从 paced 1.4.1 迁移

[English](MIGRATION.md) · [网关手册](README.zh.md)

保留 [PACE v1.4.1](https://github.com/TabNahida/PACE/tree/bf7ff8c4e3d885476eb7c4645b813eb08d428f20/apps/paced) 的 TOML 文件与资源目录。两种独立包都能读取 TOML。集成版还支持 `pacend -t -c nginx.conf` 和 `pacend -c nginx.conf`。

若要保留 `paced` 命令，选择独立版 `full` 或 `minimal`。在新目录用 `./paced check -c FILE` 校验原配置，检查 `paced.service` 里的 `/etc/paced/pace.toml` 路径，停掉旧服务后再切换。下表和后续步骤适用于改用集成版 `pacend` 的部署。

| 旧部署 | 新部署 |
|---|---|
| `paced check -c FILE` | `pacend check -c FILE` |
| `paced run -c FILE` | `pacend run -c FILE` |
| `paced --version` | `pacend --version` 显示应用版本和加密后端 |
| `paced --features` | `pacend --features` → `version`, `pace_version`, `gateway_only`, `features`, `crypto` |
| `/usr/local/bin/paced`, `paced.service` | `/usr/local/bin/pacend`, `pacend.service` |
| `/etc/pace/pace.toml` | `/etc/pacend/pace.toml` |
| `/var/log/paced/access.jsonl` | `/var/log/pacend/access.jsonl` (`LogsDirectory=pacend`) |

退出码仍为成功 0、配置或运行错误 1、命令格式错误 2。Glaze 与 toml++ 的语法报错不同，脚本应判断退出码。Prometheus `paced_*` 和 JSONL 沿用原来的单位、标签、分桶、字段、去除查询串和按需记录客户端 IP 的规则。记得更新采集器中带服务名的路径。

## 配置对应表

名称、默认值、作用域和单位保持不变。未知键会导致校验失败。路径相对 TOML 文件解析。DNS、TLS、HTTP/2 和 HTTP/3 需使用 full 或集成版。迁移自定义 AWS-LC、OpenSSL 4、Botan 或 io_uring 构建时应单独核对依赖。

| 作用域 | 保留的键 | 用途 |
|---|---|---|
| root | listen, workers, max_connections, max_requests_per_connection, max_request_bytes, accept_timeout_ms, request_timeout_ms, send_timeout_ms, drain_timeout_ms, http3 | HTTP 监听与运行选项 |
| [tls], [site.tls] | certificate, key | TLS 身份与 SNI |
| [[site]] | hosts | 精确或通配站点，默认 404 |
| [[site.files]] | prefix, directory, index, max_file_bytes, cache_bytes, cache_control | 静态文件 |
| [[site.proxy]] | prefix, upstreams, balance, strip_prefix, preserve_host, upstream_authority, forwarded, trusted_proxies, upstream_ca | 反向代理 |
| [[site.proxy]] | max_connections, max_idle_connections, max_tunnels, max_response_bytes, relay_threshold, cache_bytes | 连接池、隧道、转发、缓存 |
| [[site.proxy]] | timeout_ms, idle_timeout_ms, fail_timeout_ms, stream_idle_timeout_ms, stream_timeout_ms, tunnel_idle_timeout_ms, tunnel_timeout_ms | 超时，单位毫秒 |
| [observability] | listen, access_log, queue_capacity, log_client_ip | 网关观察器、回环管理接口、异步 JSONL |

## 切换与回滚

1. 核对归档校验和与 `manifest.json` 的运行库要求。查看 `./pacend --features`，在回环地址分别测试 [static.toml](static.toml) 和 [pace.toml](pace.toml)。
2. 保留旧服务。把资源树复制到 `/etc/pacend`，保持文件、证书和 CA 的相对路径及权限。检查绝对路径和密钥所属组。执行 `./pacend check -c /etc/pacend/pace.toml`。校验不绑定端口、打开日志或连接源站。
3. 安装程序和`pacend.service` 服务单元。核对 DynamicUser、LogsDirectory 和 TimeoutStopSec。依次执行 `systemctl daemon-reload`、`systemctl stop paced` 和 `systemctl start pacend`。检查响应、日志和指标后再更改开机启动项。
4. 修改 TOML 后重启。仅在重载 TLS 证书时使用 SIGHUP。SIGINT 和 SIGTERM 会排空请求。回滚时先停 pacend，再用原文件启动 paced。

## 验收测试

源码中的 `tests/gateway/pacend.py` 覆盖配置、示例、协议、回滚、反代、指标、日志和停机。在临时 systemd 虚拟机中用 `tests/gateway/pacend_systemd.py` 测服务。用 `scripts/check_gateway_standalone.sh` 测已安装的 PACE，`scripts/check_gateway_bundle.sh` 测归档，`benchmarks/run_gateway_matrix.sh` 做配对对照。
