#include "fastcgi.hpp"
#include "rules.hpp"
#ifdef PACEND_COMPAT
#include "access_log.hpp"
#endif
#include "server.hpp"

#include <pace/crypto/certificates.hpp>
#include <pace/crypto/key_exchange.hpp>
#include <pace/http/url.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <fstream>
#include <limits>
#include <optional>
#include <set>
#include <thread>

namespace pacend
{
namespace
{
namespace fs = std::filesystem;
using namespace std::literals;
using ms = std::chrono::milliseconds;

// Consume known directives in dependency order, independent of their order in the file.
// An unsupported directive is an error even in a location that receives no traffic.
class scope
{
    const std::vector<directive>& nodes;
    std::set<std::string_view> consumed;

public:
    const compatibility& compat;

    scope(const std::vector<directive>& nodes, const compatibility& compat) : nodes(nodes), compat(compat) {}

    std::vector<const directive*> many(std::string_view name, std::size_t min, std::size_t max, bool block = false)
    {
        consumed.insert(name);
        std::vector<const directive*> result;
        for (const auto& d : nodes)
        {
            if (d.name != name)
            {
                continue;
            }
            if (d.block != block || d.args.size() < min || d.args.size() > max)
            {
                fail(d, "invalid arguments or block for " + d.name);
            }
            result.push_back(&d);
        }
        return result;
    }

    const directive* one(std::string_view name, std::size_t n = 1, bool block = false)
    {
        return single(name, n, n, block);
    }

    const directive* single(std::string_view name, std::size_t min, std::size_t max, bool block = false)
    {
        auto items = many(name, min, max, block);
        if (items.size() > 1)
        {
            fail(*items[1], "duplicate " + items[1]->name);
        }
        return items.empty() ? nullptr : items.front();
    }

    void require_value(std::string_view name, std::string_view supported)
    {
        if (auto d = one(name); d && d->args[0] != supported)
        {
            fail(*d, "only '" + d->name + " " + std::string(supported) + "' is supported");
        }
    }

    const std::vector<directive>& entries() const
    {
        return nodes;
    }

