<!-- source-hash: 7e0e5aa03765 -->

# 参与开发

[English](contributing.md) · [文档首页](README.zh.md)

这一页介绍如何测试代码改动、编辑文档，以及收集发布文件。想先了解源码结构，请看 [PACEND 的工作方式](explanation/architecture.zh.md)。

## 测试代码改动

先用 `--nginx_compat=y` [构建 `integrated`](reference/build.zh.md)，再在仓库根目录运行测试。把 `bin` 设为你的系统对应的输出目录。测试只使用本机端口，并且需要链接 OpenSSL 的 Python。Xcode 自带的 Python 使用 LibreSSL，会导致几项 TLS 测试失败。

```sh
bin=build/linux/x86_64/release
xmake build -y
xmake test
python3 tests/integration.py "$bin/pacend"
python3 tests/files.py "$bin/pacend"
python3 tests/fastcgi.py "$bin/pacend"
python3 tests/compat.py "$bin/pacend"
python3 tests/directives.py "$bin/pacend"
python3 tests/gateway/pacend.py "$bin/pacend" --tls --http2 --http3
python3 -B tests/test_gateway_package.py
python3 scripts/check_docs.py --binary "$bin/pacend"
```

| 情况 | 怎么做 |
|---|---|
| 构建时用了 `--lua=n` | 给 `integration.py` 加上 `--no-lua` |
| 测试 PACED 的 `full` 构建 | 只运行 `tests/gateway/pacend.py`，传入 `paced` 的路径，选项不变 |
| 测试 PACED 的 `minimal` 构建 | 只运行 `tests/gateway/pacend.py`，去掉 `--tls`、`--http2` 和 `--http3` |
| 机器上装有原版 Nginx | 给 `directives.py` 加上 `--stock-prefix /path/to/prefix`，用它的配置副本测试 |
| 修改了 systemd 服务文件 | 在可以随时丢弃的虚拟机中运行 `tests/gateway/pacend_systemd.py` |

用真实客户端测试 TLS、HTTP/2 和 HTTP/3 时，需要 Python 包 aioquic，以及支持 HTTP/3 的 curl。

```sh
python3 tests/tls.py "$bin/pacend" --curl /path/to/curl
python3 tests/gateway/pacend.py "$bin/pacend" --tls --http2 --http3 --aioquic --curl /path/to/curl
```

打包完成后的测试方法见[工作流文件](../.github/workflows/gateway.yml)。

## 编辑文档

每个页面都有两份，英文是 `NAME.md`，中文是 `NAME.zh.md`，修改时要同步。检查脚本会确认以下规则。

- 两种语言的标题层级相同，代码块完全一致。
- 链接指向相同语言的页面。测试报告只有中文版，属于例外。
- `gateway/` 中的页面也会放进安装包，所以其中的相对链接不能超出 `gateway/`。要链接到其他地方时，请使用 `https://pacend.tab.homes/` 开头的完整地址。

所有 Nginx 示例和教程中的 TOML 都会用真实程序校验，所以要写成完整的配置。新增页面时，在 [mkdocs.yml](../mkdocs.yml) 中添加条目和中文标题。如果新页面在 `gateway/` 中，还要更新 [package_gateway.py](../scripts/package_gateway.py) 中的列表。

确认两种语言内容一致后，记录译文已经更新，再运行检查。

```sh
python3 scripts/check_docs.py --stamp
python3 scripts/check_docs.py
```

预览网站需要 Python 3.11 或更新版本。

```sh
python3 -m venv build/docs-venv
build/docs-venv/bin/python -m pip install -r docs/requirements.txt
build/docs-venv/bin/mkdocs build --strict
build/docs-venv/bin/python scripts/check_site.py build/site
build/docs-venv/bin/mkdocs serve
```

最后一条命令会在 `http://127.0.0.1:8000/` 提供网站。`check_site.py` 用来检查生成后的链接、地址和语言切换。

## 收集发布文件

这一步收集某次成功的工作流生成的安装包并检查，不会创建标签，也不会发布。请先检出那次运行对应的提交。

```sh
gh run download "$RUN_ID" -D "build/artifacts-$RUN_ID"
python3 -B scripts/collect_release.py "build/artifacts-$RUN_ID" --output "build/release-$RUN_ID"
```

脚本会核对版本、平台、系统要求和校验和，然后把 17 个安装包和对应的 17 个校验文件复制到新目录。

| 系统 | 安装包数量 |
|---|---|
| Linux、macOS | 各 6 个，对应三种构建类型和两种架构 |
| FreeBSD | 3 个，x86_64 |
| Windows | 2 个，x86_64 的 PACED |
