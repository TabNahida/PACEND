<!-- source-hash: d652a7411ae8 -->

# 测试改动与维护文档

[English](README.md) · [文档目录](../README.zh.md)

## 集成构建

使用[集成构建](../reference/build.zh.md)，开启 Lua 和 `--nginx_compat=y`。将 `bin` 改为当前平台实际输出目录。测试需要绑定回环端口。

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

- 关闭 Lua 时给 `integration.py` 加 `--no-lua`。已有 Nginx 安装时可给 `directives.py` 加 `--stock-prefix /path/to/prefix`。它复制原配置和资源，先校验再换用回环临时端口测试。
- 协议测试需要链接 OpenSSL 的 Python、aioquic 和支持 HTTP/2、HTTP/3 的 curl。解包测试见[网关工作流](../../.github/workflows/gateway.yml)。

```sh
python3 tests/tls.py "$bin/pacend" --curl /path/to/curl
python3 tests/gateway/pacend.py "$bin/pacend" --tls --http2 --http3 --aioquic --curl /path/to/curl
```

## 维护两种语言

每篇英文 `.md` 配一篇 `.zh.md`。标题层级与围栏代码示例应保持一致。除语言切换和原始测试报告外，链接指向同语种页面。在 [mkdocs.yml](../../mkdocs.yml) 同步更新导航。

完成翻译核对后运行 `python3 scripts/check_docs.py --stamp`，把英文版 Git 对象 ID 的前缀写入译文。使用 Python 3.11 或更新版本，在仓库根目录执行以下检查。

```sh
python3 scripts/check_docs.py
python3 -m venv build/docs-venv
build/docs-venv/bin/python -m pip install -r docs/requirements.txt
build/docs-venv/bin/mkdocs build --strict
build/docs-venv/bin/python scripts/check_site.py build/site
build/docs-venv/bin/mkdocs serve
```

静态站点输出到 `build/site`。`check_site.py` 检查两个程序的中英文入口、规范网址、站内链接和语言切换。打开 `http://127.0.0.1:8000/` 检查两种语言。网关页面也会随独立包分发，解压后链接仍应可用。

## 收集发布附件

检出与成功打包的工作流一致的提交，只下载该次运行的构建产物。脚本检查版本、平台、构建类型、运行库要求和 SHA-256 文件，再将 17 个压缩包及 17 个校验文件复制到新目录。此步骤不会创建标签或发布版本。

```sh
gh run download "$RUN_ID" -D "build/artifacts-$RUN_ID"
python3 -B scripts/collect_release.py "build/artifacts-$RUN_ID" --output "build/release-$RUN_ID"
```

PACEND 集成版和 PACED full、minimal 分开发包。Linux 和 macOS 各有六个 tar.gz，FreeBSD amd64 有三个 tar.gz，Windows x64 有两个 PACED ZIP。