    void finish() const
    {
        for (const auto& d : nodes)
        {
            if (!consumed.contains(d.name))
            {
                fail(d, "unknown or misplaced directive '" + d.name + "'");
            }
        }
    }
};

std::size_t number(const directive& d, std::string_view value, std::size_t max, std::size_t min = 1)
{
    std::size_t result{};
    auto [ptr, ec] = std::from_chars(value.data(), value.data() + value.size(), result);
    if (ec != std::errc{} || ptr != value.data() + value.size() || result < min || result > max)
    {
        fail(d, "invalid " + d.name + " value '" + std::string(value) + "'");
    }
    return result;
}

std::chrono::seconds seconds(const directive& d, std::string_view value, std::size_t max = 2147483647)
{
    auto n = lifetime_seconds(d, value);
    if (n <= 0 || value.starts_with('+') || static_cast<std::size_t>(n) > max)
    {
        fail(d, "invalid interval for " + d.name);
    }
    return std::chrono::seconds(n);
}

std::size_t bytes(const directive& d, std::string_view value, bool unlimited = false)
{
    std::size_t scale = 1;
    if (!value.empty())
    {
        switch (pace::ascii::to_lower(value.back()))
        {
        case 'k':
            scale = 1024;
            break;
        case 'm':
            scale = 1024 * 1024;
            break;
        case 'g':
            scale = 1024 * 1024 * 1024;
            break;
        }
        if (scale > 1)
        {
            value.remove_suffix(1);
        }
    }
    const auto limit = number(d, value, std::numeric_limits<std::size_t>::max() / scale, unlimited ? 0 : 1) * scale;
    return limit == 0 ? std::numeric_limits<std::size_t>::max() : limit;
}

// Both upstream servers and cache paths use unique key=value arguments.
using parameters = std::map<std::string_view, std::string_view>;
parameters parameters_of(const directive& d)
{
    parameters result;
    for (std::size_t i = 1; i < d.args.size(); ++i)
    {
        const std::string_view arg = d.args[i];
        const auto pos = arg.find('=');
        const bool flag = arg == "down";
        if ((!flag && (pos == arg.npos || !pos || pos + 1 == arg.size())) ||
            !result.emplace(arg.substr(0, pos), flag ? ""sv : arg.substr(pos + 1)).second)
        {
            fail(d, "invalid or duplicate parameter '" + std::string(arg) + "'");
        }
    }
    return result;
}

struct peer_limits
{
    std::size_t active{};
    ms cooldown = 10s;
    bool operator==(const peer_limits&) const = default;
};

struct upstream
{
    std::vector<std::string> nodes;
    gateway::load_balance balance = gateway::load_balance::round_robin;
    std::size_t idle = 16;
    ms idle_timeout = 30s;
    peer_limits limits;
};
using groups = std::map<std::string, upstream>;

groups read_groups(scope& http)
{
    groups pools;
    for (auto d : http.many("upstream", 1, 1, true))
    {
        auto [it, inserted] = pools.try_emplace(d->args[0]);
        if (!inserted || d->args[0].empty())
        {
            fail(*d, "invalid or duplicate upstream name");
        }
        auto& group = it->second;
        scope block(d->children, http.compat);
        for (auto s : block.many("server", 1, 6))
        {
            auto& address = s->args[0];
            if (address.empty() || address.find_first_of("/?#$@") != address.npos)
            {
                fail(*s, "expected host[:port]");
            }
            // Validate even unused groups during -t.
            try
            {
                (void)gateway::reverse_proxy("/", {"http://" + address});
            }
            catch (const std::exception& e)
            {
                fail(*s, e.what());
            }
            peer_limits limits;
            bool down = false, track_failures = true;
            for (auto [key, value] : parameters_of(*s))
            {
                if (key == "down" && value.empty())
                {
                    down = true;
                }
                else if (key == "max_conns")
                {
                    limits.active = number(*s, value, 2147483647, 0);
                }
                else if (key == "fail_timeout")
                {
                    limits.cooldown = value == "0" || value == "0s" ? 0s : seconds(*s, value);
                }
                else if (key == "max_fails")
                {
                    track_failures = number(*s, value, 1, 0) == 1;
                }
                else if (key != "weight" || value != "1")
                {
                    fail(*s, "unsupported upstream server parameter '" + std::string(key) + "'");
                }
            }
            if (down)
            {
                continue;
            }
            if (!track_failures)
            {
                limits.cooldown = 0s;
            }
            if (!group.nodes.empty() && limits != group.limits)
            {
                fail(*s, "PACE requires the same max_conns and failure policy on all active upstream servers");
            }
            group.limits = limits;
            group.nodes.push_back(address);
        }
        if (group.nodes.empty())
        {
            fail(*d, "upstream requires at least one active server");
        }
        if (block.one("least_conn", 0))
        {
            group.balance = gateway::load_balance::least_connections;
        }
        if (auto k = block.one("keepalive"))
        {
            group.idle = number(*k, k->args[0], 1000000);
        }
        if (auto k = block.one("keepalive_timeout"))
        {
            group.idle_timeout = timeout_value(*k);
        }
        block.finish();
    }
    return pools;
}

struct cache_zone
{
    std::size_t budget{};
    std::chrono::seconds inactive = 10min;
};
using cache_zones = std::map<std::string, cache_zone, std::less<>>;

cache_zones read_caches(scope& http)
{
    cache_zones zones;
    for (auto d : http.many("proxy_cache_path", 2, 6))
    {
        if (d->args.front().empty() || d->args.front().contains('$'))
        {
            fail(*d, "expected a literal cache path");
        }
        cache_zone zone;
        std::string name;
        std::size_t maximum = std::numeric_limits<std::size_t>::max();
        for (auto [key, value] : parameters_of(*d))
        {
            if (key == "keys_zone")
            {
                const auto split = value.find(':');
                if (!split || split == value.npos || value.contains('$'))
                {
                    fail(*d, "expected keys_zone=name:size");
                }
                name = value.substr(0, split);
                zone.budget = bytes(*d, value.substr(split + 1));
            }
            else if (key == "max_size")
            {
                maximum = bytes(*d, value);
            }
            else if (key == "inactive")
            {
                zone.inactive = seconds(*d, value);
            }
            else if (key == "levels")
            {
                if (value.size() > 5 || value.size() % 2 == 0)
                {
                    fail(*d, "invalid cache levels");
                }
                for (std::size_t i = 0; i < value.size(); ++i)
                {
                    if (i % 2 ? value[i] != ':' : (value[i] != '1' && value[i] != '2'))
                    {
                        fail(*d, "invalid cache levels");
                    }
                }
            }
            else if (key != "use_temp_path" || (value != "on" && value != "off"))
            {
                fail(*d, "unsupported proxy_cache_path parameter '" + std::string(key) + "'");
            }
        }
        // PACE stores responses in memory. Never convert a disk budget directly into a RAM budget.
        zone.budget = std::min(maximum, zone.budget);
        if (name.empty() || name == "off" || !zones.emplace(name, zone).second)
        {
            fail(*d, "missing, invalid or duplicate keys_zone");
        }
        http.compat.difference(*d, compat_level::behavior,
                               "PACE stores up to " + std::to_string(zone.budget) +
                                   " bytes per proxy location in memory, without disk storage or temporary files");
    }
    return zones;
}

void validate_header(const directive& d)
{
    const auto& name = d.args[0];
    if (name.empty() ||
        !std::ranges::all_of(name, [](unsigned char c)
                             { return (c < 128 && std::isalnum(c)) || "!#$%&'*+-.^_`|~"sv.contains(c); }))
    {
        fail(d, "invalid header name");
    }
    for (auto field : {"Content-Length", "Transfer-Encoding", "Connection", "Keep-Alive", "Proxy-Connection", "Upgrade",
                       "Trailer", "TE"})
    {
        if (pace::ascii::iequals(name, field))
        {
            fail(d, "protocol-managed header " + name);
        }
    }
    if (d.args.size() == 1)
    {
        return;
    }
    for (unsigned char c : d.args[1])
    {
        if ((c < 32 && c != '\t') || c == 127)
        {
            fail(d, "invalid header value");
        }
    }
}

#ifdef PACEND_LUA
lua_handler script(const directive& d, const fs::path& prefix)
{
    std::string source = d.args[0], name = d.file.string() + ":" + std::to_string(d.line);
    if (d.name.ends_with("_file"))
    {
        name = (prefix / source).string();
        std::ifstream input(name, std::ios::binary);
        if (!input || !fs::is_regular_file(name))
        {
            fail(d, "cannot read Lua script " + name);
        }
        source.assign(std::istreambuf_iterator<char>(input), {});
    }
    try
    {
        return lua_handler(std::move(source), "@" + name);
    }
    catch (const std::exception& e)
    {
        fail(d, e.what());
    }
}
#endif

const directive* lua_code(scope& block, bool access)
{
    const auto* inline_code = block.one(access ? "access_by_lua_block" : "content_by_lua_block", 1, true);
    const auto* file = block.one(access ? "access_by_lua_file" : "content_by_lua_file");
    if (inline_code && file)
    {
        fail(*file, "multiple scripts for one Lua phase");
    }
    const auto* d = inline_code ? inline_code : file;
#ifndef PACEND_LUA
    if (d)
    {
        fail(*d, "this build has Lua disabled");
    }
#endif
    return d;
}

pace::tls::protocol_version protocols(const directive& d)
{
    using version = pace::tls::protocol_version;
    bool v12 = false, v13 = false;
    for (const auto& token : d.args)
    {
        if (token == "TLSv1.2")
        {
            v12 = true;
        }
        else if (token == "TLSv1.3")
        {
            v13 = true;
        }
        else
        {
            fail(d, "PACE supports TLSv1.2 and TLSv1.3");
        }
    }
    return v12 && v13 ? version::automatic : v13 ? version::tls13 : version::tls12;
}

std::vector<pace::crypto::named_group> curves(const directive& d)
{
    using group = pace::crypto::named_group;
    std::vector<group> result;
    std::string_view list = d.args[0];
    if (list == "auto")
    {
        return result;
    }
    for (;;)
    {
        const auto colon = list.find(':');
        const auto name = list.substr(0, colon);
        group id;
        if (name == "X25519")
        {
            id = group::x25519;
        }
        else if (name == "prime256v1" || name == "secp256r1" || name == "P-256")
        {
            id = group::p256;
        }
        else if (name == "secp384r1" || name == "P-384")
        {
            id = group::p384;
        }
        else
        {
            fail(d, "unsupported ssl_ecdh_curve group '" + std::string(name) + "'");
        }
        if (std::ranges::find(result, id) != result.end())
        {
            fail(d, "duplicate ssl_ecdh_curve group");
        }
        result.push_back(id);
        if (colon == list.npos)
        {
            return result;
        }
        list.remove_prefix(colon + 1);
    }
}

struct settings
{
    const cache_zones& zones;
    const fs::path& config_dir;
    cache_zone cache;
    std::chrono::seconds validity = 60s;
    std::shared_ptr<const pace::crypto::trust_store> trust;
    std::shared_ptr<const pace::crypto::credentials> proxy_identity;
    pace::tls::protocol_version proxy_version = pace::tls::protocol_version::automatic;
    bool proxy_h2{};
    std::vector<std::pair<std::string, std::string>> proxy_redirects;
    file_settings files;
    variables vars;
    request_rules rules;
    compression gzip;
    fastcgi_settings cgi;
    bool intercept_errors{};
    filters policy;
    ms timeout = 60s;
    bool buffer_request{}, preserve_host{}, forwarded{};
    std::optional<bool> buffer_response;

    settings(const cache_zones& zones, const fs::path& config_dir) : zones(zones), config_dir(config_dir) {}

