#include "variables.hpp"
#include "files.hpp"
#include <algorithm>
#include <cctype>

namespace pacend
{
using namespace std::literals;
using http::request;
namespace
{
std::string_view args(const request& req)
{
    auto pos = req.target.find('?');
    return pos == std::string::npos ? ""sv : std::string_view(req.target).substr(pos + 1);
}

std::string_view arg(const request& req, std::string_view key)
{
    auto rest = args(req);
    while (!rest.empty())
    {
        const auto i = rest.find('&');
        const auto item = rest.substr(0, i);
        if (item.size() > key.size() && item[key.size()] == '=' &&
            pace::ascii::iequals(item.substr(0, key.size()), key))
        {
            return item.substr(key.size() + 1);
        }
        if (i == rest.npos)
        {
            break;
        }
        rest.remove_prefix(i + 1);
    }
    return {};
}

std::string host(std::string_view authority)
{
    const auto end = authority.starts_with('[') ? authority.find(']') + 1 : authority.find(':');
    auto name = authority.substr(0, end);
    if (name.ends_with('.'))
    {
        name.remove_suffix(1);
    }
    return pace::ascii::to_lower(std::string(name));
}

std::string name_of(const directive& d)
{
    auto name = d.args[d.name == "map" ? 1 : 0];
    if (name.size() <= 1 || !name.starts_with('$') ||
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_", 1) != name.npos)
    {
        fail(d, "expected a variable name");
    }
    return name.substr(1);
}
} // namespace
struct mapping
{
    expression source;
    std::optional<expression> fallback;
    std::map<std::string, expression, std::less<>> exact;
    std::vector<std::pair<std::string, expression>> suffix, prefix;
    std::vector<std::pair<pattern, expression>> regex;
    bool hostnames = false;

    explicit mapping(const directive& d, const variables& vars)
    {
        if (d.name == "set")
        {
            fallback.emplace(d, d.args[1], vars);
            return;
        }
        source = expression(d, d.args[0], vars);
        for (const auto& line : d.children)
        {
            if (line.name == "hostnames" && line.args.empty() && !line.block)
            {
                hostnames = true;
                continue;
            }
            if (line.name == "volatile" && line.args.empty() && !line.block)
            {
                continue; // Always evaluated on demand.
            }
            if (line.block || line.args.size() != 1)
            {
                fail(line, "expected a map key and value");
            }
            expression value(line, line.args[0], vars);
            std::string key = line.name;
            if (key == "default")
            {
                if (fallback)
                {
                    fail(line, "duplicate map default");
                }
                fallback = std::move(value);
            }
            else if (key.starts_with('~'))
            {
                bool icase = key.starts_with("~*");
                regex.emplace_back(pattern(line, key.substr(icase ? 2 : 1), icase), std::move(value));
            }
            else
            {
                if (key.starts_with('\\'))
                {
                    key.erase(0, 1);
                }
                key = pace::ascii::to_lower(key);
                if (hostnames && (key.starts_with("*.") || key.starts_with('.')))
                {
                    if (key.starts_with('.'))
                    {
                        exact.emplace(key.substr(1), value);
                    }
                    suffix.emplace_back(key.substr(key.find('.')), std::move(value));
                }
                else if (hostnames && key.ends_with(".*"))
                {
                    prefix.emplace_back(key.substr(0, key.size() - 1), std::move(value));
                }
                else if (!exact.emplace(key, std::move(value)).second)
                {
                    fail(line, "duplicate map key");
                }
            }
        }
        auto longest = [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); };
        std::ranges::stable_sort(suffix, longest);
        std::ranges::stable_sort(prefix, longest);
    }

