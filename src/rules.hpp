#pragma once

#include "compatibility.hpp"
#include "files.hpp"

namespace pacend
{
struct access_rule
{
    bool permit;
    int family{};
    std::array<unsigned char, 16> address{};
    unsigned bits{};
    explicit access_rule(const directive& d);
    bool matches(std::string_view peer) const;
};

struct rewrite_rule
{
    struct condition
    {
        expression subject, compare;
        std::optional<pattern> regex;
        bool negate{}, comparison{};
        condition(const directive& d, const variables& vars);
        bool test(const http::request& req, std::uint16_t port, std::string& storage, captures& groups) const;
    };
    std::optional<condition> guard;
    std::optional<pattern> match;
    expression result;
    unsigned status{};
    bool stop{};
    rewrite_rule(const directive& d, const variables& vars, const compatibility& compat);
};

struct request_rules
{
    std::vector<access_rule> access;
    std::vector<rewrite_rule> rewrites;
    bool internal{};
    http::handler apply(http::handler next, std::shared_ptr<file_redirects> redirects, std::string type,
                        std::uint16_t port) &&;
};

struct compression
{
    bool enabled{}, vary{};
    int level = 1;
    std::size_t minimum = 20;
    std::vector<std::string> types;
    http::handler apply(http::handler next) const;
};
} // namespace pacend