    void read_proxy(scope& block)
    {
        if (auto d = block.one("proxy_http_version"))
        {
            if (d->args[0] != "1.1" && d->args[0] != "2")
            {
                fail(*d, "expected proxy_http_version 1.1 or 2");
            }
            proxy_h2 = d->args[0] == "2";
        }
        if (auto d = block.one("proxy_read_timeout"))
        {
            timeout = timeout_value(*d);
        }

        auto redirects = block.many("proxy_redirect", 1, 2);
        if (!redirects.empty())
        {
            proxy_redirects.clear();
        }
        for (auto rule : redirects)
        {
            if (redirects.size() == 1 && rule->args.size() == 1 && rule->args[0] == "off")
            {
                break;
            }
            const auto literal_url = [](const std::string& value)
            {
                const auto url = http::url::parse(value);
                return url && (url->scheme == "http" || url->scheme == "https") && !value.contains('$');
            };
            if (rule->args.size() != 2 || !std::ranges::all_of(rule->args, literal_url))
            {
                fail(*rule, "expected proxy_redirect off or two literal HTTP(S) URL prefixes");
            }
            proxy_redirects.emplace_back(rule->args[0], rule->args[1]);
        }

        // PACE verifies the peer against its URL hostname and sends SNI for DNS names.
        block.require_value("proxy_ssl_server_name", "on");
        block.require_value("proxy_ssl_verify", "on");
        if (auto d = block.single("proxy_ssl_protocols", 1, 4))
        {
            proxy_version = protocols(*d);
        }
        auto cert = block.one("proxy_ssl_certificate");
        auto key = block.one("proxy_ssl_certificate_key");
        if (cert || key)
        {
            if (!cert || !key)
            {
                fail(cert ? *cert : *key, "proxy_ssl_certificate and proxy_ssl_certificate_key must be set together");
            }
            for (auto file : {cert, key})
            {
                if (file->args[0].empty() || file->args[0].contains('$'))
                {
                    fail(*file, "expected a static PEM file path");
                }
            }
            try
            {
                proxy_identity =
                    pace::crypto::credentials::from_pem_files(config_dir / cert->args[0], config_dir / key->args[0]);
            }
            catch (const std::exception& e)
            {
                fail(*cert, e.what());
            }
        }
        if (auto d = block.one("proxy_ssl_trusted_certificate"))
        {
            if (d->args[0].empty() || d->args[0].contains('$'))
            {
                fail(*d, "expected a static CA file path");
            }
            try
            {
                trust = pace::crypto::trust_store(pace::crypto::trust_roots::none)
                            .with_roots_from_pem_file(config_dir / d->args[0]);
            }
            catch (const std::exception& e)
            {
                fail(*d, e.what());
            }
        }
        if (auto d = block.one("proxy_cache"))
        {
            if (d->args[0] == "off")
            {
                cache = {};
            }
            else if (auto it = zones.find(d->args[0]); it != zones.end())
            {
                cache = it->second;
            }
            else
            {
                fail(*d, "unknown proxy_cache zone '" + d->args[0] + "'");
            }
        }
        if (auto d = block.single("proxy_cache_valid", 1, 2))
        {
            if (d->args.size() == 2 && d->args.front() != "200")
            {
                fail(*d, "PACE caches only public GET 200 responses");
            }
            validity = seconds(*d, d->args.back());
        }
        if (auto d = block.single("proxy_cache_methods", 1, 2))
        {
            for (const auto& method : d->args)
            {
                if (method != "GET" && method != "HEAD")
                {
                    fail(*d, "only GET and HEAD are allowed in proxy_cache_methods");
                }
            }
        }
        // Nginx always includes GET and HEAD. Separate HEAD keys would require
        // a cache policy that PACE does not expose.
        block.require_value("proxy_cache_convert_head", "on");
    }

