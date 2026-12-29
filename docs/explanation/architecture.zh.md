<!-- source-hash: 253f2e845691 -->

# 请求如何进入 PACE

[English](architecture.md) · [文档目录](../README.zh.md)

集成版由 [main.cpp](../../src/main.cpp) 分派入口。兼容程序名或 `--nginx` 进入服务控制逻辑，网关子命令进入 TOML，其余集成版调用以前台方式读取 Nginx 配置。独立包只构建[网关](../../src/gateway/)路径。

## 从配置到服务

| 阶段 | 职责 |
|---|---|
| [语法](../../src/syntax.cpp) → [配置](../../src/config.cpp) | 解析 Nginx 块、展开 include，在监听前校验指令组合。 |
| [路由](../../src/routes.cpp)与[变量](../../src/variables.cpp) | 把 location 转换为处理器。收到请求后求值依赖请求的变量，例如 `map`。 |
| [TOML 网关](../../src/gateway/) | 通过 Glaze 读取有类型的设置，直接配置站点、代理选项和观察器。 |
| [PACE](https://github.com/TabNahida/PACE) | 运行 worker 线程、协商协议、管理回源连接并控制流量。 |

## 生命周期与开销

[兼容模式主进程](../../src/master.cpp)锁定 PID 文件，启动服务子进程。一个服务进程承载多个 PACE 线程。重载时主进程等新一代就绪后才排空旧一代。两代重叠期间要为双方的内存和连接预留空间。

普通代理的转发和背压交给 PACE。添加响应变换前先检查[缓冲与转发条件](../reference/proxy.zh.md)。升级库时联合复测[路由](../../src/routes.cpp)和[访问日志](../../src/access_log.cpp)的流式接口，覆盖上游截断场景。
