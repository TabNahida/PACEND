<!-- source-hash: f32dc664c08a -->

# 用 systemd 管理服务

[English](deploy.md) · [TOML 配置参考](README.zh.md) · [指标与日志](observability.zh.md)

Linux 安装包自带 systemd 服务文件。它们都以普通权限的账户在前台运行服务器，启动前先校验配置，异常退出后自动重启。

| 服务文件 | 所在安装包 | 读取的配置 | 要求 |
|---|---|---|---|
| `paced.service` | PACED | `/etc/paced/pace.toml` | 较新的 systemd |
| `pacend.service` | PACEND | `/etc/pacend/pace.toml` | 较新的 systemd |
| `pacend-el7.service` | PACEND | `/etc/pacend/nginx.conf` | 兼容 CentOS 7 的 systemd 219 |

前两个运行 TOML 网关，第三个运行 Nginx 配置，在较新的发行版上也能使用。

## 安装 TOML 网关

以下步骤以 PACED 为例。使用 PACEND 时，把路径和命令中的 `paced` 都换成 `pacend`。

**第 1 步** · 安装程序和配置。配置里引用的目录也要一起复制，因为路径是从 TOML 文件所在位置算起的。

```sh
sudo install -m 755 paced /usr/local/bin/paced
sudo mkdir -p /etc/paced
sudo cp pace.toml /etc/paced/
sudo cp -R public /etc/paced/
```

**第 2 步** · 校验安装好的文件，再添加服务并启动。

```sh
/usr/local/bin/paced check -c /etc/paced/pace.toml
sudo cp paced.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now paced
```

**第 3 步** · 确认服务在运行，并查看它的输出。

```sh
systemctl status paced
journalctl -u paced -n 20
```

自带的 `pace.toml` 是代理示例，需要 9001 和 9002 端口上有源站。正式使用前，请换成你自己的配置。

## 服务账户能访问什么

服务文件使用了 `DynamicUser`，systemd 会在服务运行期间创建一个临时账户。这个账户不是 root，因此有几点要注意。

- **文件** · 它需要能读取配置和所有对外目录。它看不到用户主目录，所以文件要放在别处。
- **端口** · 它不能使用 1024 以下的端口，请监听 8080 这样的高位端口。
- **私钥** · 不要把私钥设为所有人可读。可以建一个专用的组，只允许该组读取，再在服务文件里用 `SupplementaryGroups=` 加上组名。

## 保存访问日志

对这个服务来说，文件系统的大部分位置都是只读的。要写访问日志，先去掉服务文件中两行 `LogsDirectory` 前面的 `#`，systemd 会创建 `/var/log/paced` 并设好所有者，然后把日志路径指向那里。

```toml
[observability]
access_log = "/var/log/paced/access.jsonl"
```

## 重载与停止

- **修改配置** · 先执行 `check`，再执行 `systemctl restart paced`。
- **更新证书** · 先去掉 `ExecReload` 一行前面的 `#`（只需做一次），之后用 `systemctl reload paced`。新证书是否生效可以在日志中看到，失败时会继续使用旧证书。`minimal` 构建不要这样设置，它不含 TLS，收到这个信号会直接退出。
- **停止服务** · 处理中的请求可以在 `drain_timeout_ms` 内完成。服务文件里的 `TimeoutStopSec` 要比它更长，否则 systemd 会提前结束进程。两者默认分别是 30 秒和 45 秒。

## 运行 Nginx 配置

`pacend-el7.service` 以固定账户 `pacend` 启动 `pacend -c /etc/pacend/nginx.conf`。先创建账户，再安装文件。

```sh
sudo useradd --system --user-group --shell /sbin/nologin pacend
sudo install -m 755 pacend /usr/local/bin/pacend
sudo mkdir -p /etc/pacend
sudo cp -R conf/. /etc/pacend/
sudo cp pacend-el7.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl start pacend-el7
curl -fsS http://127.0.0.1:8080/health
```

最后一条命令应当输出 `ok`。如果你自己的配置需要[兼容级别](https://pacend.tab.homes/zh/reference/nginx/#兼容级别)，要在服务文件的 `ExecStartPre` 和 `ExecStart` 两行都加上相同的 `--compat-level` 选项。这里用的是前台模式，所以配置中不能出现 `user`、`pid` 或 `error_log`，端口也要在 1024 或以上，自带的示例已经满足这些要求。如果要替换的 Nginx 服务用到了这些指令，请按[迁移指南](https://pacend.tab.homes/zh/migration/nginx/)操作。