    void read(scope& block, const fs::path& prefix, bool location = false)
    {
        for (auto key : {"fastcgi_index", "fastcgi_read_timeout", "fastcgi_send_timeout", "fastcgi_connect_timeout",
                         "fastcgi_pass_request_headers", "fastcgi_pass_request_body"})
        {
            if (auto d = block.one(key))
            {
                cgi.read(*d);
            }
        }
        auto params = block.many("fastcgi_param", 2, 3);
        if (!params.empty())
        {
            cgi.params.clear();
        }
        for (auto d : params)
        {
            cgi.read(*d);
        }
        for (auto key : {"autoindex", "etag", "max_ranges"})
        {
            if (auto d = block.one(key))
            {
                files.read(*d, prefix);
            }
        }
        if (auto d = block.single("expires", 1, 2))
        {
            files.read(*d, prefix);
        }
        auto root = block.one("root");
        auto alias = location ? block.one("alias") : nullptr;
        if (alias && (root || vars.location))
        {
            fail(*alias, "alias needs a literal location without root");
        }
        if (root || alias)
        {
            files.read(root ? *root : *alias, prefix);
        }
        if (auto d = block.one("types", 0, true))
        {
            files.read(*d, prefix);
        }
        auto indexes = block.many("index", 1, 1024);
        if (!indexes.empty())
        {
            files.indexes.clear();
        }
        for (auto d : indexes)
        {
            files.read(*d, prefix);
        }
        auto pages = block.many("error_page", 2, 1024);
        if (!pages.empty())
        {
            files.errors.clear();
        }
        for (auto d : pages)
        {
            files.read(*d, prefix);
        }
        if (auto d = block.single("try_files", 2, 1024))
        {
            files.read(*d, prefix);
        }
        if (location)
        {
            rules.internal = block.one("internal", 0) != nullptr;
        }

        const auto allow = block.many("allow", 1, 1);
        const auto deny = block.many("deny", 1, 1);
        if (!allow.empty() || !deny.empty())
        {
            rules.access.clear();
        }
        block.many("set", 2, 2);
        block.many("if", 1, 8, true);
        block.many("rewrite", 2, 3);
        for (const auto& d : block.entries())
        {
            if (d.name == "allow" || d.name == "deny")
            {
                rules.access.emplace_back(d);
            }
            if (d.name == "set")
            {
                vars.set(d);
            }
            if (d.name == "if" || d.name == "rewrite")
            {
                rules.rewrites.emplace_back(d, vars, block.compat);
            }
        }
        if (auto d = block.one("default_type"))
        {
            if (d->args[0].empty() || d->args[0].find_first_of("\r\n") != std::string::npos)
            {
                fail(*d, "invalid default_type");
            }
            policy.type = d->args[0];
        }
        block.require_value("access_log", "off");
        auto headers = block.many("add_header", 2, 3);
        if (!headers.empty())
        {
            policy.add.clear();
        }
        for (auto d : headers)
        {
            validate_header(*d);
            if (d->args.size() == 3 && d->args[2] != "always")
            {
                fail(*d, "expected 'always'");
            }
            policy.add.push_back({d->args[0], expression(*d, d->args[1], vars), d->args.size() == 3});
        }
        read_proxy(block);
        auto flag = [&](std::string_view key, auto& dest)
        {
            if (auto d = block.one(key))
            {
                if (d->args[0] != "on" && d->args[0] != "off")
                {
                    fail(*d, "expected on or off");
                }
                dest = d->args[0] == "on";
            }
        };
        flag("gzip", gzip.enabled);
        flag("gzip_vary", gzip.vary);
        if (auto d = block.one("gzip_min_length"))
        {
            gzip.minimum = d->args[0] == "0" ? 0 : bytes(*d, d->args[0], true);
        }
        if (auto d = block.one("gzip_comp_level"))
        {
            gzip.level = static_cast<int>(number(*d, d->args[0], 9));
        }
        auto mimes = block.many("gzip_types", 1, 1024);
        if (!mimes.empty())
        {
            gzip.types.clear();
        }
        for (auto d : mimes)
        {
            gzip.types.insert(gzip.types.end(), d->args.begin(), d->args.end());
        }
        block.require_value("server_tokens", "off");
        block.require_value("tcp_nodelay", "on");
        for (auto key : {"sendfile", "tcp_nopush"})
        {
            if (auto d = block.one(key))
            {
                if (d->args[0] != "on" && d->args[0] != "off")
                {
                    fail(*d, "expected on or off for " + d->name);
                }
                // The file handler reads into memory and PACE never enables TCP_NOPUSH.
                if (d->args[0] == "off")
                {
                    continue;
                }
                block.compat.difference(*d, compat_level::tuning,
                                        d->name == "sendfile" ? "files are read into memory regardless of this setting"
                                                              : "PACE manages TCP writes without applying TCP_NOPUSH");
            }
        }
        flag("proxy_intercept_errors", intercept_errors);
        flag("proxy_buffering", buffer_response);
        flag("proxy_request_buffering", buffer_request);
        auto hidden = block.many("proxy_hide_header", 1, 1);
        if (!hidden.empty())
        {
            policy.hide.clear();
        }
        for (auto d : hidden)
        {
            validate_header(*d);
            policy.hide.push_back(d->args[0]);
        }
        headers = block.many("proxy_set_header", 2, 2);
        if (!headers.empty())
        {
            policy.set.clear();
            preserve_host = forwarded = false;
        }
        for (auto d : headers)
        {
            auto key = pace::ascii::to_lower(d->args[0]);
            auto& value = d->args[1];
            if ((key == "connection" && (value.empty() || pace::ascii::iequals(value, "upgrade") ||
                                         (value == "$connection_upgrade" && vars.find("connection_upgrade")))) ||
                (key == "upgrade" && value == "$http_upgrade"))
            {
                block.compat.difference(*d, compat_level::behavior,
                                        "PACE manages Connection and Upgrade automatically, without this header rule");
                continue;
            }
            validate_header(*d);
            if (key == "host")
            {
                if (value == "$proxy_host")
                {
                    continue;
                }
                if (value.empty())
                {
                    fail(*d, "proxy Host must not be empty");
                }
                preserve_host = true;
                if (value == "$http_host")
                {
                    continue;
                }
            }
            // PACE emits the forwarding fields together using the verified peer and protocol.
            if ((key == "x-forwarded-for" && (value == "$proxy_add_x_forwarded_for" || value == "$remote_addr")) ||
                (key == "x-forwarded-proto" && value == "$scheme"))
            {
                forwarded = true;
                continue;
            }
            if (key.starts_with("x-forwarded-") || key == "forwarded")
            {
                fail(*d, "use proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for");
            }
            policy.set.push_back({d->args[0], expression(*d, value, vars)});
        }
        if (auto d = lua_code(block, true))
        {
#ifdef PACEND_LUA
            policy.access = script(*d, prefix);
#else
            (void)d;
#endif
        }
    }
};

http::handler proxy(const directive& d, const groups& pools, settings& opts, std::string_view path,
                    http::handler& direct)
{
    std::string_view url = d.args.front();
    const auto split = url.find("://");
    if (split != url.npos && url.find('/', split + 3) == url.npos && url.ends_with("$request_uri"))
    {
        url.remove_suffix("$request_uri"sv.size());
        opts.policy.original_uri = true;
    }
    if (split == url.npos || url.find_first_of("?#$@ \r\n\t") != url.npos)
    {
        fail(d, "expected an absolute proxy_pass URL without variables, query or fragment");
    }
    std::string scheme(url.substr(0, split + 3));
    if (opts.proxy_h2)
    {
        if (scheme == "https://")
        {
            scheme = "h2://";
        }
        else if (scheme == "http://")
        {
            scheme = "h2c://";
        }
        else
        {
            fail(d, "proxy_http_version 2 requires an http or https URL");
        }
    }
    const auto slash = url.find('/', split + 3);
    const std::string host(url.substr(split + 3, slash - (split + 3)));
    if (host.empty())
    {
        fail(d, "missing upstream host");
    }
    if (slash != url.npos)
    {
        if (!opts.files.tries.empty())
        {
            fail(d, "use proxy_pass without a URI after try_files");
        }
        if (opts.vars.location || path.starts_with('@'))
        {
            fail(d, "proxy_pass with a URI needs a literal location");
        }
        opts.policy.prefix_size = path.size();
        opts.policy.replacement = url.substr(slash);
    }
    gateway::reverse_proxy_options options;
    options.strip_prefix = false;
    options.timeout = opts.timeout;
    options.stream_idle_timeout = opts.timeout;
    options.preserve_host = opts.preserve_host;
    // Let PACE set a fixed authority on the outbound request. This keeps the
    // original Host for cache keys and X-Forwarded-Host, and the native GET path.
    auto& edits = opts.policy.set;
    const auto is_host = [](const header_rule& rule) { return pace::ascii::iequals(rule.name, "host"); };
    if (opts.preserve_host && std::ranges::count_if(edits, is_host) == 1)
    {
        auto host_rule = std::ranges::find_if(edits, is_host);
        if (const auto* authority = host_rule->value.literal())
        {
            options.upstream_authority = *authority;
            options.preserve_host = false;
            edits.erase(host_rule);
        }
    }
    if (scheme == "https://" || scheme == "h2://" || scheme == "h3://")
    {
        if (scheme == "h3://" && opts.proxy_version == pace::tls::protocol_version::tls12)
        {
            fail(d, "HTTP/3 upstreams require TLSv1.3");
        }
        auto& tls = options.upstream_tls.emplace();
        if (opts.trust)
        {
            tls.trust = opts.trust;
        }
        tls.version = opts.proxy_version;
        tls.identity = opts.proxy_identity;
    }
    options.cache.max_bytes = opts.cache.budget;
    options.cache.ttl = std::min(opts.cache.inactive, opts.validity);
    options.max_connections = 1024;
    if (opts.forwarded)
    {
        options.forwarded = gateway::forwarded_headers::x_forwarded;
    }
    std::vector<std::string> targets;
    if (auto pool = pools.find(host); pool != pools.end())
    {
        for (const auto& addr : pool->second.nodes)
        {
            targets.push_back(scheme + addr);
        }
        options.balance = pool->second.balance;
        const auto& limits = pool->second.limits;
        options.max_connections = limits.active ? limits.active : std::max(options.max_connections, pool->second.idle);
        options.max_idle_connections = std::min(options.max_connections, pool->second.idle);
        options.idle_timeout = pool->second.idle_timeout;
        options.fail_timeout = limits.cooldown;
    }
    else
    {
        targets.push_back(scheme + host);
    }
    const bool buffered = opts.cache.budget || opts.buffer_request || opts.buffer_response.value_or(false) ||
                          opts.gzip.enabled || opts.intercept_errors || !opts.rules.rewrites.empty() ||
                          !opts.rules.access.empty() || opts.rules.internal || !opts.files.tries.empty();
    // Only an explicit (possibly inherited) "off" opts into committing a 200 before the
    // origin finishes. Otherwise a truncated fixed-length GET can still become a 502.
    if (!buffered && opts.buffer_response == false)
    {
        options.relay_threshold = 128 * 1024;
    }
    if (!opts.proxy_redirects.empty())
    {
        // Edit final fields through PACE so cached responses retain the origin URLs.
        options.response_headers = [rules = std::move(opts.proxy_redirects)](unsigned, http::header_map& fields)
        {
            for (auto& field : fields)
            {
                std::size_t start = 0;
                if (pace::ascii::iequals(field.name, "Refresh"))
                {
                    start = pace::ascii::to_lower(field.value).find("url=");
                    if (start == std::string::npos)
                    {
                        continue;
                    }
                    start += 4;
                }
                else if (!pace::ascii::iequals(field.name, "Location"))
                {
                    continue;
                }
                for (const auto& [from, to] : rules)
                {
                    if (field.value.compare(start, from.size(), from) == 0)
                    {
                        field.value.replace(start, from.size(), to);
                        break;
                    }
                }
            }
        };
    }
    // PACE's general and HTTP/1-only response edits are mutually exclusive.
    const bool native = options.relay_threshold && scheme == "http://" && !options.response_headers &&
                        opts.policy.configure_relay(options);
    gateway::reverse_proxy service("/", std::move(targets), std::move(options));
    if (buffered)
    {
        return [service, cache = opts.cache.budget != 0](http::request req)
        {
            // Only convert the upstream copy after evaluating request variables.
            // PACE caches the GET and suppresses the body for the original HEAD.
            if (cache && req.method == "HEAD" && req.body.empty())
            {
                req.method = "GET";
            }
            return service(std::move(req));
        };
    }
    opts.policy.streaming = true;
    auto handler = service.as_handler();
    if (native)
    {
        direct = handler;
    }
    return handler;
}

struct compiler
{
    fs::path prefix;
    groups pools;
    std::size_t workers;
    std::shared_ptr<status_monitor> monitor;
    std::shared_ptr<access_sink> log;

