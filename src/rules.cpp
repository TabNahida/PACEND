#include "rules.hpp"

#include <algorithm>
#include <arpa/inet.h>
#include <charconv>
#include <sys/socket.h>

namespace pacend
{
namespace
{
unsigned integer(const directive& d, std::string_view raw, unsigned min, unsigned max)
{
    unsigned n{};
    auto [ptr, ec] = std::from_chars(raw.data(), raw.data() + raw.size(), n);
    if (ec != std::errc{} || ptr != raw.data() + raw.size() || n < min || n > max)
    {
        fail(d, "invalid number " + std::string(raw));
    }
    return n;
}
} // namespace

access_rule::access_rule(const directive& d) : permit(d.name == "allow")
{
    auto name = d.args.at(0);
    if (name == "all")
    {
        return;
    }
    auto slash = name.find('/');
    family = name.contains(':') ? AF_INET6 : AF_INET;
    unsigned width = family == AF_INET ? 32u : 128u;
    bits = slash == name.npos ? width : integer(d, name.substr(slash + 1), 0, width);
    if (inet_pton(family, name.substr(0, slash).c_str(), address.data()) != 1)
    {
        fail(d, "invalid network " + name);
    }
}

bool access_rule::matches(std::string_view peer) const
{
    if (!family)
    {
        return true;
    }
    std::array<unsigned char, 16> ip{};
    if (inet_pton(family, std::string(peer).c_str(), ip.data()) != 1)
    {
        return false;
    }
    for (unsigned i = 0; i < bits; i += 8)
    {
        auto shift = 8 - std::min(bits - i, 8u);
        if ((ip[i / 8] >> shift) != (address[i / 8] >> shift))
        {
            return false;
        }
    }
    return true;
}

rewrite_rule::condition::condition(const directive& d, const variables& vars)
{
    auto words = d.args;
    if (words.empty() || !words.front().starts_with('(') || !words.back().ends_with(')'))
    {
        fail(d, "expected if (condition)");
    }
    words.front().erase(0, 1);
    if (words.back().empty())
    {
        fail(d, "missing condition");
    }
    words.back().pop_back();
    if (words.back().empty())
    {
        words.pop_back();
    }
    if (!words.empty() && words.front().empty())
    {
        words.erase(words.begin());
    }
    if ((words.size() != 3 && words.size() != 1) || !words[0].starts_with('$'))
    {
        fail(d, "expected a variable or comparison");
    }
    subject = expression(d, words.front(), vars);
    if (words.size() == 1)
    {
        return;
    }
    const auto& op = words[1];
    negate = op.starts_with('!');
    if (op == "=" || op == "!=")
    {
        compare = expression(d, words[2], vars);
    }
    else if (op == "~" || op == "~*" || op == "!~" || op == "!~*")
    {
        regex.emplace(d, words[2], op.ends_with('*'));
    }
    else
    {
        fail(d, "unsupported if comparison");
    }
    // Distinguish a comparison with "" from the bare-variable truth test.
    comparison = true;
}

bool rewrite_rule::condition::test(const http::request& req, std::uint16_t port, std::string& storage,
                                   captures& groups) const
{
    storage = subject.render(req, port);
    bool ok = regex        ? regex->matches(storage, &groups)
              : comparison ? storage == compare.render(req, port)
                           : !storage.empty() && storage != "0";
    return ok != negate;
}

rewrite_rule::rewrite_rule(const directive& outer, const variables& vars, const compatibility& compat)
{
    if (outer.name == "if")
    {
        if (!outer.block || outer.children.size() != 1)
        {
            fail(outer, "if requires one return or rewrite");
        }
        guard.emplace(outer, vars);
    }
    const auto& d = guard ? outer.children.front() : outer;
    if (d.block)
    {
        fail(d, "unexpected block");
    }
    if (d.name == "return" && (d.args.size() == 1 || d.args.size() == 2))
    {
        if (d.args.size() == 1 && (d.args[0].starts_with("http://") || d.args[0].starts_with("https://") ||
                                   d.args[0].starts_with("$scheme://")))
        {
            status = 302;
            result = expression(d, d.args[0], vars);
            return;
        }
        status = integer(d, d.args[0], 200, 599);
        if (status == 444)
        {
            compat.difference(d, compat_level::behavior, "444 sends an HTTP response instead of closing silently");
        }
        if (d.args.size() > 1)
        {
            result = expression(d, d.args[1], vars);
        }
        return;
    }
    if (d.name != "rewrite" || d.args.size() < 2 || d.args.size() > 3)
    {
        fail(d, "expected return or rewrite");
    }
    match.emplace(d, d.args[0]);
    result = expression(d, d.args[1], vars);
    if (d.args.size() == 3)
    {
        auto flag = d.args[2];
        if (flag == "permanent")
        {
            status = 301;
        }
        else if (flag == "redirect")
        {
            status = 302;
        }
        else if (flag == "break")
        {
            stop = true;
        }
        else if (flag != "last")
        {
            fail(d, "unexpected rewrite flag");
        }
    }
    if (!status &&
        (d.args[1].starts_with("http://") || d.args[1].starts_with("https://") || d.args[1].starts_with("$scheme://")))
    {
        status = 302;
    }
}

http::handler request_rules::apply(http::handler next, std::shared_ptr<file_redirects> redirects, std::string type,
                                   std::uint16_t port) &&
{
    if (access.empty() && rewrites.empty() && !internal)
    {
        return next;
    }
    return [rules = std::move(*this), next = std::move(next), redirects = std::move(redirects), type = std::move(type),
            port](http::request req) -> pace::task<http::response>
    {
        if (rules.internal && !is_internal(req))
        {
            co_return http::text("Not Found\n", 404);
        }
        for (const auto& rule : rules.rewrites)
        {
            std::string scratch, subject;
            captures groups{};
            if (rule.guard && !rule.guard->test(req, port, subject, groups))
            {
                continue;
            }
            if (rule.match && !rule.match->matches(request_uri(req, scratch), &groups))
            {
                continue;
            }
            auto value =
                rule.result.render(req, port, (rule.match || (rule.guard && rule.guard->regex)) ? &groups : nullptr);
            if (rule.match)
            {
                auto query = req.target.find('?');
                if (value.ends_with('?'))
                {
                    value.pop_back();
                }
                else if (query != req.target.npos && query + 1 < req.target.size())
                {
                    value += value.contains('?') ? '&' : '?';
                    value += std::string_view(req.target).substr(query + 1);
                }
            }
            if (rule.status)
            {
                auto status = rule.status;
                if (status == 204 || status == 304)
                {
                    co_return http::response{.status = status, .content_type = ""};
                }
                if ((status == 301 || status == 302 || status == 303 || status == 307 || status == 308) &&
                    !value.empty())
                {
                    if (std::ranges::any_of(value, [](unsigned char c) { return c < 32 || c == 127; }))
                    {
                        co_return http::text("Bad Request\n", 400);
                    }
                    co_return http::response{
                        .status = status, .content_type = "", .headers = {{"Location", std::move(value)}}};
                }
                co_return http::response{.status = status, .body = std::move(value), .content_type = type};
            }
            if (!value.starts_with('/'))
            {
                co_return http::text("Invalid rewrite target\n", 500);
            }
            if (!rule.stop)
            {
                co_return co_await internal_redirect(redirects, std::move(req), std::move(value));
            }
            rewrite_target(req, std::move(value));
            if (request_uri(req, scratch).empty())
            {
                co_return http::text("Bad Request\n", 400);
            }
            break;
        }
        if (!rules.access.empty())
        {
            if (!req.connection || !req.connection->peer)
            {
                co_return http::text("Forbidden\n", 403);
            }
            for (const auto& acl : rules.access)
            {
                if (!acl.matches(req.connection->peer->address))
                {
                    continue;
                }
                if (!acl.permit)
                {
                    co_return http::text("Forbidden\n", 403);
                }
                break;
            }
        }
        co_return co_await next(std::move(req));
    };
}
} // namespace pacend
