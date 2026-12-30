// Adapted from PACE v1.4.1 apps/paced (MIT, see gateway/licenses/pace.txt).
#include "cli.hpp"
#include "observe.hpp"

#include <glaze/toml.hpp>
#include <pace/gateway.hpp>
#include <pace/version.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace pacend::toml_config
{
namespace fs = std::filesystem;
namespace http = pace::http;
namespace gateway = pace::gateway;

// Preserve absence separately from an explicit zero, empty string or false.
// The PACE option types supply the protocol defaults.
using integer = std::optional<std::int64_t>;
using string_field = std::optional<std::string>;

struct identity
{
    string_field certificate, key;
};

struct proxy_route
{
    string_field prefix, balance, upstream_authority, forwarded, upstream_ca;
    std::vector<std::string> upstreams;
    std::optional<std::vector<std::string>> trusted_proxies;
    bool strip_prefix = false, preserve_host = false;
    integer max_connections, max_idle_connections, max_tunnels, max_response_bytes, cache_bytes, relay_threshold;
    integer timeout_ms, idle_timeout_ms, fail_timeout_ms, stream_idle_timeout_ms, stream_timeout_ms;
    integer tunnel_idle_timeout_ms, tunnel_timeout_ms;
};

struct file_route
{
    string_field prefix, directory, index, cache_control;
    integer max_file_bytes, cache_bytes;
};

struct virtual_site
{
    std::vector<std::string> hosts;
    std::optional<identity> tls;
    std::optional<std::vector<proxy_route>> proxy;
    std::optional<std::vector<file_route>> files;
};

struct observation
{
    string_field listen, access_log;
    integer queue_capacity;
    std::optional<bool> log_client_ip;
};

using includes = std::optional<std::variant<std::string, std::vector<std::string>>>;

// Site files have their own schema so global settings cannot be overridden by
// a later include, even when the value is identical or a default.
struct site_file
{
    includes include;
    std::vector<virtual_site> site;
};

struct document
{
    includes include;
    string_field listen;
    integer workers, max_requests_per_connection, max_request_bytes, max_connections;
    integer accept_timeout_ms, request_timeout_ms, send_timeout_ms, drain_timeout_ms;
    bool http3 = false;
    std::optional<identity> tls;
    std::optional<observation> observability;
    std::vector<virtual_site> site;
};

[[noreturn]] void invalid(std::string_view name, std::string_view message)
{
    throw std::invalid_argument(std::string(name) + ": " + std::string(message));
}

const std::string& text(const std::string& value, std::string_view name, bool allow_empty = false)
{
    if ((!allow_empty && value.empty()) || value.find('\0') != std::string::npos)
    {
        invalid(name, "expected a string without NUL");
    }
    return value;
}

const std::string& field(const string_field& value, std::string_view name)
{
    if (!value)
    {
        invalid(name, "required field is missing");
    }
    return text(*value, name);
}

const auto& items(const auto& values, std::string_view name)
{
    if (values.empty())
    {
        invalid(name, "expected a nonempty array");
    }
    return values;
}

auto strings(const std::vector<std::string>& values, std::string_view name)
{
    for (const auto& value : items(values, name))
    {
        text(value, name);
    }
    return values;
}

std::size_t number(integer value, std::string_view name, std::size_t fallback, std::size_t maximum,
                   std::size_t minimum = 1)
{
    if (!value)
    {
        return fallback;
    }
    if (*value < 0 || static_cast<std::uint64_t>(*value) < minimum || static_cast<std::uint64_t>(*value) > maximum)
    {
        invalid(name, "expected an integer from " + std::to_string(minimum) + " to " + std::to_string(maximum));
    }
    return static_cast<std::size_t>(*value);
}

std::chrono::milliseconds duration(integer value, std::string_view name, std::chrono::milliseconds fallback)
{
    return std::chrono::milliseconds(number(value, name, fallback.count(), 86400000));
}

pace::tcp::endpoint endpoint(const string_field& listen)
{
    const auto& value = field(listen, "listen");
    try
    {
        return http::parse_listen_endpoint(value);
    }
    catch (const std::invalid_argument& e)
    {
        invalid("listen", e.what());
    }
}

void proxy(http::site& site, const proxy_route& fields, const fs::path& base, paced::monitor& monitor)
{
    gateway::reverse_proxy_options options;
    options.strip_prefix = fields.strip_prefix;
    options.preserve_host = fields.preserve_host;
    if (fields.upstream_authority)
    {
        options.upstream_authority = field(fields.upstream_authority, "upstream_authority");
    }
    if (fields.forwarded)
    {
        const auto mode = field(fields.forwarded, "forwarded");
        using enum gateway::forwarded_headers;
        if (mode == "forwarded")
        {
            options.forwarded = forwarded;
        }
        else if (mode == "x_forwarded")
        {
            options.forwarded = x_forwarded;
        }
        else if (mode == "both")
        {
            options.forwarded = both;
        }
        else if (mode != "none")
        {
            invalid("forwarded", "expected none, forwarded, x_forwarded or both");
        }
    }
    if (fields.trusted_proxies)
    {
        if (options.forwarded == gateway::forwarded_headers::none)
        {
            invalid("trusted_proxies", "select forwarded headers first");
        }
        options.trusted_proxies = strings(*fields.trusted_proxies, "trusted_proxies");
    }
    if (fields.upstream_ca)
    {
#ifdef PACE_HAS_TLS
        const auto path = base / text(*fields.upstream_ca, "upstream_ca");
        try
        {
            pace::tls::load_verify_file(options.upstream_tls.emplace(), path);
        }
        catch (const std::exception& e)
        {
            invalid("upstream_ca", e.what());
        }
#else
        (void)base;
        invalid("upstream_ca", "requires TLS (use the full gateway build)");
#endif
    }
    if (fields.balance)
    {
        const auto balance = field(fields.balance, "balance");
        if (balance == "least_connections")
        {
            options.balance = gateway::load_balance::least_connections;
        }
        else if (balance != "round_robin")
        {
            invalid("balance", "expected round_robin or least_connections");
        }
    }
    options.max_connections = number(fields.max_connections, "max_connections", options.max_connections, 1000000);
    options.max_idle_connections =
        number(fields.max_idle_connections, "max_idle_connections",
               std::min(options.max_idle_connections, options.max_connections), options.max_connections, 0);
    options.max_tunnels = number(fields.max_tunnels, "max_tunnels", options.max_tunnels, 1000000, 0);
    options.relay_threshold = number(fields.relay_threshold, "relay_threshold", 0, 2147483647, 0);
    options.max_response_bytes =
        number(fields.max_response_bytes, "max_response_bytes", options.max_response_bytes, 2147483647);
    options.cache.max_bytes = number(fields.cache_bytes, "cache_bytes", 0, 2147483647, 0);
    options.timeout = duration(fields.timeout_ms, "timeout_ms", options.timeout);
    options.idle_timeout = duration(fields.idle_timeout_ms, "idle_timeout_ms", options.idle_timeout);
    options.stream_idle_timeout =
        duration(fields.stream_idle_timeout_ms, "stream_idle_timeout_ms", *options.stream_idle_timeout);
    options.tunnel_idle_timeout =
        duration(fields.tunnel_idle_timeout_ms, "tunnel_idle_timeout_ms", *options.tunnel_idle_timeout);
    if (fields.stream_timeout_ms)
    {
        options.stream_timeout = duration(fields.stream_timeout_ms, "stream_timeout_ms", {});
    }
    if (fields.tunnel_timeout_ms)
    {
        options.tunnel_timeout = duration(fields.tunnel_timeout_ms, "tunnel_timeout_ms", {});
    }
    options.fail_timeout = duration(fields.fail_timeout_ms, "fail_timeout_ms", options.fail_timeout);
    auto prefix = field(fields.prefix, "prefix");
    auto upstreams = strings(fields.upstreams, "upstreams");
    monitor.proxy(prefix, upstreams.size());
    try
    {
        site.proxy(std::move(prefix), std::move(upstreams), std::move(options));
    }
    catch (const std::exception& e)
    {
        invalid("site.proxy", e.what());
    }
}

void mount_files(http::site& site, const file_route& files, const fs::path& base)
{
    const auto directory = base / field(files.directory, "directory");
    auto prefix = field(files.prefix, "prefix");
    gateway::static_files_options options;
    if (const auto& index = files.index)
    {
        options.index = text(*index, "index", true);
    }
    if (const auto& control = files.cache_control)
    {
        options.cache_control = text(*control, "cache_control", true);
    }
    options.max_file_bytes = number(files.max_file_bytes, "max_file_bytes", options.max_file_bytes, 2147483647);
    options.cache.max_bytes = number(files.cache_bytes, "cache_bytes", 0, 2147483647, 0);
    try
    {
        site.mount(std::move(prefix), directory, std::move(options));
    }
    catch (const std::exception& e)
    {
        invalid("site.files", e.what());
    }
}

#ifdef PACE_HAS_TLS
void certificate(http::site& site, const identity& fields, const fs::path& base)
{
    site.certificate(base / field(fields.certificate, "certificate"), base / field(fields.key, "key"));
}
#endif

void configure_site(http::app& app, const virtual_site& fields, const fs::path& base, bool secure,
                    paced::monitor& monitor)
{
    auto names = strings(fields.hosts, "hosts");
    auto& site = [&]() -> http::site&
    {
        try
        {
            return app.site(std::move(names));
        }
        catch (const std::invalid_argument& e)
        {
            invalid("hosts", e.what());
        }
    }();
    monitor.site(site.names().front());
    if (fields.tls)
    {
        if (!secure)
        {
            invalid("site.tls", "requires a top-level tls table");
        }
#ifdef PACE_HAS_TLS
        certificate(site, *fields.tls, base);
#endif
    }
    if (!fields.proxy && !fields.files)
    {
        invalid("site", "expected at least one proxy or files route");
    }
    if (fields.proxy)
    {
        for (const auto& route : items(*fields.proxy, "proxy"))
        {
            proxy(site, route, base, monitor);
        }
    }
    if (fields.files)
    {
        for (const auto& route : items(*fields.files, "files"))
        {
            mount_files(site, route, base);
        }
    }
}

template <class Server> void set_request_limits(Server& server, const document& root)
{
    auto& limit = server.bounds.max_requests_per_connection;
    limit = number(root.max_requests_per_connection, "max_requests_per_connection", limit, 10000000);
    if (root.max_request_bytes)
    {
        const auto bytes = number(root.max_request_bytes, "max_request_bytes", 0, 2147483647);
        server.bounds.max_body_bytes = bytes;
        if constexpr (std::is_same_v<Server, pace::http1::server_options>)
        {
            // HTTP/1's streamed limit also caps outgoing responses. Admission limits only the request.
            server.admit = [bytes](const pace::http1::request_head&) { return pace::http1::admission::accept(bytes); };
        }
        else
        {
            server.bounds.max_streamed_body_bytes = bytes;
        }
    }
    server.request_timeout = duration(root.request_timeout_ms, "request_timeout_ms", *server.request_timeout);
    server.send_timeout = duration(root.send_timeout_ms, "send_timeout_ms", *server.send_timeout);
}

template <class Listener> void configure_listener(Listener& listener, const document& root)
{
    listener.accept_timeout = duration(root.accept_timeout_ms, "accept_timeout_ms", listener.accept_timeout);
    if (root.max_connections)
    {
        listener.max_connections = number(root.max_connections, "max_connections", 0, 10000000);
    }
    set_request_limits(listener.http1, root);
#ifdef PACE_HAS_HTTP2
    set_request_limits(listener.http2, root);
#endif
}

template <class T> T read_config(const fs::path& path)
{
    if (!fs::is_regular_file(path))
    {
        throw std::runtime_error("cannot open configuration: expected a regular file");
    }
    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        throw std::runtime_error("cannot open configuration");
    }
    std::string input{std::istreambuf_iterator<char>(file), {}};
    if (file.bad())
    {
        throw std::runtime_error("cannot read configuration");
    }
    T fields{};
    if (auto error = glz::read_toml(fields, input); error)
    {
        throw std::invalid_argument(glz::format_error(error, input));
    }
    return fields;
}

