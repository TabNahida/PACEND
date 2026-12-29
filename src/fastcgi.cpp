#include "fastcgi.hpp"

#include <pace/runtime/operation.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <fcntl.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace pacend
{
namespace
{
using namespace std::literals;
using pace::deadline;
using pace::task;
using pace::with_deadline;
constexpr std::size_t max_bytes = 8 * 1024 * 1024;
constexpr std::size_t max_params = 65535;

unsigned integer(std::string_view value)
{
    unsigned number{};
    const auto [p, ec] = std::from_chars(value.data(), value.data() + value.size(), number);
    return ec == std::errc{} && p == value.end() ? number : 0;
}

// Resolve once at configuration time. Request workers perform only nonblocking I/O.
pace::tcp::endpoint endpoint(const directive& d)
{
    std::string_view address = d.args[0];
    const auto split = address.rfind(':');
    if (split == address.npos || !split)
    {
        fail(d, "fastcgi_pass needs host:port");
    }
    auto name = address.substr(0, split);
    if (name.starts_with('[') && name.ends_with(']'))
    {
        name = name.substr(1, name.size() - 2);
    }
    else if (name.contains(':'))
    {
        fail(d, "bracket the IPv6 host");
    }
    auto port = integer(address.substr(split + 1));
    if (name.empty() || !port || port > 65535 || name.find_first_of("$#/?@") != name.npos)
    {
        fail(d, "invalid FastCGI endpoint");
    }
    addrinfo hints{}, *list = nullptr;
    hints.ai_socktype = SOCK_STREAM;
    if (auto error = getaddrinfo(std::string(name).c_str(), nullptr, &hints, &list))
    {
        fail(d, gai_strerror(error));
    }
    std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> owned(list, freeaddrinfo);
    char ip[NI_MAXHOST];
    if (!list || getnameinfo(list->ai_addr, list->ai_addrlen, ip, sizeof(ip), nullptr, 0, NI_NUMERICHOST))
    {
        fail(d, "cannot resolve FastCGI endpoint");
    }
    return {ip, static_cast<std::uint16_t>(port)};
}

// PACE's TCP stream owns Internet sockets only. Use the same cancellable reactor for UNIX sockets.
class local_stream
{
    pace::io_context& io = pace::this_context();
    int fd = -1;

    [[noreturn]] static void error(int code = errno)
    {
        throw std::system_error(code, std::generic_category());
    }

public:
    local_stream() = default;
    local_stream(const local_stream&) = delete;
    local_stream& operator=(const local_stream&) = delete;
    ~local_stream()
    {
        if (fd >= 0)
        {
            io.release_socket(fd);
            ::close(fd);
        }
    }
    task<void> connect(const std::string& path)
    {
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        std::ranges::copy(path, address.sun_path);
        fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0 || fcntl(fd, F_SETFD, FD_CLOEXEC) < 0 || fcntl(fd, F_SETFL, O_NONBLOCK) < 0)
        {
            error();
        }
        if (::connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0)
        {
            if (errno != EINPROGRESS)
            {
                error();
            }
            co_await io.wait_writable(fd);
            int status{};
            socklen_t size = sizeof(status);
            if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &status, &size))
            {
                error();
            }
            if (status)
            {
                error(status);
            }
        }
    }

    task<void> read_exact(std::span<std::byte> data)
    {
        while (!data.empty())
        {
            auto n = ::recv(fd, data.data(), data.size(), 0);
            if (n > 0)
            {
                data = data.subspan(n);
            }
            else if (n == 0)
            {
                error(ECONNRESET);
            }
            else if (errno == EAGAIN || errno == EWOULDBLOCK)
            {
                co_await io.wait_readable(fd);
            }
            else if (errno != EINTR)
            {
                error();
            }
        }
    }
    task<void> write_all(std::span<const std::byte> data)
    {
        while (!data.empty())
        {
            auto n = ::send(fd, data.data(), data.size(), MSG_NOSIGNAL);
            if (n > 0)
            {
                data = data.subspan(n);
            }
            else if (n == 0)
            {
                error(EPIPE);
            }
            else if (errno == EAGAIN || errno == EWOULDBLOCK)
            {
                co_await io.wait_writable(fd);
            }
            else if (errno != EINTR)
            {
                error();
            }
        }
    }
};

struct parameter
{
    std::string key;
    bool skip_empty;
    std::vector<expression> values;
    std::vector<std::string> special;