    http::handler content(scope& block, const directive& origin, settings opts, std::string_view path, bool server)
    {
        auto returns = block.many("return", 1, 2);
        auto status = block.one("pacend_status", 0);
        auto pass = server ? nullptr : block.one("proxy_pass");
        auto fcgi = server ? nullptr : block.one("fastcgi_pass");
        auto lua = lua_code(block, false);
        if (returns.size() + bool(status) + bool(pass) + bool(fcgi) + bool(lua) > 1)
        {
            fail(origin, "conflicting content handlers");
        }
        http::handler inner, direct;
        if (pass || fcgi || lua || status || !returns.empty())
        {
            opts.policy.freshness = opts.files;
        }
        if (!pass)
        {
            opts.policy.set.clear();
            opts.policy.hide.clear();
        }

        if (!returns.empty())
        {
            auto& d = *returns.front();
            rewrite_rule response(d, opts.vars, block.compat);
            inner = reply(response.status, std::move(response.result), opts.policy.type, opts.policy.quic_port);
        }
        else if (status)
        {
            if (!monitor)
            {
                monitor = std::make_shared<status_monitor>(workers);
            }
            inner = [stats = monitor] { return stats->report(); };
        }
        else if (fcgi)
        {
            if (opts.files.alias)
            {
                fail(*fcgi, "fastcgi_pass cannot be combined with alias");
            }
            inner = fastcgi(*fcgi, opts.cgi, opts.files.root.empty() ? prefix / "html" : opts.files.root, opts.vars,
                            opts.policy.quic_port);
        }
        else if (pass)
        {
            try
            {
                inner = proxy(*pass, pools, opts, path, direct);
            }
            catch (const std::invalid_argument& e)
            {
                fail(*pass, e.what());
            }
        }
#ifdef PACEND_LUA
        else if (lua)
        {
            // Run both Lua phases in a single invocation to retain ngx.ctx and response headers.
            auto access = std::exchange(opts.policy.access, std::nullopt);
            inner =
                [code = script(*lua, prefix), type = opts.policy.type, access = std::move(access)](http::request req)
            {
                std::string scratch;
                const auto uri = request_uri(req, scratch);
                return access ? code.with_access(*access, req, uri, type) : code(req, uri, type);
            };
        }
#endif
        else if (!opts.files.root.empty() || !opts.files.tries.empty())
        {
            try
            {
                inner = static_content(opts.files, opts.policy.type, path);
            }
            catch (const std::exception& e)
            {
                fail(origin, e.what());
            }
        }
        else
        {
            inner = [] { return http::text("Not Found\n", 404); };
        }
        const bool streaming = opts.policy.streaming;
        auto type = opts.policy.type;
        auto result = std::move(opts.policy).apply(std::move(inner));
        if ((pass || fcgi || lua || status) && !opts.files.tries.empty())
        {
            result = try_files(opts.files, path, std::move(result));
        }
        result = std::move(opts.rules)
                     .apply(std::move(result), opts.files.redirects, std::move(type), opts.policy.quic_port);
        if (!pass || opts.intercept_errors)
        {
            result = error_pages(opts.files, std::move(result));
        }
        result = opts.gzip.apply(std::move(result));
#ifdef PACEND_COMPAT
        if (log)
        {
            result = log->wrap(origin, std::move(result), streaming, direct);
        }
#else
        (void)streaming;
#endif
        return relay_get(std::move(direct), std::move(result));
    }