// Match one '*' in the file name. std::filesystem also works in the standalone
// Windows gateway, where the Nginx parser and POSIX glob are unavailable.
std::vector<fs::path> expand(const fs::path& base, const std::string& spec)
{
    const fs::path pattern(text(spec, "include"));
    const auto name = pattern.filename().string();
    const auto star = name.find('*');
    if (pattern.parent_path().string().contains('*') || (star != name.npos && name.find('*', star + 1) != name.npos))
    {
        invalid("include", "only one * in the filename is supported");
    }
    if (star == name.npos)
    {
        return {base / pattern};
    }
    const auto prefix = name.substr(0, star);
    const auto suffix = name.substr(star + 1);
    std::vector<fs::path> matches;
    for (const auto& entry : fs::directory_iterator(base / pattern.parent_path()))
    {
        const auto file = entry.path().filename().string();
        if (file.size() >= prefix.size() + suffix.size() && file.starts_with(prefix) && file.ends_with(suffix) &&
            (!file.starts_with('.') || prefix.starts_with('.')) && entry.is_regular_file())
        {
            matches.push_back(entry.path());
        }
    }
    if (matches.empty())
    {
        invalid("include", "no files match " + spec);
    }
    std::ranges::sort(matches);
    return matches;
}

struct site_loader
{
    http::app& app;
    paced::monitor& monitor;
    bool secure;
    fs::path log;
    std::set<fs::path> seen;

