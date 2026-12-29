#include "../src/allocator.hpp"

#include <pace/gateway/services.hpp>
#include <pace/http/app.hpp>
#include <pace/tls/ticket.hpp>
#include <pace/version.hpp>

#include <iostream>
#include <memory>
#include <string_view>

// Stand-alone control with the same upstream, pool and timeouts as benchmarks/proxy.py.
// Only the allocator setup is shared. No nginx configuration or request filters.
int main(int argc, char** argv)
{
    pacend::configure_allocator();
    using namespace std::chrono_literals;
    const std::string_view profile = argc >= 5 ? argv[4] : "plain";
    const bool pool = profile == "pool" || profile == "article";
    if ((argc != 4 && argc != 5 && argc != 7) || (!pool && profile != "plain"))
    {
        std::cerr << "PACE " << pace::version().string
                  << " (port origin_port workers [plain|pool|article [cert key]])\n";
        return argc == 2 && std::string_view(argv[1]) == "-v" ? 0 : 1;
    }
    pace::http::app app;
    const auto workers = std::stoul(argv[3]);
    const pace::tcp::endpoint endpoint{"127.0.0.1", static_cast<std::uint16_t>(std::stoul(argv[1]))};
    const auto configure = [=](auto& listener)
    {
        const std::size_t body = (pool ? 16 : 1) * 1024 * 1024;
        const auto idle = pool ? 70s : 75s;
        listener.max_connections = workers * (pool ? 8192 : 4096);
        listener.tcp.reuse_port = true;
        const auto limits = [=](auto& protocol)
        {
            protocol.bounds.max_requests_per_connection = pool ? 1000000 : 100000;
            protocol.bounds.max_body_bytes = body;
            protocol.send_timeout = 60s;
            protocol.request_timeout = 300s;
        };
        limits(listener.http1);
        listener.http1.admit = [body](const auto&) { return pace::http1::admission::accept(body); };
        listener.http1.header_timeout = idle;
        limits(listener.http2);
        listener.http2.bounds.max_streamed_body_bytes = body;
        listener.http2.idle_timeout = idle;
    };
    if (argc == 7)
    {
        pace::http::tls_listen_options listener;
        configure(listener);
        listener.tls.tickets = std::make_shared<pace::tls::ticket_keys>(5min);
        app.certificate(argv[5], argv[6]);
        app.listen_tls(endpoint, std::move(listener));
    }
    else
    {
        pace::http::listen_options listener;
        configure(listener);
        app.listen(endpoint, std::move(listener));
    }
    pace::gateway::reverse_proxy_options proxy;
    if (profile == "article")
    {
        proxy.upstream_authority = "benchmark-backend";
    }
    proxy.strip_prefix = false;
    proxy.relay_threshold = 128 * 1024; // Match proxy_buffering off in proxy.py.
    proxy.max_connections = 1024;
    proxy.max_idle_connections = pool ? 256 : 128;
    proxy.idle_timeout = pool ? 60s : 30s;
    proxy.timeout = pool ? 30s : 60s;
    proxy.stream_idle_timeout = proxy.timeout;
    proxy.fail_timeout = 10s;
    app.proxy("/", std::string("http://127.0.0.1:") + argv[2], proxy);
    app.run({.workers = workers});
}