    parameter(const directive& d, const variables& vars) : key(d.args[0]), skip_empty(d.args.size() == 3)
    {
        std::string_view value = d.args[1];
        std::size_t start = 0;
        for (auto pos = value.find('$'); pos != value.npos; pos = value.find('$', pos))
        {
            auto dollar = pos++;
            bool braced = pos < value.size() && value[pos] == '{';
            if (braced)
            {
                ++pos;
            }
            auto from = pos;
            while (pos < value.size() && (std::isalnum(static_cast<unsigned char>(value[pos])) || value[pos] == '_'))
            {
                ++pos;
            }
            auto name = value.substr(from, pos - from);
            if (braced && (pos == value.size() || value[pos++] != '}'))
            {
                fail(d, "invalid variable");
            }
            if (name != "document_root" && name != "fastcgi_script_name" && name != "nginx_version" &&
                name != "document_uri" && name != "request_filename" && name != "server_name" &&
                name != "content_length")
            {
                continue;
            }
            values.emplace_back(d, value.substr(start, dollar - start), vars);
            special.emplace_back(name);
            start = pos;
        }
        values.emplace_back(d, value.substr(start), vars);
    }
};

void encode_param(std::string& out, std::string_view key, std::string_view value)
{
    const auto overhead = (key.size() < 128 ? 1u : 4u) + (value.size() < 128 ? 1u : 4u);
    if (out.size() + key.size() + value.size() + overhead > max_params)
    {
        throw std::length_error("FastCGI parameters");
    }
    auto length = [&](std::size_t n)
    {
        if (n >= 128)
        {
            out.push_back(char(0x80));
            out.push_back(0);
            out.push_back(char(n >> 8));
        }
        out.push_back(char(n));
    };
    length(key.size());
    length(value.size());
    out.append(key).append(value);
}

enum record : unsigned char
{
    begin_request = 1,
    end_request = 3,
    params = 4,
    input = 5,
    output = 6,
    errors = 7
};

void frame(std::string& out, record type, std::string_view payload = {})
{
    // A connection serves one responder request with ID 1.
    const char header[] = {1, char(type), 0, 1, char(payload.size() >> 8), char(payload.size()), 0, 0};
    out.append(header, sizeof(header)).append(payload);
}

struct responder
{
    fastcgi_settings options;
    std::vector<parameter> parameters;
    std::string root, local;
    std::uint16_t port;
    pace::tcp::endpoint peer;

    std::string pack(const http::request& req) const
    {
        std::string scratch, env;
        auto uri = request_uri(req, scratch);
        if (uri.empty())
        {
            throw std::invalid_argument("invalid request path");
        }
        for (const auto& param : parameters)
        {
            std::string value;
            for (std::size_t i = 0; i < param.special.size(); ++i)
            {
                value += param.values[i].render(req, port);
                const auto& name = param.special[i];
                if (name == "document_root")
                {
                    value += root;
                }
                else if (name == "document_uri")
                {
                    value += uri;
                }
                else if (name == "request_filename")
                {
                    value.append(root).append(uri);
                }
                else if (name == "server_name")
                {
                    value += options.server_name;
                }
                else if (name == "nginx_version")
                {
                    value += PACEND_VERSION;
                }
                else if (name == "content_length")
                {
                    if (options.body && (!req.body.empty() || req.chunked || !req.header("content-length").empty()))
                    {
                        value += std::to_string(req.body.size());
                    }
                }
                else
                {
                    value += uri;
                    if (uri.ends_with('/'))
                    {
                        value += options.index;
                    }
                }
            }
            value += param.values.back().render(req, port);
            if (!value.empty() || !param.skip_empty)
            {
                encode_param(env, param.key, value);
            }
        }
        if (options.headers)
        {
            std::map<std::string, std::string> fields;
            for (auto& field : req.headers)
            {
                if (field.name.contains('_'))
                {
                    continue;
                }
                std::string key = "HTTP_";
                for (unsigned char c : field.name)
                {
                    key += c == '-' ? '_' : char(std::toupper(c));
                }
                if (key == "HTTP_PROXY" || key == "HTTP_CONNECTION" || key == "HTTP_TRANSFER_ENCODING" ||
                    key == "HTTP_CONTENT_LENGTH" || key == "HTTP_CONTENT_TYPE" ||
                    std::ranges::any_of(parameters, [&](const auto& p) { return p.key == key; }))
                {
                    continue;
                }
                auto& dest = fields[key];
                if (!dest.empty())
                {
                    dest += key == "HTTP_COOKIE" ? "; " : ", ";
                }
                dest += field.value;
            }
            for (auto& [key, value] : fields)
            {
                encode_param(env, key, value);
            }
        }
        std::string data;
        const auto bytes = options.body ? req.body.size() : 0;
        data.reserve(40 + env.size() + bytes + 8 * ((bytes + 65534) / 65535));
        frame(data, begin_request, "\0\1\0\0\0\0\0\0"sv);
        if (!env.empty())
        {
            frame(data, params, env);
        }
        frame(data, params);
        if (options.body)
        {
            std::string_view body = req.body;
            while (!body.empty())
            {
                auto block = body.substr(0, 65535);
                frame(data, input, block);
                body.remove_prefix(block.size());
            }
        }
        frame(data, input);
        return data;
    }
};

