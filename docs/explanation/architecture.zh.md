<!-- source-hash: c21d03a1a636 -->

# PACEND 的工作方式

[English](architecture.md) · [文档首页](../README.zh.md)

这一页写给贡献者，以及想了解从配置文件到响应之间发生了什么的人。PACEND 自己不实现 HTTP，它把配置转换成对 [PACE](https://github.com/TabNahida/PACE) 的调用，由 PACE 处理连接、协议和代理。

## 从配置到服务器

| 步骤 | 位置 | 做什么 |
|---|---|---|
| 1. 选择方式 | [main.cpp](../../src/main.cpp) | 根据程序名和第一个参数，选择前台、服务或 TOML。PACED 只包含 TOML 部分。 |
| 2. 解析 | [syntax.cpp](../../src/syntax.cpp)、[gateway/](../../src/gateway/) | 把 Nginx 文件解析成指令树，并展开 include。TOML 则读入带类型的设置。 |
| 3. 校验 | [config.cpp](../../src/config.cpp) | 检查每条指令和它们的组合，不认识的指令会报错 |
| 4. 建立路由 | [routes.cpp](../../src/routes.cpp)、[variables.cpp](../../src/variables.cpp) | 把每个 location 变成处理函数。`map` 这类取决于请求的值，留到收到请求时再计算。 |
| 5. 提供服务 | PACE | 打开端口，工作线程开始接受连接 |

`-t` 和 `check` 执行完第 4 步就结束，所以它们不会占用端口，也发现不了端口已被占用。

## 进程与线程

前台运行时只有一个进程，worker 是其中的线程。

在服务模式下，[主进程](../../src/master.cpp)持有 PID 文件，并启动一个子进程处理请求。重载时会用新配置启动第二个子进程，等它准备好以后，主进程才让旧的子进程收尾。如果新的子进程启动失败，旧的会继续运行。切换期间，两个子进程都需要占用内存和连接。

这一点和 Nginx 不同，Nginx 的每个 worker 都是独立进程。因此在 PACEND 中，一个工作线程崩溃会影响整个子进程。

## 代理时的数据流向

对于普通的代理 location，数据直接经过 PACE，PACEND 不做处理。客户端接收较慢时，PACE 会放慢从源站读取的速度。gzip、缓存等功能需要拿到完整响应，这时 PACEND 会先缓冲，具体有哪些见[代理说明](../reference/proxy.zh.md)。

修改这部分代码或升级 PACE 时，要把流式转发和[访问日志](../../src/access_log.cpp)放在一起测试，并覆盖源站中途截断的情况，因为它们之间的联系最紧密。
