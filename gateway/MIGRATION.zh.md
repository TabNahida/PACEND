<!-- source-hash: cfa802ff4bc0 -->

# 从 paced 1.4.1 迁移

[English](MIGRATION.md) · [TOML 配置参考](README.zh.md)

这个网关原先放在 PACE 仓库里，[最后一个版本是 1.4.1](https://github.com/TabNahida/PACE/tree/bf7ff8c4e3d885476eb7c4645b813eb08d428f20/apps/paced)，现在改由本项目发布。原来的 TOML 文件不用修改，配置项的名称、默认值和单位都没有变，指标名称和日志字段也保持一致。

变化的是文件位置。你有两种选择。

| | 继续使用 `paced` | 改用 `pacend` |
|---|---|---|
| 适合 | 只需要 TOML 网关 | 还想使用 Nginx 配置或 Lua |
| 安装包 | `full` 或 `minimal` | `integrated` |
| 程序 | `/usr/local/bin/paced` | `/usr/local/bin/pacend` |
| 服务 | `paced.service` | `pacend.service` |
| 配置 | `/etc/paced/pace.toml` | `/etc/pacend/pace.toml` |
| 日志目录 | `/var/log/paced` | `/var/log/pacend` |

1.4.1 读取的是 `/etc/pace/pace.toml`，所以无论选哪种，配置都要换位置。改用 `pacend` 时，日志采集程序中的旧路径也要一起更新。指标仍然使用 `paced_` 前缀。

如果你现在的构建使用了 AWS-LC、OpenSSL 4、Botan 或 io_uring，切换前请单独确认这些需求。带 TLS 的安装包使用 OpenSSL 构建，`--features` 会显示每个构建支持的功能。

## 切换步骤

以下命令以继续使用 `paced` 为例。改用 `pacend` 时，按上表替换名称。

**1. 先和旧版本并排测试。** 解压[新安装包](https://pacend.tab.homes/zh/install/)，校验现有配置。这一步不占用端口，也不影响正在运行的服务。

```sh
./paced --features
./paced check -c /etc/pace/pace.toml
```

**2. 复制配置。** 相对路径从 TOML 文件算起，所以站点目录、证书和 CA 文件要一起复制，并保留权限。

```sh
sudo cp -Rp /etc/pace /etc/paced
./paced check -c /etc/paced/pace.toml
```

**3. 备份即将被替换的文件。**

```sh
sudo cp -p /usr/local/bin/paced /usr/local/bin/paced-1.4.1
sudo cp -p /etc/systemd/system/paced.service /etc/paced/paced-1.4.1.service
```

**4. 安装并重启。** 如果你改过服务文件，例如为私钥添加了用户组，记得把改动带过来。各项设置见[服务说明](deploy.zh.md)。

```sh
sudo systemctl stop paced
sudo install -m 755 paced /usr/local/bin/paced
sudo cp paced.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl start paced
```

**5. 验证。** 请求一个页面和一条代理路由，再查看指标、访问日志和 `journalctl -u paced`。

## 回滚

恢复两个备份文件并重启。`/etc/pace` 中的旧配置一直没有动过。

```sh
sudo systemctl stop paced
sudo install -m 755 /usr/local/bin/paced-1.4.1 /usr/local/bin/paced
sudo cp /etc/paced/paced-1.4.1.service /etc/systemd/system/paced.service
sudo systemctl daemon-reload
sudo systemctl start paced
```

## 如果你写了脚本

退出码没有变化：0 表示成功，1 表示配置或运行出错，2 表示命令用法错误。语法错误的提示文字有变化，脚本应当判断退出码，不要匹配文字。`--features` 输出 JSON，包含 `version`、`pace_version`、`gateway_only`、`crypto` 和 `features`。