    http::handler routes(scope& block, const directive& origin, const settings& common, std::string_view parent = {})
    {
        const bool server = parent.empty();
        auto redirects = server ? std::make_shared<file_redirects>() : common.files.redirects;
        auto base = common;
        base.files.redirects = redirects;
        std::vector<location> entries;
        std::set<std::pair<std::string, bool>> seen;
        auto children = block.many("location", 1, 2, true);
        if (server && !children.empty())
        {
            auto returns = block.many("return", 1, 2);
            if (returns.size() > 1)
            {
                fail(*returns[1], "duplicate return");
            }
            if (!returns.empty())
            {
                base.rules.rewrites.emplace_back(*returns[0], base.vars, block.compat);
            }
            for (const auto& d : origin.children)
            {
                if (d.name == "pacend_status" || d.name.starts_with("content_by_lua_"))
                {
                    fail(d, "server content conflicts with locations");
                }
            }
        }
        for (auto d : children)
        {
            const auto modifier = d->args.size() == 2 ? d->args.front() : "";
            const bool exact = modifier == "=", priority = modifier == "^~";
            const bool regex = modifier == "~" || modifier == "~*";
            const auto& path = d->args.back();
            const bool named = path.starts_with('@') && modifier.empty();
            if (!server && (named || (!regex && !path.starts_with(parent))))
            {
                fail(*d, "nested location must be within " + std::string(parent));
            }
            if (!modifier.empty() && !exact && !priority && !regex)
            {
                fail(*d, "unsupported location modifier");
            }
            if (!named && !regex && (!path.starts_with('/') || path.find_first_of("?#\\") != path.npos))
            {
                fail(*d, "invalid location path");
            }
            if (!regex && !seen.emplace(path, exact).second)
            {
                fail(*d, "duplicate location " + path);
            }
            scope child(d->children, block.compat);
            auto opts = base;
            if (regex)
            {
                opts.vars.location.emplace(*d, path, modifier == "~*");
            }
            auto match = opts.vars.location;
            opts.read(child, prefix, true);
            const bool nested =
                std::ranges::any_of(d->children, [](const auto& item) { return item.name == "location"; });
            if (nested && (exact || named || regex))
            {
                fail(*d, "nested locations need a literal prefix parent");
            }
            auto handler = nested ? routes(child, *d, opts, path) : content(child, *d, std::move(opts), path, false);
            child.finish();
            if (named)
            {
                redirects->named.emplace(path, std::move(handler));
            }
            else
            {
                entries.push_back({path, exact, std::move(handler), priority, std::move(match)});
            }
        }
        std::string fallback(server ? std::string_view("/") : parent);
        if (!seen.contains({fallback, false}))
        {
            entries.push_back({fallback, false, content(block, origin, base, fallback, server)});
        }
        auto table = locations(std::move(entries));
        return server ? with_redirects(redirects, std::move(table)) : table;
    }
};

struct limits
{
    std::size_t body = 1024 * 1024;
    std::size_t requests = 1000;
    bool keepalive = true;
    std::optional<std::size_t> h2_streams, h3_streams;
    ms idle = 75s, send = 60s, accept = 5s, request = 300s;
    pace::tls::protocol_version tls_version = pace::tls::protocol_version::automatic;
    std::vector<pace::crypto::named_group> tls_groups;
    bool tickets = true;
    bool cache_off = false;
    std::chrono::seconds session_timeout = 5min;
    bool operator==(const limits&) const = default;

    void read(scope& block)
    {
        block.require_value("http2", "on");
        block.require_value("http3", "on");
        if (auto d = block.one("ssl_prefer_server_ciphers"))
        {
            if (d->args[0] != "on" && d->args[0] != "off")
            {
                fail(*d, "expected ssl_prefer_server_ciphers on or off");
            }
            // PACE selects the first mutually supported suite in server order for TLS 1.2 and 1.3.
            if (d->args[0] == "off")
            {
                block.compat.difference(*d, compat_level::policy, "PACE uses server cipher order, not client order");
            }
        }
        if (auto d = block.one("http2_max_concurrent_streams"))
        {
            h2_streams = number(*d, d->args[0], 10000);
        }
        if (auto d = block.one("http3_max_concurrent_streams"))
        {
            h3_streams = number(*d, d->args[0], 10000);
        }
        // PACE uses a stateless ticket ring. Never accept a stateful cache
        // directive and silently substitute different resumption semantics.
        if (auto d = block.one("ssl_session_cache"))
        {
            if (d->args[0] != "none" && d->args[0] != "off")
            {
                fail(*d, "ssl_session_cache supports off or none; stateful session caches are unavailable");
            }
            cache_off = d->args[0] == "off";
        }
        if (auto d = block.one("ssl_session_tickets"))
        {
            if (d->args[0] != "on" && d->args[0] != "off")
            {
                fail(*d, "expected ssl_session_tickets on or off");
            }
            tickets = d->args[0] == "on";
        }
        if (auto d = block.one("ssl_session_timeout"))
        {
            session_timeout = seconds(*d, d->args[0], 7 * 86400);
        }
        block.require_value("ssl_early_data", "off");
        if (auto d = block.one("send_timeout"))
        {
            send = timeout_value(*d);
        }
        if (auto d = block.one("client_header_timeout"))
        {
            accept = timeout_value(*d);
        }
        if (auto d = block.one("client_body_timeout"))
        {
            request = timeout_value(*d);
        }
        if (auto d = block.single("ssl_protocols", 1, 4))
        {
            tls_version = protocols(*d);
        }
        if (auto d = block.one("ssl_ecdh_curve"))
        {
            tls_groups = curves(*d);
        }
        if (auto d = block.one("client_max_body_size"))
        {
            body = bytes(*d, d->args[0], true);
        }
        if (auto d = block.one("keepalive_requests"))
        {
            requests = number(*d, d->args[0], 1000000000);
        }
        if (auto d = block.one("keepalive_timeout"))
        {
            keepalive = d->args[0] != "0" && d->args[0] != "0s" && d->args[0] != "0ms";
            if (keepalive)
            {
                idle = timeout_value(*d);
            }
        }
    }

    template <class Options> void apply(Options& protocol) const
    {
        protocol.bounds.max_requests_per_connection = keepalive ? requests : 1;
        protocol.bounds.max_body_bytes = body;
        protocol.send_timeout = send;
        protocol.request_timeout = request;
        if constexpr (std::is_same_v<Options, pace::http1::server_options>)
        {
            // On HTTP/1 max_streamed_body_bytes also caps responses. Restrict uploads only.
            protocol.admit = [n = body](const auto&) { return pace::http1::admission::accept(n); };
            protocol.header_timeout = idle;
        }
        else
        {
            protocol.bounds.max_streamed_body_bytes = body;
            protocol.idle_timeout = idle;
            auto streams = std::is_same_v<Options, pace::http2::server_options> ? h2_streams : h3_streams;
            if (streams)
            {
                protocol.bounds.max_concurrent_streams = *streams;
                protocol.bounds.max_concurrent_handlers = *streams;
            }
        }
    }
};

struct site
{
    const directive* origin;
    std::vector<std::string> names;
    http::handler handler;
    fs::path cert, key;
};

struct binding
{
    pace::tcp::endpoint endpoint;
    std::set<std::size_t> sites;
    std::optional<int> backlog;
    pace::socket_options socket;

    void keepalive(const directive& d, std::string_view value)
    {
        if (socket.keepalive)
        {
            fail(d, "duplicate listen so_keepalive");
        }
        if (value == "on" || value == "off")
        {
            socket.keepalive = value == "on";
            return;
        }
        const auto first = value.find(':');
        const auto second = first == value.npos ? value.npos : value.find(':', first + 1);
        if (second == value.npos || value == "::")
        {
            fail(d, "expected so_keepalive=on, off or idle:interval:count");
        }
        socket.keepalive = true;
        const auto interval = value.substr(first + 1, second - first - 1);
        constexpr auto max = std::numeric_limits<int>::max();
        if (first)
        {
            socket.keepalive_idle = seconds(d, value.substr(0, first), max);
        }
        if (!interval.empty())
        {
            socket.keepalive_interval = seconds(d, interval, max);
        }
        if (second + 1 != value.size())
        {
            socket.keepalive_count = number(d, value.substr(second + 1), max);
        }
    }
};

struct listener
{
    bool tls{};
    std::set<std::size_t> quic_sites;
    std::string quic_address;
    bool reuse_port{};
    std::map<std::string, binding> addresses;
    limits bounds;
    std::vector<std::size_t> sites;
    std::optional<std::size_t> primary;