    void load(const fs::path& path, const std::vector<virtual_site>& sites, const includes& children, unsigned depth)
    {
        const auto base = path.parent_path();
        if (!children && sites.empty())
        {
            invalid("site", "expected a nonempty array");
        }
        for (const auto& site : sites)
        {
            configure_site(app, site, base, secure, monitor);
        }
        if (!children)
        {
            return;
        }
        if (depth >= 32)
        {
            invalid("include", "nesting exceeds 32 levels");
        }
        auto include = [&](const std::string& spec)
        {
            for (const auto& file : expand(base, spec))
            {
                try
                {
                    if (!seen.insert(fs::canonical(file)).second)
                    {
                        invalid("include", "duplicate or recursive configuration file");
                    }
                    if (!log.empty() && fs::equivalent(log, file))
                    {
                        invalid("observability.access_log", "cannot write to an included configuration file");
                    }
                    const auto child = read_config<site_file>(file);
                    load(file, child.site, child.include, depth + 1);
                }
                catch (const std::exception& e)
                {
                    invalid(file.string(), e.what());
                }
            }
        };
        if (const auto* single = std::get_if<std::string>(&*children))
        {
            include(*single);
        }
        else
        {
            for (const auto& spec : items(std::get<std::vector<std::string>>(*children), "include"))
            {
                include(spec);
            }
        }
    }
};