[[noreturn]] void malformed()
{
    throw http::protocol_error("invalid FastCGI response");
}

http::response parse_response(std::string data, bool head)
{
    http::response result{.content_type = ""};
    std::optional<unsigned> length;
    bool status = false, content_type = false;
    std::string_view rest = data;
    for (unsigned count = 0;; ++count)
    {
        const auto end = rest.find('\n');
        if (end == rest.npos || count > 128 || data.size() - rest.size() + end >= 65536)
        {
            malformed();
        }
        auto line = rest.substr(0, end);
        rest.remove_prefix(end + 1);
        if (line.ends_with('\r'))
        {
            line.remove_suffix(1);
        }
        if (line.empty())
        {
            break;
        }
        auto colon = line.find(':');
        auto name = line.substr(0, colon);
        if (colon == line.npos || name.empty() ||
            name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789!#$%&'*+-.^_`|~") !=
                name.npos)
        {
            malformed();
        }
        auto key = pace::ascii::to_lower(std::string(name));
        auto value = line.substr(colon + 1);
        if (std::ranges::any_of(value, [](unsigned char c) { return (c < 32 && c != '\t') || c == 127; }))
        {
            malformed();
        }
        while (value.starts_with(' ') || value.starts_with('\t'))
        {
            value.remove_prefix(1);
        }
        while (value.ends_with(' ') || value.ends_with('\t'))
        {
            value.remove_suffix(1);
        }
        if (key == "status")
        {
            auto code = integer(value.substr(0, 3));
            if (status || code < 200 || code > 599 || (value.size() > 3 && value[3] != ' '))
            {
                malformed();
            }
            status = true;
            result.status = code;
        }
        else if (key == "content-length")
        {
            if (length || (!integer(value) && value != "0"))
            {
                malformed();
            }
            length = integer(value);
        }
        else if (key == "content-type")
        {
            if (content_type)
            {
                malformed();
            }
            content_type = true;
            result.content_type = value;
        }
        else if (key == "connection" || key == "transfer-encoding" || key == "trailer" || key == "upgrade" ||
                 key == "keep-alive" || key == "proxy-connection" || key == "te" || key.starts_with("x-accel-"))
        {
            malformed();
        }
        else
        {
            result.headers.push_back({std::string(name), std::string(value)});
        }
    }
    if (!status && !result.header("location").empty())
    {
        result.status = 302;
    }
    if (head || result.status == 304)
    {
        result.representation_length = length.value_or(rest.size());
    }
    else if (length && *length != rest.size())
    {
        malformed();
    }
    if ((result.status == 204 || result.status == 304) && !rest.empty())
    {
        malformed();
    }
    if (!head)
    {
        data.erase(0, data.size() - rest.size());
        result.body = std::move(data);
    }
    return result;
}

template <class Stream> task<http::response> receive(Stream& stream, bool head)
{
    std::string data, content;
    std::size_t remaining = max_bytes;
    bool finished = false;
    while (true)
    {
        std::array<unsigned char, 8> header{};
        co_await stream.read_exact(std::as_writable_bytes(std::span(header)));
        if (header[0] != 1 || header[2] != 0 || header[3] != 1)
        {
            malformed();
        }
        const auto type = header[1];
        const std::size_t length = header[4] * 256 + header[5];
        const auto size = length + header[6];
        if (size + header.size() > remaining)
        {
            malformed();
        }
        remaining -= size + header.size();
        content.resize(size);
        if (size)
        {
            co_await stream.read_exact(pace::as_writable_bytes(content));
        }
        if (type == end_request)
        {
            if (length != 8 || content[4] != 0)
            {
                malformed();
            }
            co_return parse_response(std::move(data), head);
        }
        if (type == errors)
        {
            continue; // Never forward upstream diagnostics to the client.
        }
        if (type != output || finished)
        {
            malformed();
        }
        if (!length)
        {
            finished = true;
        }
        data.append(content, 0, length);
    }
}

