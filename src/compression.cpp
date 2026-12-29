#include "rules.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <zlib.h>

namespace pacend
{
namespace
{
std::string_view trim(std::string_view s)
{
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t'))
    {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t'))
    {
        s.remove_suffix(1);
    }
    return s;
}

bool accepts_gzip(std::string_view value)
{
    while (!value.empty())
    {
        auto item = trim(value.substr(0, value.find(',')));
        auto pos = item.find(';');
        if (pace::ascii::iequals(trim(item.substr(0, pos)), "gzip"))
        {
            if (pos == item.npos)
            {
                return true;
            }
            auto q = trim(item.substr(pos + 1));
            if (!q.starts_with("q="))
            {
                return false;
            }
            q.remove_prefix(2);
            if (q.empty() || (q[0] != '1' && q[0] != '0'))
            {
                return false;
            }
            if (q.size() == 1)
            {
                return q[0] == '1';
            }
            if (q[1] != '.' || q.size() > 5 || q.find_first_not_of("0123456789", 2) != q.npos)
            {
                return false;
            }
            return (q[0] == '1') == (q.find_first_not_of('0', 2) == q.npos);
        }
        auto comma = value.find(',');
        if (comma == value.npos)
        {
            break;
        }
        value.remove_prefix(comma + 1);
    }
    return false;
}

void compress_body(http::response& res, int level)
{
    if (res.body.size() > std::numeric_limits<uInt>::max() / 2)
    {
        return;
    }
    z_stream stream{};
    if (deflateInit2(&stream, level, Z_DEFLATED, MAX_WBITS + 16, 8, Z_DEFAULT_STRATEGY) != Z_OK)
    {
        return;
    }
    struct cleanup
    {
        z_stream* z;
        ~cleanup()
        {
            deflateEnd(z);
        }
    } end{&stream};
    std::string encoded(deflateBound(&stream, res.body.size()), '\0');
    stream.next_in = reinterpret_cast<Bytef*>(res.body.data());
    stream.avail_in = static_cast<uInt>(res.body.size());
    stream.next_out = reinterpret_cast<Bytef*>(encoded.data());
    stream.avail_out = static_cast<uInt>(encoded.size());
    if (deflate(&stream, Z_FINISH) != Z_STREAM_END)
    {
        return;
    }
    encoded.resize(stream.total_out);
    res.body = std::move(encoded);
    res.representation_length.reset();
    res.headers.erase_if(
        [](const auto& field)
        { return pace::ascii::iequals(field.name, "accept-ranges") || pace::ascii::iequals(field.name, "etag"); });
    res.headers.push_back({"Content-Encoding", "gzip"});
}
} // namespace

http::handler compression::apply(http::handler next) const
{
    if (!enabled)
    {
        return next;
    }
    return [options = *this, next = std::move(next)](http::request req) -> pace::task<http::response>
    {
        const bool accepted = req.version != "HTTP/1.0" && accepts_gzip(req.header("accept-encoding"));
        const bool head = req.method == "HEAD";
        auto res = co_await next(std::move(req));
        if ((res.status != 200 && res.status != 403 && res.status != 404) || !res.header("content-encoding").empty() ||
            res.body.empty() || res.body.size() < options.minimum || head)
        {
            co_return res;
        }
        auto type = res.header("content-type");
        if (type.empty())
        {
            type = res.content_type;
        }
        type = trim(type.substr(0, type.find(';')));
        if (pace::ascii::iequals(type, "text/html") ||
            std::ranges::any_of(options.types,
                                [type](const auto& name) { return name == "*" || pace::ascii::iequals(name, type); }))
        {
            if (options.vary)
            {
                res.headers.push_back({"Vary", "Accept-Encoding"});
            }
            if (accepted)
            {
                compress_body(res, options.level);
            }
        }
        co_return res;
    };
}
} // namespace pacend