    std::string render(const request& req, std::uint16_t port) const
    {
        if (!exact.empty() || !prefix.empty() || !suffix.empty() || !regex.empty())
        {
            auto raw = source.render(req, port);
            if (hostnames && raw.ends_with('.'))
            {
                raw.pop_back();
            }
            auto key = pace::ascii::to_lower(raw);
            if (auto it = exact.find(key); it != exact.end())
            {
                return it->second.render(req, port);
            }
            for (const auto& [s, value] : suffix)
            {
                if (key.size() > s.size() && key.ends_with(s))
                {
                    return value.render(req, port);
                }
            }
            for (const auto& [s, value] : prefix)
            {
                if (key.starts_with(s))
                {
                    return value.render(req, port);
                }
            }
            captures groups;
            for (const auto& [re, value] : regex)
            {
                if (re.matches(raw, &groups))
                {
                    return value.render(req, port, &groups);
                }
            }
        }
        return fallback ? fallback->render(req, port) : std::string{};
    }
};

void variables::maps(const std::vector<const directive*>& nodes)
{
    for (const auto* d : nodes)
    {
        if (!definitions.try_emplace(name_of(*d), d).second)
        {
            fail(*d, "duplicate map variable");
        }
    }
    for (const auto& [name, _] : definitions)
    {
        find(name);
    }
}

void variables::set(const directive& d)
{
    auto name = name_of(d);
    definitions.insert_or_assign(std::move(name), definition{&d, std::make_shared<mapping>(d, *this)});
}

std::shared_ptr<const mapping> variables::find(std::string_view name) const
{
    auto it = definitions.find(name);
    if (it == definitions.end())
    {
        return {};
    }
    const auto& def = it->second;
    if (def.compiling)
    {
        fail(*def.source, "recursive map variable $" + std::string(name));
    }
    if (!def.value)
    {
        def.compiling = true;
        def.value = std::make_shared<mapping>(*def.source, *this);
        def.compiling = false;
    }
    return def.value;
}

expression::expression(const directive& d, std::string_view source, const variables& vars)
{
    while (!source.empty())
    {
        auto dollar = source.find('$');
        if (dollar)
        {
            parts.push_back({std::string(source.substr(0, dollar)), false});
        }
        if (dollar == source.npos)
        {
            break;
        }
        source.remove_prefix(dollar + 1);
        bool braced = source.starts_with('{');
        if (braced)
        {
            source.remove_prefix(1);
        }
        std::size_t n = 0;
        while (n < source.size() && (std::isalnum(static_cast<unsigned char>(source[n])) || source[n] == '_'))
        {
            ++n;
        }
        if (!braced && n && source[0] >= '1' && source[0] <= '9')
        {
            n = 1;
        }
        std::string name(source.substr(0, n));
        source.remove_prefix(n);
        if (braced)
        {
            if (!source.starts_with('}'))
            {
                fail(d, "missing '}' in variable");
            }
            source.remove_prefix(1);
        }
        if (n == 1 && name[0] >= '1' && name[0] <= '9')
        {
            location = vars.location;
        }
        else if (auto lookup = vars.find(name))
        {
            parts.push_back({std::move(name), true, std::move(lookup)});
            continue;
        }
        else if (name.starts_with("http_") && n > 5)
        {
            std::replace(name.begin() + 5, name.end(), '_', '-');
        }
        else if (!(name.starts_with("arg_") && n > 4) && name != "request_uri" && name != "uri" &&
                 name != "request_method" && name != "args" && name != "query_string" && name != "is_args" &&
                 name != "host" && name != "remote_addr" && name != "scheme" && name != "server_port" &&
                 name != "server_protocol" && name != "remote_port" && name != "server_addr" && name != "https" &&
                 name != "request" && name != "content_type" && name != "content_length")
        {
            fail(d, "unknown variable $" + name);
        }
        parts.push_back({std::move(name), true});
    }
}

std::string expression::render(const request& req, std::uint16_t quic_port, const captures* groups) const
{
    std::string result, scratch;
    std::string location_path;
    captures local;
    if (location && !groups && location->matches(request_uri(req, location_path), &local))
    {
        groups = &local;
    }
    for (const auto& [key, variable, lookup] : parts)
    {
        if (!variable)
        {
            result += key;
        }
        else if (lookup)
        {
            result += lookup->render(req, quic_port);
        }
        else if (key.size() == 1 && groups)
        {
            result += (*groups)[key.front() - '0'];
        }
        else if (key == "https")
        {
            result += req.connection && req.connection->secure ? "on" : "";
        }
        else if (key == "request")
        {
            result += req.method + " " + req.target + " " + req.version;
        }
        else if (key == "remote_port" && req.connection && req.connection->peer)
        {
            result += std::to_string(req.connection->peer->port);
        }
        else if (key == "server_addr" && req.connection && req.connection->local)
        {
            result += req.connection->local->address;
        }
        else if (key == "content_type")
        {
            result += req.header("content-type");
        }
        else if (key == "content_length")
        {
            result += req.header("content-length");
        }
        else if (key == "uri")
        {
            result += request_uri(req, scratch);
        }
        else if (key == "request_uri")
        {
            result += original_request_uri(req);
        }
        else if (key == "request_method")
        {
            result += req.method;
        }
        else if (key == "args" || key == "query_string")
        {
            result += args(req);
        }
        else if (key == "is_args")
        {
            result += args(req).empty() ? "" : "?";
        }
        else if (key == "host")
        {
            result += host(req.header("host"));
        }
        else if (key == "scheme")
        {
            result += req.connection && req.connection->secure ? "https" : "http";
        }
        else if (key == "server_protocol")
        {
            result += req.version;
        }
        else if (key == "remote_addr" && req.connection && req.connection->peer)
        {
            result += req.connection->peer->address;
        }
        else if (key == "server_port" && req.version == "HTTP/3")
        {
            result += std::to_string(quic_port);
        }
        else if (key == "server_port" && req.connection && req.connection->local)
        {
            result += std::to_string(req.connection->local->port);
        }
        else if (key.starts_with("arg_"))
        {
            result += arg(req, std::string_view(key).substr(4));
        }
        else if (key.starts_with("http_"))
        {
            result += req.header(std::string_view(key).substr(5));
        }
    }
    return result;
}

} // namespace pacend
