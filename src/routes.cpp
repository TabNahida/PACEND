#include "routes.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <ranges>

namespace pacend
{
using namespace std::literals;
using http::request;
using http::response;
using pace::task;

namespace
{
bool valid_field(std::string_view value)
{
    return std::ranges::none_of(value, [](unsigned char c) { return (c < 32 && c != '\t') || c == 127; });
}
} // namespace

// Match on the decoded, merged path. Leave the request-target intact for $request_uri
// and for proxy_pass without a URI. Never treat an encoded separator as a new segment.
std::string_view request_uri(const request& req, std::string& scratch)
{
    // The common case needs one pass, including the query boundary.
    const std::string_view target = req.target;
    if (!target.starts_with('/'))
    {
        return {};
    }
    std::size_t pos = 1;
    for (; pos < target.size(); ++pos)
    {
        const char c = target[pos];
        if (c == '?')
        {
            return target.substr(0, pos);
        }
        if (c == '%' || c == '#' || c == '\\' || ((c == '/' || c == '.') && target[pos - 1] == '/'))
        {
            break;
        }
    }
    if (pos == target.size())
    {
        return target;
    }
    auto path = target.substr(0, target.find('?', pos));
    if (!path.starts_with('/') || path.find_first_of("#\\") != path.npos)
    {
        return {};
    }
    if (path.contains('%') || path.contains("//"))
    {
        scratch.clear();
        scratch.reserve(path.size());
        for (std::size_t i = 0; i < path.size(); ++i)
        {
            auto c = path[i];
            if (c == '%')
            {
                if (i + 2 >= path.size())
                {
                    return {};
                }
                unsigned value{};
                const char* hex = path.data() + i + 1;
                if (std::from_chars(hex, hex + 2, value, 16).ptr != hex + 2 || value < 32 || value == 127 ||
                    value == '/' || value == '\\')
                {
                    return {};
                }
                c = static_cast<char>(value);
                i += 2;
            }
            if (c != '/' || !scratch.ends_with('/'))
            {
                scratch += c;
            }
        }
        path = scratch;
    }
    if (path.contains("/.") && (path.ends_with("/.") || path.ends_with("/..") || path.contains("/./") ||
                                path.contains("/../") || path.contains("/.;") || path.contains("/..;")))
    {
        return {};
    }
    return path;
}

// Keep decoded filenames separate from URI paths. A second decode of a literal
// percent sign would make the probe and PACE refer to different files.
std::string encode_uri_path(std::string_view path, std::string out)
{
    constexpr auto hex = "0123456789ABCDEF";
    out.reserve(out.size() + path.size());
    for (unsigned char c : path)
    {
        if (c <= 32 || c >= 127 || c == '%' || c == '?' || c == '#')
        {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
        else
        {
            out += static_cast<char>(c);
        }
    }
    return out;
}

http::handler reply(unsigned code, expression body, std::string type, std::uint16_t quic_port)
{
    return [code, body = std::move(body), type = std::move(type), quic_port](const request& req)
    {
        auto text = body.render(req, quic_port);
        if (code == 204 || code == 304)
        {
            return response{.status = code, .content_type = ""};
        }
        if ((code == 301 || code == 302 || code == 303 || code == 307 || code == 308) && !text.empty())
        {
            if (!valid_field(text))
            {
                return http::text("Bad Request\n", 400);
            }
            return response{.status = code, .content_type = "", .headers = {{"Location", std::move(text)}}};
        }
        return response{.status = code, .body = std::move(text), .content_type = type};
    };
}

namespace
{
// PACE's public handler call buffers both directions. Keep the choice between
// streaming and buffered handlers at request-head time, including PACE's specialized
// HTTP/1 proxy route. The immutable tables own the selected handlers for the whole run.
template <class Lookup> class selector final : public http::detail::handler_base
{
public:
    selector(Lookup select, bool streams) : handler_base(streams), select_(std::move(select)) {}

    task<response> call(request& req, bool borrowed) const override
    {
        if (const auto* h = select_(req))
        {
            return http::detail::handler_access::run(*h, req, borrowed);
        }
        return http::detail::immediate_response(http::text("Bad Request\n", 400));
    }

    const http::detail::streaming_function* stream_for(const request& req) const override
    {
        // A tree of buffered handlers only needs the lookup in call(), after the request body arrives.
        if (streams())
        {
            if (const auto* h = select_(req))
            {
                return http::detail::select_stream(*h, req);
            }
        }
        return nullptr;
    }

private:
    Lookup select_;
};

template <class Lookup> http::handler select_handler(Lookup select, bool streams = true)
{
    return http::detail::handler_access::make(std::make_shared<selector<Lookup>>(std::move(select), streams));
}

void rewrite(request& req, std::size_t prefix, const std::string& replacement)
{
    const auto raw = std::string_view(req.target).substr(0, req.target.find('?'));
    if (!raw.contains('%') && !raw.contains("//"))
    {
        req.target.replace(0, prefix, replacement);
        return;
    }
    // The prefix length is in decoded bytes. Re-escape the suffix without touching the query.
    std::string scratch;
    auto suffix = request_uri(req, scratch).substr(prefix);
    auto target = encode_uri_path(suffix, replacement);
    if (raw.size() < req.target.size())
    {
        target += std::string_view(req.target).substr(raw.size());
    }
    req.target = std::move(target);
}

using fields = http::header_map;
void set_field(request& req, http::header_field edit)
{
    req.headers.erase_if([&](const auto& field) { return pace::ascii::iequals(field.name, edit.name); });
    if (!edit.value.empty())
    {
        req.headers.push_back(std::move(edit));
    }
}

std::optional<response> prepare(const filters& policy, request& req, fields& extra)
{
    std::optional<response> denied;
#ifdef PACEND_LUA
    if (policy.access)
    {
        std::string scratch;
        denied = policy.access->access(req, request_uri(req, scratch), policy.type);
    }
#endif
    for (const auto& rule : policy.add)
    {
        auto value = rule.value.render(req, policy.quic_port);
        if (!valid_field(value))
        {
            return http::text("Bad Request\n", 400);
        }
        extra.push_back({rule.name, std::move(value)});
    }
    if (denied)
    {
        return denied;
    }
    // All proxy variables see the same downstream headers, regardless of directive order.
    fields edits;
    edits.reserve(policy.set.size());
    for (const auto& rule : policy.set)
    {
        auto value = rule.value.render(req, policy.quic_port);
        if (!valid_field(value))
        {
            return http::text("Bad Request\n", 400);
        }
        edits.push_back({rule.name, std::move(value)});
    }
    for (auto& edit : edits)
    {
        set_field(req, std::move(edit));
    }
    if (policy.original_uri)
    {
        auto original = original_request_uri(req);
        if (original.data() != req.target.data())
        {
            req.target = original;
        }
    }
    else if (!policy.replacement.empty())
    {
        rewrite(req, policy.prefix_size, policy.replacement);
    }
    return {};
}

bool normal_status(unsigned s)
{
    return s == 200 || s == 201 || s == 204 || s == 206 || (s >= 301 && s <= 304) || s == 307 || s == 308;
}

void append(const filters& policy, fields& extra, response& res)
{
    for (const auto& name : policy.hide)
    {
        res.headers.erase_if([&](const auto& field) { return pace::ascii::iequals(field.name, name); });
    }
    const bool normal = normal_status(res.status);
    if (normal)
    {
        policy.freshness.apply(res);
    }
    for (std::size_t i = 0; i < extra.size(); ++i)
    {
        if ((normal || policy.add[i].always) && !extra[i].value.empty())
        {
            res.headers.push_back(std::move(extra[i]));
        }
    }
}
} // namespace

bool filters::configure_relay(gateway::reverse_proxy_options& options) const
{
#ifdef PACEND_LUA
    if (access)
    {
        return false;
    }
#endif
    if (!set.empty() || original_uri || !replacement.empty() || !hide.empty() ||
        freshness.expires != expiration_policy::expiration::off)
    {
        return false;
    }
    // The native hook sees only final origin fields. "always" must also run on local errors.
    fields additions;
    for (const auto& rule : add)
    {
        const auto* value = rule.value.literal();
        if (rule.always || !value || !valid_field(*value) || pace::ascii::iequals(rule.name, "content-type") ||
            pace::ascii::iequals(rule.name, "date") || pace::ascii::iequals(rule.name, "proxy-authenticate") ||
            pace::ascii::iequals(rule.name, "proxy-authorization"))
        {
            return false;
        }
        if (!value->empty())
        {
            additions.push_back({rule.name, *value});
        }
    }
    if (!additions.empty())
    {
        options.http1_response_headers = [additions = std::move(additions)](unsigned status, fields& headers)
        {
            if (normal_status(status))
            {
                for (const auto& field : additions)
                {
                    headers.push_back(field);
                }
            }
        };
    }
    return true;
}

http::handler relay_get(http::handler direct, http::handler decorated)
{
    if (!direct || http::detail::handler_access::get(direct) == http::detail::handler_access::get(decorated))
    {
        return decorated;
    }
    // PACE calls neither native hook on its generic streaming path. Keep the original
    // wrappers for TLS, uploads, upgrades, event streams and internal dispatch.
    return select_handler(
        [direct = std::move(direct), decorated = std::move(decorated)](const request& req)
        {
            if (req.version != "HTTP/1.1" || req.method != "GET" || !req.connection || req.connection->secure ||
                req.chunked || !req.body.empty() ||
                req.header("Content-Length").find_first_not_of('0') != std::string_view::npos ||
                !req.header("Upgrade").empty() || is_internal(req))
            {
                return &decorated;
            }
            for (const auto& field : req.headers)
            {
                if (pace::ascii::iequals(field.name, "accept") &&
                    !std::ranges::search(field.value, "text/event-stream"sv, [](char a, char b)
                                         { return pace::ascii::to_lower(a) == pace::ascii::to_lower(b); })
                         .empty())
                {
                    return &decorated;
                }
            }
            return &direct;
        });
}

http::handler filters::apply(http::handler inner) &&
{
#ifdef PACEND_LUA
    const bool has_access = access.has_value();
#else
    constexpr bool has_access = false;
#endif
    const bool plain =
        !has_access && add.empty() && hide.empty() && freshness.expires == expiration_policy::expiration::off;
    if (plain && set.empty() && replacement.empty() && !original_uri)
    {
        return inner;
    }

    if (!streaming)
    {
        return [policy = std::move(*this), inner = std::move(inner)](request req) -> task<response>
        {
            fields extra;
            auto early = prepare(policy, req, extra);
            auto res = early ? std::move(*early) : co_await inner(std::move(req));
            append(policy, extra, res);
            co_return res;
        };
    }

    // Keep PACE's native proxy route when $host and the URI need no edits.
    const bool host_only =
        set.size() == 1 && pace::ascii::iequals(set.front().name, "host") && set.front().value.is_variable("host");
    const bool restore_uri = original_uri;
    const bool may_pass = plain && (set.empty() || host_only) && replacement.size() == prefix_size;
    auto prefix = may_pass ? replacement : std::string{};
    http::handler filtered = [policy = std::move(*this), inner](request req, http::body_reader& reader,
                                                                http::body_writer& writer) -> task<void>
    {
        fields extra;
        if (auto result = prepare(policy, req, extra))
        {
            append(policy, extra, *result);
            auto body = std::exchange(result->body, {});
            co_await writer.start(std::move(*result), body.size());
            if (!body.empty() && req.method != "HEAD")
            {
                co_await writer.write(body);
            }
            co_return;
        }
        const auto* stream = http::detail::select_stream(inner, req);
        if (!stream)
        {
            throw std::logic_error("expected an uncached streaming proxy");
        }
        if (extra.empty() && policy.hide.empty() && policy.freshness.expires == expiration_policy::expiration::off)
        {
            co_await (*stream)(std::move(req), reader, writer);
        }
        else
        {
            auto decorated = http::detail::body_access::with_start(writer,
                                                                   [&](response res, auto size)
                                                                   {
                                                                       append(policy, extra, res);
                                                                       return writer.start(std::move(res), size);
                                                                   });
            co_await (*stream)(std::move(req), reader, decorated);
        }
    };
    if (!may_pass)
    {
        return filtered;
    }
    return select_handler(
        [inner = std::move(inner), filtered = std::move(filtered), prefix = std::move(prefix), host_only,
         restore_uri](const request& req) -> const http::handler*
        {
            // $request_uri differs after an internal redirect, not on the initial request.
            if (restore_uri && original_request_uri(req).data() != req.target.data())
            {
                return &filtered;
            }
            if (host_only)
            {
                // PACE normalizes Host on forwarding. $host additionally removes a non-default port.
                const auto host = req.header("host");
                if (host.empty() || host.contains(':'))
                {
                    return &filtered;
                }
            }
            if (!prefix.empty())
            {
                const auto path = std::string_view(req.target).substr(0, req.target.find('?'));
                if (!path.starts_with(prefix) || path.contains('%') || path.contains("//"))
                {
                    return &filtered;
                }
            }
            return &inner;
        });
}

namespace
{
// In lexical order, all descendants of a prefix form one contiguous range. Store
// the enclosing prefix for each literal, so a lookup need only check the nearest
// predecessor of the URI and its ancestors. Exact and prefix may share a path.
class location_table
{
    std::vector<location> literals, patterns;
    std::vector<std::size_t> parent; // One-based indexes, zero means no enclosing prefix.

public:
    explicit location_table(std::vector<location> entries)
    {
        for (auto& entry : entries)
        {
            (entry.regex ? patterns : literals).push_back(std::move(entry));
        }
        std::ranges::sort(literals, [](const location& a, const location& b)
                          { return a.path == b.path ? a.exact < b.exact : a.path < b.path; });
        std::size_t prefix = 0;
        parent.reserve(literals.size());
        for (const auto& entry : literals)
        {
            while (prefix && !entry.path.starts_with(literals[prefix - 1].path))
            {
                prefix = parent[prefix - 1];
            }
            parent.push_back(prefix);
            if (!entry.exact)
            {
                prefix = parent.size();
            }
        }
    }

    const http::handler* operator()(const request& req) const
    {
        std::string scratch;
        const auto uri = request_uri(req, scratch);
        if (uri.empty())
        {
            return nullptr;
        }
        const auto after = std::ranges::upper_bound(literals, uri, {}, &location::path);
        const http::handler* fallback = nullptr;
        for (std::size_t i = after - literals.begin(); i; i = parent[i - 1])
        {
            const auto& route = literals[i - 1];
            if (route.exact ? uri == route.path : uri.starts_with(route.path))
            {
                if (route.exact || route.priority)
                {
                    return &route.handler;
                }
                fallback = &route.handler;
                break;
            }
        }
        for (const auto& route : patterns)
        {
            if (route.regex->matches(uri))
            {
                return &route.handler;
            }
        }
        return fallback;
    }
};

bool streams(const http::handler& handler)
{
    return handler && http::detail::handler_access::get(handler)->streams();
}
} // namespace

http::handler locations(std::vector<location> entries)
{
    const bool streaming = std::ranges::any_of(entries, streams, &location::handler);
    if (entries.size() == 1 && !entries[0].exact && !entries[0].regex && entries[0].path == "/")
    {
        // All valid URIs select this handler. Keep the same validation as the full table.
        return select_handler(
            [only = std::move(entries[0].handler)](const request& req) -> const http::handler*
            {
                std::string scratch;
                return request_uri(req, scratch).empty() ? nullptr : &only;
            },
            streaming);
    }
    return select_handler(location_table(std::move(entries)), streaming);
}

http::handler listeners(std::map<std::uint16_t, http::handler> ports, std::uint16_t quic_port)
{
    if (ports.size() == 1)
    {
        return std::move(ports.begin()->second);
    }
    const bool streaming = std::ranges::any_of(ports, [](const auto& entry) { return streams(entry.second); });
    return select_handler(
        [ports = std::move(ports), quic_port](const request& req) -> const http::handler*
        {
            // A client-supplied Host port must never select a different listener.
            const auto port = req.version == "HTTP/3"                   ? quic_port
                              : req.connection && req.connection->local ? req.connection->local->port
                                                                        : 0;
            auto it = ports.find(port);
            return it == ports.end() ? nullptr : &it->second;
        },
        streaming);
}
} // namespace pacend