template <class Stream>
task<http::response> exchange(Stream& stream, const fastcgi_settings& settings, const std::string& wire, bool head)
{
    co_await with_deadline(deadline::after(settings.send_timeout), stream.write_all(pace::as_bytes(wire)));
    co_return co_await with_deadline(deadline::after(settings.read_timeout), receive(stream, head));
}
} // namespace

void fastcgi_settings::read(const directive& d)
{
    if (d.block || d.args.empty() || (d.name != "fastcgi_param" && d.args.size() != 1))
    {
        fail(d, "invalid FastCGI settings");
    }
    const auto& value = d.args[0];
    if (d.name == "fastcgi_param")
    {
        if (d.args.size() < 2 || d.args.size() > 3 || (d.args.size() == 3 && d.args[2] != "if_not_empty") ||
            value.empty() ||
            value.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") != value.npos)
        {
            fail(d, "expected fastcgi_param NAME value [if_not_empty]");
        }
        params.push_back(d);
    }
    else if (d.name == "fastcgi_index")
    {
        if (value.empty() || value == "." || value == ".." || value.find_first_of("/$\\") != value.npos)
        {
            fail(d, "expected a literal fastcgi_index filename");
        }
        index = value;
    }
    else if (d.name == "fastcgi_read_timeout")
    {
        read_timeout = timeout_value(d);
    }
    else if (d.name == "fastcgi_send_timeout")
    {
        send_timeout = timeout_value(d);
    }
    else if (d.name == "fastcgi_connect_timeout")
    {
        connect_timeout = timeout_value(d);
    }
    else if (d.name == "fastcgi_pass_request_headers" || d.name == "fastcgi_pass_request_body")
    {
        if (value != "on" && value != "off")
        {
            fail(d, "expected on or off");
        }
        (d.name == "fastcgi_pass_request_headers" ? headers : body) = value == "on";
    }
    else
    {
        fail(d, "unsupported FastCGI setting");
    }
}

http::handler fastcgi(const directive& pass, const fastcgi_settings& settings, const std::filesystem::path& root,
                      const variables& vars, std::uint16_t quic_port)
{
    responder target;
    target.options = settings;
    target.options.params.clear();
    for (const auto& param : settings.params)
    {
        target.parameters.emplace_back(param, vars);
    }
    target.root = root.string();
    while (target.root.ends_with('/'))
    {
        target.root.pop_back();
    }
    target.port = quic_port;
    if (pass.args[0].starts_with("unix:"))
    {
        target.local = pass.args[0].substr(5);
        if (!target.local.starts_with('/') || target.local.contains('$') ||
            target.local.size() >= sizeof(sockaddr_un::sun_path))
        {
            fail(pass, "invalid FastCGI UNIX socket path");
        }
    }
    else
    {
        target.peer = endpoint(pass);
    }
    return [target = std::move(target)](http::request req) -> task<http::response>
    {
        if (target.options.body && req.body.size() > max_bytes)
        {
            co_return http::text("Payload Too Large\n", 413);
        }
        try
        {
            auto wire = target.pack(req);
            const auto connect_until = deadline::after(target.options.connect_timeout);
            if (!target.local.empty())
            {
                local_stream stream;
                co_await with_deadline(connect_until, stream.connect(target.local));
                co_return co_await exchange(stream, target.options, wire, req.method == "HEAD");
            }
            pace::tcp::stream stream(pace::this_context());
            co_await with_deadline(connect_until, stream.connect(target.peer));
            co_return co_await exchange(stream, target.options, wire, req.method == "HEAD");
        }
        catch (const std::length_error&)
        {
            co_return http::text("Request Header Fields Too Large\n", 431);
        }
        catch (const std::invalid_argument&)
        {
            co_return http::text("Bad Request\n", 400);
        }
        catch (const std::system_error& error)
        {
            if (error.code() == std::errc::operation_canceled)
            {
                throw;
            }
            if (error.code() == std::errc::timed_out)
            {
                co_return http::text("Gateway Timeout\n", 504);
            }
            co_return http::text("Bad Gateway\n", 502);
        }
    };
}
} // namespace pacend