    template <class Options>
    void apply(Options& opts, std::size_t connections, const std::string& address, const binding& bind) const
    {
        opts.tcp.reuse_port = reuse_port;
        opts.tcp.socket = bind.socket;
        if (bind.backlog)
        {
            opts.tcp.backlog = *bind.backlog;
        }
        opts.accept_timeout = bounds.accept;
        if (connections)
        {
            opts.max_connections = connections;
        }
        if (address == "0.0.0.0")
        {
            opts.family = http::listen_family::ipv4;
        }
        if (address == "::")
        {
            opts.family = http::listen_family::ipv6;
        }
        bounds.apply(opts.http1);
        bounds.apply(opts.http2);
    }

    void bind(http::app& app, std::size_t connections) const
    {
        for (const auto& [address, options] : addresses)
        {
            const auto& local = options.endpoint;
            if (!tls)
            {
                http::listen_options opts;
                apply(opts, connections, address, options);
                app.listen(local, std::move(opts));
                continue;
            }
            http::tls_listen_options opts;
            opts.tls.version = bounds.tls_version;
            opts.tls.groups = bounds.tls_groups;
            // A listener has a private key ring, shared by its worker threads.
            // Reloading a generation starts a fresh ring. Early data remains off.
            if (bounds.tickets && !bounds.cache_off)
            {
                opts.tls.tickets = std::make_shared<pace::tls::ticket_keys>(bounds.session_timeout);
            }
            apply(opts, connections, address, options);
            if (!quic_sites.empty())
            {
                auto& h3 = opts.http3.emplace();
                bounds.apply(h3.server);
                if (bounds.h3_streams)
                {
                    h3.transport.initial_max_streams_bidi = *bounds.h3_streams;
                }
            }
            app.listen_tls(local, std::move(opts));
        }
    }
};

using ports = std::map<std::uint16_t, listener>;
void listen(ports& all, const directive& d, const limits& bounds, std::size_t index)
{
    auto address = d.args[0];
    if (address.find_first_not_of("0123456789") == address.npos)
    {
        address = "0.0.0.0:" + address;
    }
    else if (!address.contains(':') || address.ends_with(']'))
    {
        address += ":80";
    }
    if (address.starts_with("*:"))
    {
        address.replace(0, 1, "0.0.0.0");
    }
    pace::tcp::endpoint ep;
    try
    {
        ep = http::parse_listen_endpoint(address);
    }
    catch (const std::invalid_argument& e)
    {
        fail(d, e.what());
    }
    if (!ep.port)
    {
        fail(d, "listen requires a non-zero port");
    }
    auto [it, fresh] = all.try_emplace(ep.port);
    auto& port = it->second;
    const bool udp = std::ranges::find(d.args, "quic") != d.args.end();
    binding* options = udp ? nullptr : &port.addresses[ep.address];
    bool tls = false, quic = false, primary = false, http2 = false, reuse_port = false;
    for (std::size_t i = 1; i < d.args.size(); ++i)
    {
        const auto& arg = d.args[i];
        if (arg == "ssl")
        {
            tls = true;
        }
        else if (arg == "quic")
        {
            quic = true;
        }
        else if (arg == "http3")
        {
            quic = true;
        }
        else if (arg == "http2")
        {
            http2 = true;
        }
        else if (arg == "default_server" || arg == "default")
        {
            primary = true;
        }
        else if (arg == "reuseport")
        {
            reuse_port = true;
        }
        else if (options && arg.starts_with("backlog="))
        {
            if (options->backlog)
            {
                fail(d, "duplicate listen backlog");
            }
            options->backlog = number(d, std::string_view(arg).substr(8), std::numeric_limits<int>::max());
        }
        else if (options && arg.starts_with("so_keepalive="))
        {
            options->keepalive(d, std::string_view(arg).substr(13));
        }
        else if (options && arg == "ipv6only=on" && ep.address.contains(':'))
        {
            // PACE binds IPv6 addresses with IPV6_V6ONLY by default.
        }
        else
        {
            fail(d, "unsupported listen parameter '" + arg + "'");
        }
    }
    if ((http2 || (quic && !udp)) && !tls)
    {
        fail(d, "listen http2/http3 requires ssl");
    }
    if (udp && tls)
    {
        fail(d, "use separate quic and ssl listen directives");
    }
    port.reuse_port |= reuse_port;
    if (fresh)
    {
        port.bounds = bounds;
    }
    else if (port.bounds != bounds)
    {
        fail(d, "servers sharing a port must use the same protocol, TLS and request limits");
    }
    if (primary)
    {
        if (port.primary && *port.primary != index)
        {
            fail(d, "duplicate default_server");
        }
        port.primary = index;
    }
    if (quic)
    {
        if (!port.quic_sites.insert(index).second)
        {
            fail(d, "duplicate QUIC listener");
        }
        if (!port.quic_address.empty() && port.quic_address != ep.address)
        {
            fail(d, "QUIC requires one address per port");
        }
        port.quic_address = ep.address;
    }
    if (udp)
    {
        return;
    }
    if (!port.sites.empty() && tls != port.tls)
    {
        fail(d, "conflicting ssl settings for one listener");
    }
    if (!options->sites.insert(index).second)
    {
        fail(d, "duplicate listen");
    }
    options->endpoint = ep;
    if (std::ranges::find(port.sites, index) != port.sites.end())
    {
        return;
    }
    port.tls = tls;
    port.sites.push_back(index);
}

http::handler install(server& result, ports& all, const std::vector<site>& sites, std::size_t connections)
{
    std::map<std::uint16_t, http::handler> handlers;
    std::uint16_t h3 = 0;
    std::optional<std::size_t> tls_default;
    std::set<std::size_t> secure;
    for (const auto& [number, port] : all)
    {
        if (!port.quic_sites.empty())
        {
            if (!port.tls || h3 || port.addresses.size() != 1 || !port.addresses.contains(port.quic_address))
            {
                throw std::invalid_argument("QUIC requires one matching ssl listener and a single HTTP/3 port");
            }
            if (port.bounds.tls_version == pace::tls::protocol_version::tls12)
            {
                fail(*sites[*port.quic_sites.begin()].origin, "QUIC requires TLSv1.3 in ssl_protocols");
            }
            if (port.quic_sites != std::set<std::size_t>(port.sites.begin(), port.sites.end()))
            {
                fail(*sites[*port.quic_sites.begin()].origin, "QUIC and TLS must serve the same virtual hosts");
            }
            h3 = number;
        }
        for (const auto& [address, options] : port.addresses)
        {
            if (options.sites != port.addresses.begin()->second.sites)
            {
                fail(*sites[*options.sites.begin()].origin, "addresses on the same port require the same TCP sites");
            }
            const auto* wildcard = address.contains(':') ? "::" : "0.0.0.0";
            if (address != wildcard && port.addresses.contains(wildcard))
            {
                fail(*sites[*options.sites.begin()].origin, "overlapping wildcard and specific listen addresses");
            }
        }
        auto primary = port.primary.value_or(port.sites.front());
        if (std::ranges::find(port.sites, primary) == port.sites.end())
        {
            fail(*sites[primary].origin, "default_server must listen on TCP");
        }
        auto& base = sites[primary];
        if (port.tls)
        {
            if (base.cert.empty())
            {
                fail(*base.origin, "ssl listener requires ssl_certificate and ssl_certificate_key");
            }
            if (tls_default && (base.cert != sites[*tls_default].cert || base.key != sites[*tls_default].key))
            {
                fail(*base.origin, "TLS listeners must share their default identity");
            }
            tls_default = primary;
            secure.insert(port.sites.begin(), port.sites.end());
        }

        http::router hosts;
        hosts.mount("/", base.handler);
        for (auto index : port.sites)
        {
            const auto& current = sites[index];
            if (current.names.empty() && index != primary)
            {
                fail(*current.origin, "non-default server needs server_name");
            }
            for (const auto& name : current.names)
            {
                if (name == "_" && index == primary)
                {
                    continue;
                }
                if (name.empty() || name.contains(':'))
                {
                    fail(*current.origin, "expected server_name without a port");
                }
                http::router paths;
                paths.mount("/", current.handler);
                try
                {
                    hosts.host(name, std::move(paths));
                }
                catch (const std::exception& e)
                {
                    fail(*current.origin, e.what());
                }
            }
        }
        handlers.emplace(number, port.sites.size() == 1 ? base.handler : http::handler(std::move(hosts)));
        port.bind(result.app, connections);
    }

    http::router routes;
    auto root = listeners(std::move(handlers), h3);
    routes.mount("/", root);
    result.app.mount_routes("/", routes);
    if (tls_default)
    {
        const auto& base = sites[*tls_default];
        result.app.certificate(base.cert, base.key);
        for (auto index : secure)
        {
            const auto& current = sites[index];
            if (current.cert.empty() || (current.cert == base.cert && current.key == base.key))
            {
                continue;
            }
            // PACE has one SNI table across all TLS listeners. An identity
            // must never leak onto a port where its site was not configured.
            if (std::ranges::any_of(
                    all, [&](const auto& item)
                    { return item.second.tls && !item.second.addresses.begin()->second.sites.contains(index); }))
            {
                fail(*current.origin, "a distinct SNI certificate must be configured on every TLS listener");
            }
            result.app.site(current.names).certificate(current.cert, current.key).mount_routes("/", routes);
        }
    }
    return root;
}
} // namespace

server configure(const std::vector<directive>& tree, const fs::path& file, const fs::path& prefix,
                 const compatibility& compat, bool supervised, std::shared_ptr<access_sink> log)
{
    scope main(tree, compat);
    server result;
    main.require_value("daemon", "off");
    if (auto d = main.one("worker_processes"))
    {
        result.options.workers =
            d->args[0] == "auto" ? std::max(1u, std::thread::hardware_concurrency()) : number(*d, d->args[0], 1024);
    }
    if (auto d = main.single("worker_cpu_affinity", 1, 1024))
    {
        worker_affinity(*d, compat, result.options);
    }
    if (auto d = main.one("worker_shutdown_timeout"))
    {
        result.options.drain_timeout = timeout_value(*d);
    }
    std::size_t connections = 0;
    if (auto events = main.one("events", 0, true))
    {
        scope block(events->children, compat);
        block.require_value("multi_accept", "off");
        block.require_value("accept_mutex", "off");
        if (auto d = block.one("worker_connections"))
        {
            connections = number(*d, d->args[0], 10000000) * result.options.workers;
        }
        block.finish();
    }
    auto http_block = main.one("http", 0, true);
    main.finish();
    if (!http_block)
    {
        throw std::runtime_error(file.string() + ": missing http block");
    }
    scope http(http_block->children, compat);
    // These tune nginx's hash tables. PACEND uses its own precompiled lookup tables.
    for (auto key : {"types_hash_max_size", "types_hash_bucket_size", "server_names_hash_max_size",
                     "server_names_hash_bucket_size", "variables_hash_max_size", "variables_hash_bucket_size",
                     "map_hash_max_size", "map_hash_bucket_size"})
    {
        if (auto d = http.one(key))
        {
            number(*d, d->args[0], 2147483647);
            compat.difference(*d, compat_level::tuning, "PACEND lookup tables do not use Nginx hash sizing");
        }
    }
    compiler build{prefix, read_groups(http), result.options.workers, {}, std::move(log)};
    const auto zones = read_caches(http);
    const auto config_dir = file.parent_path();
    settings defaults(zones, config_dir);
    defaults.vars.maps(http.many("map", 2, 2, true));
    if (supervised)
    {
        defaults.files.root = prefix / "html";
    }
    defaults.read(http, prefix);
    limits common;
    common.read(http);
    // PEM paths in nginx are relative to the main configuration directory,
    // including declarations in files brought in with include.
    const auto certificate = [&](scope& block, site& current)
    {
        auto cert = block.one("ssl_certificate");
        auto key = block.one("ssl_certificate_key");
        if (bool(cert) != bool(key))
        {
            fail(cert ? *cert : *key, "ssl_certificate and ssl_certificate_key must appear together");
        }
        if (cert)
        {
            for (auto source : {cert, key})
            {
                if (source->args[0].empty() || source->args[0].contains('$'))
                {
                    fail(*source, "expected a static PEM file path");
                }
            }
            current.cert = file.parent_path() / cert->args[0];
            current.key = file.parent_path() / key->args[0];
        }
    };
    site inherited{http_block, {}, {}, {}, {}};
    certificate(http, inherited);

    ports all;
    std::vector<site> sites;
    for (auto d : http.many("server", 0, 0, true))
    {
        scope block(d->children, http.compat);
        auto opts = defaults;
        opts.read(block, prefix);
        auto bounds = common;
        bounds.read(block);
        site current{d, {}, {}, inherited.cert, inherited.key};
        for (auto names : block.many("server_name", 1, 1024))
        {
            current.names.insert(current.names.end(), names->args.begin(), names->args.end());
        }
        if (!current.names.empty())
        {
            opts.cgi.server_name = current.names.front();
        }
        certificate(block, current);
        const auto endpoints = block.many("listen", 1, 12);
        if (endpoints.empty())
        {
            fail(*d, "server requires an explicit listen");
        }
        for (auto item : endpoints)
        {
            listen(all, *item, bounds, sites.size());
        }
        for (const auto& [port, listener] : all)
        {
            if (listener.quic_sites.contains(sites.size()))
            {
                opts.policy.quic_port = port;
            }
        }
        current.handler = build.routes(block, *d, opts);
        block.finish();
        sites.push_back(std::move(current));
    }
    http.finish();
    if (sites.empty())
    {
        fail(*http_block, "http requires a server");
    }
    for (auto& [_, port] : all)
    {
        // During reload the old and new generation briefly own the TCP listeners together.
        port.reuse_port |= supervised;
    }
    auto root = install(result, all, sites, connections);
#ifdef PACEND_COMPAT
    if (build.log && build.log->observe_routes(root))
    {
        if (build.monitor)
        {
            build.monitor->access = build.log;
        }
        else
        {
            result.app.observe(build.log);
        }
    }
#endif
    if (build.monitor)
    {
        result.app.observe(build.monitor);
    }
    return result;
}
} // namespace pacend
