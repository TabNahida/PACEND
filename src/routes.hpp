#pragma once

#include "variables.hpp"
#ifdef PACEND_LUA
#include "lua_handler.hpp"
#endif

#include <pace/gateway/observer.hpp>
#include <pace/gateway/services.hpp>

#include <map>

namespace pacend
{
namespace http = pace::http;
namespace gateway = pace::gateway;

struct status_monitor final : gateway::observer
{
    explicit status_monitor(std::size_t n) : workers(n) {}
    std::size_t workers;
    std::atomic<std::uint64_t> requests{};
    std::shared_ptr<gateway::observer> access;
    std::unique_ptr<gateway::request_observer> start(std::size_t, const http::request&) override;
    http::response report() const;
};

struct header_rule
{
    std::string name;
    expression value;
    bool always{};
};

struct expiration_policy
{
    enum class expiration
    {
        off,
        epoch,
        maximum,
        access,
        modified
    };
    expiration expires{};
    int lifetime{};
    std::string cache_control;

    void apply(http::response& result) const;
};

struct filters
{
    std::string type = "text/plain";
    std::vector<header_rule> add;
    std::vector<header_rule> set;
    std::vector<std::string> hide;
    expiration_policy freshness;
    bool original_uri{};
#ifdef PACEND_LUA
    std::optional<lua_handler> access;
#endif
    std::string replacement;
    std::size_t prefix_size{};
    std::uint16_t quic_port{}; // PACE's HTTP/3 connection_info lacks a local endpoint.
    bool streaming{};          // Forward request and response incrementally when wrapping a proxy.

    bool configure_relay(gateway::reverse_proxy_options& options) const;
    http::handler apply(http::handler handler) &&;
};

http::handler relay_get(http::handler direct, http::handler decorated);

struct location
{
    std::string path;
    bool exact;
    http::handler handler;
    bool priority{};
    std::optional<pattern> regex{};
};

std::string_view request_uri(const http::request& req, std::string& scratch);
std::string encode_uri_path(std::string_view path, std::string prefix = {});
http::handler locations(std::vector<location> entries);
http::handler listeners(std::map<std::uint16_t, http::handler> ports, std::uint16_t quic_port);
http::handler reply(unsigned code, expression body, std::string type, std::uint16_t quic_port);
} // namespace pacend