void configure(http::app& app, http::run_options& options, const fs::path& path, paced::monitor& monitor)
{
    const auto base = fs::absolute(path).parent_path();
    const auto root = read_config<document>(path);
    const auto listen = endpoint(root.listen);
    site_loader loader{app, monitor, root.tls.has_value(), {}, {fs::canonical(path)}};
    if (root.observability)
    {
        const auto& fields = *root.observability;
        paced::settings settings;
        if (fields.listen)
        {
            auto admin = endpoint(fields.listen);
            if (admin.address != "127.0.0.1" && admin.address != "::1")
            {
                invalid("observability.listen", "expected 127.0.0.1 or [::1]");
            }
            if (admin.port == listen.port)
            {
                invalid("observability.listen", "use a separate port");
            }
            settings.listen = std::move(admin);
        }
        if (const auto& log = fields.access_log)
        {
            settings.access_log = base / text(*log, "access_log");
            const auto& file = settings.access_log;
            if (!fs::is_directory(file.parent_path()) || (fs::exists(file) && !fs::is_regular_file(file)) ||
                (fs::exists(file) && fs::equivalent(file, path)))
            {
                invalid("observability.access_log", "expected a regular log file in an existing directory");
            }
            if (fs::exists(file))
            {
                loader.log = file;
            }
            settings.client_ip = fields.log_client_ip.value_or(false);
            settings.capacity = number(fields.queue_capacity, "queue_capacity", settings.capacity, 65536);
        }
        else if (fields.queue_capacity || fields.log_client_ip || !settings.listen)
        {
            invalid("observability", "enable listen or access_log, logging options require access_log");
        }
        monitor.configure(app, std::move(settings));
    }
    options.workers = number(root.workers, "workers", 1, 256);
    options.drain_timeout = duration(root.drain_timeout_ms, "drain_timeout_ms", *options.drain_timeout);
    const bool http3 = root.http3;
    if (http3 && !root.tls)
    {
        invalid("http3", "requires a top-level tls table");
    }
    if (root.tls)
    {
#ifdef PACE_HAS_TLS
        certificate(app.default_site(), *root.tls, base);
        http::tls_listen_options listener;
        configure_listener(listener, root);
        if (http3)
        {
#ifdef PACE_HAS_HTTP3
            set_request_limits(listener.http3.emplace().server, root);
#else
            invalid("http3", "requires HTTP/3 (use the full gateway build)");
#endif
        }
        app.listen_tls(listen, std::move(listener));
        options.on_reload = [](std::exception_ptr error)
        {
            std::cerr << (error ? "certificate reload failed, keeping previous certificates\n"
                                : "certificates reloaded\n");
        };
#else
        invalid("tls", "requires TLS (use the full gateway build)");
#endif
    }
    else
    {
        http::listen_options listener;
        configure_listener(listener, root);
        app.listen(listen, std::move(listener));
    }
    loader.load(fs::absolute(path), root.site, root.include, 0);
}
} // namespace pacend::toml_config

int pacend::gateway_main(int argc, char** argv)
{
    using namespace toml_config;
#ifdef PACEND_GATEWAY_ONLY
    constexpr auto program = "paced";
#else
    constexpr auto program = "pacend";
#endif
    const std::string_view action = argc > 1 ? argv[1] : "";
    if (argc == 2 && action == "--version")
    {
        std::cout << program << ' ' << PACEND_VERSION << " crypto=" << paced::crypto_backend() << '\n';
        return 0;
    }
    if (argc == 2 && action == "--features")
    {
        // Only build-time constants and known provider names enter this JSON.
        std::cout << R"({"version":")" << PACEND_VERSION << R"(","pace_version":")" << PACE_VERSION_STRING
#ifdef PACEND_GATEWAY_ONLY
                  << R"(","gateway_only":true)"
#else
                  << R"(","gateway_only":false)"
#endif
                  << R"(,"crypto":")" << paced::crypto_backend() << R"(","features":["http1")"
#ifdef PACE_HAS_TLS
                  << R"(,"tls")"
#endif
#ifdef PACE_HAS_HTTP2
                  << R"(,"http2")"
#endif
#ifdef PACE_HAS_HTTP3
                  << R"(,"http3")"
#endif
#ifdef PACE_HAS_DNS
                  << R"(,"dns")"
#endif
#ifdef PACE_HAS_IO_URING
                  << R"(,"io_uring")"
#endif
                  << "]}\n";
        return 0;
    }
    if (argc != 4 || (action != "check" && action != "run") || std::string_view(argv[2]) != "-c")
    {
        std::cerr << "usage: " << program << " --version | --features | (check|run) -c FILE.toml\n";
        return 2;
    }
    try
    {
        paced::monitor monitor;
        http::app app;
        http::run_options options;
        configure(app, options, argv[3], monitor);
        if (action == "check")
        {
            // serve() validates and loads certificates synchronously. Only starting the task binds sockets.
            (void)app.serve();
            std::cout << "configuration OK\n";
            return 0;
        }
        options.on_listening = [&monitor](std::span<const pace::tcp::endpoint> bound)
        {
            monitor.start();
            for (const auto& address : bound)
            {
                const bool v6 = address.address.find(':') != std::string::npos;
                std::cout << "listening on " << (v6 ? "[" : "") << address.address << (v6 ? "]" : "") << ':'
                          << address.port << std::endl;
            }
        };
        app.run(std::move(options));
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << argv[3] << ": " << e.what() << '\n';
        return 1;
    }
}
