#include "files.hpp"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <limits>
#include <sys/stat.h>
#include <unistd.h>

namespace pacend
{
namespace
{
namespace fs = std::filesystem;
using http::request;
using http::response;
using pace::task;

unsigned code(const directive& d, std::string_view value, unsigned min)
{
    unsigned result{};
    const auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), result);
    if (ec != std::errc{} || end != value.data() + value.size() || result < min || result > 599)
    {
        fail(d, "expected an HTTP status code");
    }
    return result;
}

bool external(std::string_view value)
{
    return value.starts_with("http://") || value.starts_with("https://");
}

std::string age_header(std::time_t seconds)
{
    return seconds < 0 ? "no-cache" : "max-age=" + std::to_string(seconds);
}

// Static responses already get their constant Cache-Control value from PACE.
// Compute date-dependent headers only after the representation is selected.
void append_expiration(const expiration_policy& policy, response& result)
{
    using expiration = expiration_policy::expiration;
    if (policy.expires == expiration::epoch)
    {
        result.headers.push_back({"Expires", "Thu, 01 Jan 1970 00:00:01 GMT"});
    }
    else if (policy.expires == expiration::maximum)
    {
        result.headers.push_back({"Expires", "Thu, 31 Dec 2037 23:55:55 GMT"});
    }
    else
    {
        constexpr auto format = "%a, %d %b %Y %H:%M:%S GMT";
        const auto now = std::time(nullptr);
        auto base = now;
        std::tm broken{};
        if (policy.expires == expiration::modified)
        {
            // PACE provides Last-Modified on static files. Use access time if absent.
            std::string modified(result.header("Last-Modified"));
            if (auto end = ::strptime(modified.c_str(), format, &broken); end && !*end)
            {
                base = ::timegm(&broken);
            }
            result.headers.push_back(
                {"Cache-Control", age_header(policy.lifetime < 0 ? -1 : base + policy.lifetime - now)});
        }
        const auto expires = base + policy.lifetime;
        char value[40]{};
        if (::gmtime_r(&expires, &broken) && std::strftime(value, sizeof(value), format, &broken))
        {
            result.headers.push_back({"Expires", value});
        }
    }
}

std::string_view query(const request& req)
{
    auto pos = req.target.find('?');
    return pos == req.target.npos ? std::string_view{} : std::string_view(req.target).substr(pos + 1);
}

// Only $uri contributes request data to a filename. Query variables are
// allowed on the final internal redirect, never as filesystem components.
std::string expand(std::string_view text, std::string_view uri, std::string_view args, bool redirect)
{
    std::string out;
    while (true)
    {
        auto offset = text.find('$');
        out += text.substr(0, offset);
        if (offset == text.npos)
        {
            return out;
        }
        text.remove_prefix(offset + 1);
        bool braced = text.starts_with('{');
        if (braced)
        {
            text.remove_prefix(1);
        }
        auto length = text.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_");
        auto key = text.substr(0, length);
        text.remove_prefix(key.size());
        if (braced)
        {
            if (!text.starts_with('}'))
            {
                throw std::invalid_argument("missing '}' in variable");
            }
            text.remove_prefix(1);
        }
        if (key == "uri" || key == "document_uri")
        {
            if (redirect)
            {
                out += encode_uri_path(uri);
            }
            else
            {
                out += uri;
            }
        }
        else if (redirect && key == "is_args")
        {
            out += args.empty() ? "" : "?";
        }
        else if (redirect && (args.empty() || out.contains('?')) && (key == "args" || key == "query_string"))
        {
            out += args;
        }
        else
        {
            throw std::invalid_argument("unsupported file variable $" + std::string(key));
        }
    }
}

void validate(const directive& d, std::string_view value, bool redirect)
{
    if (value.empty() || value.find_first_of("\r\n\\") != value.npos ||
        std::ranges::any_of(value, [](unsigned char c) { return c < 32 || c == 127; }))
    {
        fail(d, "invalid URI or path");
    }
    try
    {
        (void)expand(value, "/file", "q", redirect);
    }
    catch (const std::invalid_argument& e)
    {
        fail(d, e.what());
    }
}

// A shared_ptr control block carries server-only request metadata. The
// connection_info pointer is unchanged. Client headers cannot set this marker.
struct redirect_state
{
    std::shared_ptr<const http::connection_info> connection;
    unsigned depth;
    bool handling_error;
    std::string original;

    void operator()(const http::connection_info*) const noexcept {}
};

task<response> redirect(std::shared_ptr<file_redirects> redirects, request req, std::string target, bool error);
} // namespace

void expiration_policy::apply(response& result) const
{
    if (expires == expiration::off)
    {
        return;
    }
    result.headers.erase_if(
        [](const auto& field)
        { return pace::ascii::iequals(field.name, "Cache-Control") || pace::ascii::iequals(field.name, "Expires"); });
    if (!cache_control.empty())
    {
        result.headers.push_back({"Cache-Control", cache_control});
    }
    append_expiration(*this, result);
}

void file_settings::read(const directive& d, const fs::path& prefix)
{
    if (d.name == "types")
    {
        auto map = std::make_shared<mime_map>();
        for (const auto& entry : d.children)
        {
            if (entry.block || entry.args.empty() || !entry.name.contains('/') ||
                entry.name.find_first_of("\r\n") != entry.name.npos)
            {
                fail(entry, "expected a MIME type followed by file extensions");
            }
            for (const auto& ext : entry.args)
            {
                if (!map->emplace(pace::ascii::to_lower(ext), entry.name).second)
                {
                    fail(entry, "duplicate file extension " + ext);
                }
            }
        }
        types = std::move(map);
    }
    else if (d.name == "root" || d.name == "alias")
    {
        if (d.args[0].empty() || d.args[0].contains('$'))
        {
            fail(d, "expected a literal path");
        }
        root = prefix / d.args[0];
        alias = d.name == "alias";
    }
    else if (d.name == "index")
    {
        for (const auto& name : d.args)
        {
            validate(d, name, false);
            if (name.contains('$') || name.contains('?') || name.contains('#') ||
                (name.starts_with('/') && &name != &d.args.back()))
            {
                fail(d, "expected literal index names and an optional final absolute URI");
            }
            for (const auto& part : fs::path(name))
            {
                if (part == "." || part == "..")
                {
                    fail(d, "invalid index component");
                }
            }
            indexes.push_back(name);
        }
    }
    else if (d.name == "expires")
    {
        const auto& value = d.args.back();
        if (d.args.size() == 2 && d.args[0] != "modified")
        {
            fail(d, "expected expires modified <time>");
        }
        if (d.args.size() == 1 && value == "off")
        {
            expires = expiration::off;
            cache_control.clear();
        }
        else if (d.args.size() == 1 && value == "epoch")
        {
            expires = expiration::epoch;
            cache_control = "no-cache";
        }
        else if (d.args.size() == 1 && value == "max")
        {
            expires = expiration::maximum;
            cache_control = "max-age=315360000";
        }
        else
        {
            lifetime = lifetime_seconds(d, value);
            expires = d.args.size() == 2 && lifetime ? expiration::modified : expiration::access;
            cache_control = expires == expiration::modified ? "" : age_header(lifetime);
        }
    }
    else if (d.name == "max_ranges")
    {
        if (d.args[0] != "0" && d.args[0] != "1")
        {
            fail(d, "max_ranges supports 0 or 1");
        }
        ranges = d.args[0] == "1";
    }
    else if (d.name == "sendfile" || d.name == "autoindex" || d.name == "etag")
    {
        if (d.args[0] != "on" && d.args[0] != "off")
        {
            fail(d, "expected " + d.name + " on or off");
        }
        // PACE's current static_files interface exposes buffered reads only.
        bool enabled = d.args[0] == "on";
        if (d.name == "sendfile")
        {
            sendfile = enabled;
        }
        else if (d.name == "autoindex")
        {
            autoindex = enabled;
        }
        else
        {
            etag = enabled;
        }
    }
    else if (d.name == "try_files")
    {
        tries = d.args;
        for (const auto& candidate : tries)
        {
            validate(d, candidate, &candidate == &tries.back());
        }
        const auto& last = tries.back();
        if (last.starts_with('='))
        {
            code(d, std::string_view(last).substr(1), 200);
        }
        else if (!last.starts_with('/') && !last.starts_with('@') && !last.starts_with('$'))
        {
            fail(d, "expected a fallback URI, @location or =status");
        }
    }
    else if (d.name == "error_page")
    {
        auto count = d.args.size() - 1;
        error_page page{d.args.back(), {}};
        validate(d, page.target, true);
        if (!page.target.starts_with('/') && !page.target.starts_with('@') && !external(page.target))
        {
            fail(d, "expected a local URI, @location or absolute HTTP URL");
        }
        if (d.args[count - 1].starts_with('='))
        {
            auto value = std::string_view(d.args[--count]).substr(1);
            page.status = value.empty() ? 0 : code(d, value, 200);
        }
        if (!count)
        {
            fail(d, "missing error_page status");
        }
        for (std::size_t i = 0; i < count; ++i)
        {
            errors.try_emplace(code(d, d.args[i], 300), page);
        }
    }
    else
    {
        fail(d, "unexpected file directive");
    }
}

struct file_redirects::site
{
    http::handler primary;
    routes named;
};

http::handler with_redirects(const std::shared_ptr<file_redirects>& redirects, http::handler primary)
{
    // Pin named routes for the lifetime of the site without interposing
    // another handler (which would lose PACE's fast streaming dispatch).
    auto table = std::make_shared<file_redirects::site>(std::move(primary), std::move(redirects->named));
    redirects->table = table;
    const auto* impl = http::detail::handler_access::get(table->primary);
    return http::detail::handler_access::make({std::move(table), impl});
}

bool is_internal(const request& req)
{
    auto* state = std::get_deleter<redirect_state>(req.connection);
    return state && state->depth;
}

std::string_view original_request_uri(const request& req)
{
    auto* state = std::get_deleter<redirect_state>(req.connection);
    return state ? state->original : req.target;
}

void rewrite_target(request& req, std::string target)
{
    // A rewrite within this location preserves $request_uri without adding a redirect.
    if (!std::get_deleter<redirect_state>(req.connection))
    {
        redirect_state state{req.connection, 0, false, std::move(req.target)};
        req.connection = {req.connection.get(), std::move(state)};
    }
    req.target = std::move(target);
}

namespace
{
task<response> redirect(std::shared_ptr<file_redirects> redirects, request req, std::string target, bool error)
{
    auto* state = std::get_deleter<redirect_state>(req.connection);
    if (state && state->depth >= 10)
    {
        co_return http::text("Internal redirect cycle\n", 500);
    }
    auto table = redirects->table.lock();
    if (!table)
    {
        co_return http::text("Internal redirect unavailable\n", 500);
    }
    redirect_state next{state ? state->connection : req.connection, state ? state->depth + 1 : 1,
                        error || (state && state->handling_error), state ? state->original : req.target};
    req.connection = {req.connection.get(), std::move(next)};
    if (target.starts_with('@'))
    {
        const auto named = table->named.find(target);
        if (named == table->named.end())
        {
            co_return http::text("Unknown named location\n", 500);
        }
        co_return co_await named->second(std::move(req));
    }
    req.target = std::move(target);
    std::string scratch;
    if (request_uri(req, scratch).empty())
    {
        co_return http::text("Bad Request\n", 400);
    }
    co_return co_await table->primary(std::move(req));
}
} // namespace

task<response> internal_redirect(std::shared_ptr<file_redirects> redirects, request req, std::string target)
{
    return redirect(std::move(redirects), std::move(req), std::move(target), false);
}

http::handler error_pages(const file_settings& files, http::handler inner)
{
    if (files.errors.empty())
    {
        return inner;
    }
    return [pages = files.errors, redirects = files.redirects, inner = std::move(inner)](request req) -> task<response>
    {
        const auto* state = std::get_deleter<redirect_state>(req.connection);
        if (state && state->handling_error)
        {
            co_return co_await inner(std::move(req));
        }
        auto result = co_await inner(req);
        const auto found = pages.find(result.status);
        if (found == pages.end())
        {
            co_return result;
        }
        const auto& page = found->second;
        std::string scratch;
        auto target = expand(page.target, request_uri(req, scratch), query(req), true);
        if (external(target))
        {
            const auto status = page.status.value_or(302);
            co_return response{.status =
                                   status == 301 || status == 303 || status == 307 || status == 308 ? status : 302u,
                               .content_type = "",
                               .headers = {{"Location", std::move(target)}}};
        }
        if (!target.starts_with('@') && req.method != "HEAD")
        {
            req.method = "GET";
        }
        auto replacement = co_await redirect(redirects, std::move(req), std::move(target), true);
        if (auto status = page.status.value_or(result.status); status && replacement.status < 300)
        {
            replacement.status = status;
        }
        co_return replacement;
    };
}

namespace
{
bool valid_entry(std::string_view part)
{
    return !part.empty() && part.front() != '.' && part.back() != '.' && part.back() != ' ' &&
           part.find_first_of("#:\\") == part.npos &&
           std::ranges::none_of(part, [](unsigned char c) { return c < 32 || c == 127; });
}

// The configured root is trusted. Descend with the same no-symlink policy
// as PACE, and never treat a request path as an absolute filesystem path.
int open_below(const fs::path& root, std::string_view path, bool directory)
{
    int fd = ::open(root.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    while (fd >= 0 && !path.empty())
    {
        const auto end = path.find('/');
        const auto part = path.substr(0, end);
        path.remove_prefix(end == path.npos ? path.size() : end + 1);
        if (part.empty())
        {
            continue;
        }
        if (!valid_entry(part) || part.size() > 255)
        {
            ::close(fd);
            return -1;
        }
        char name[256];
        std::ranges::copy(part, name);
        name[part.size()] = '\0';
        int next = ::openat(
            fd, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC | (directory || !path.empty() ? O_DIRECTORY : 0));
        ::close(fd);
        fd = next;
    }
    return fd;
}

bool exists_below(const fs::path& root, std::string_view path, bool directory)
{
    int fd = open_below(root, path, directory);
    if (fd < 0)
    {
        return false;
    }
    struct stat st{};
    bool ok = directory || (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode));
    ::close(fd);
    return ok;
}

std::string html(std::string_view value)
{
    std::string out;
    for (char c : value)
    {
        if (c == '&')
        {
            out += "&amp;";
        }
        else if (c == '<')
        {
            out += "&lt;";
        }
        else if (c == '>')
        {
            out += "&gt;";
        }
        else if (c == '"')
        {
            out += "&quot;";
        }
        else
        {
            out += c;
        }
    }
    return out;
}

response list_directory(const fs::path& root, std::string_view path, std::string_view uri, bool head)
{
    int fd = open_below(root, path, true);
    if (fd < 0)
    {
        return http::text("Not Found\n", 404);
    }
    std::unique_ptr<DIR, decltype(&closedir)> dir(::fdopendir(fd), &closedir);
    if (!dir)
    {
        ::close(fd);
        return http::text("Cannot open directory\n", 500);
    }
    struct entry
    {
        std::string name;
        bool directory;
        std::time_t modified;
        off_t bytes;
    };
    std::vector<entry> entries;
    constexpr std::size_t max_bytes = 8 * 1024 * 1024;
    for (;;)
    {
        errno = 0;
        auto* item = ::readdir(dir.get());
        if (!item)
        {
            if (errno)
            {
                return http::text("Cannot read directory\n", 500);
            }
            break;
        }
        if (!valid_entry(item->d_name))
        {
            continue;
        }
        struct stat st{};
        if (::fstatat(fd, item->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0 ||
            (!S_ISDIR(st.st_mode) && !S_ISREG(st.st_mode)))
        {
            continue;
        }
        if (entries.size() >= max_bytes / 128)
        {
            return http::text("Directory listing too large\n", 500);
        }
        entries.push_back({item->d_name, bool(S_ISDIR(st.st_mode)), st.st_mtime, st.st_size});
    }
    std::ranges::sort(entries, [](const auto& a, const auto& b)
                      { return a.directory != b.directory ? a.directory : a.name < b.name; });
    auto title = "Index of " + html(uri);
    std::string out =
        "<html><head><title>" + title + "</title></head><body><h1>" + title + "</h1><hr><pre><a href=\"../\">../</a>\n";
    for (const auto& item : entries)
    {
        std::tm date{};
        char time[32]{};
        if (gmtime_r(&item.modified, &date))
        {
            std::strftime(time, sizeof(time), "%d-%b-%Y %H:%M", &date);
        }
        const auto suffix = item.directory ? "/" : "";
        out.append("<a href=\"")
            .append(html(encode_uri_path(item.name)))
            .append(suffix)
            .append("\">")
            .append(html(item.name))
            .append(suffix)
            .append("</a>  ")
            .append(time)
            .append("  ")
            .append(item.directory ? "-" : std::to_string(item.bytes))
            .append("\n");
        if (out.size() > max_bytes)
        {
            return http::text("Directory listing too large\n", 500);
        }
    }
    out += "</pre><hr></body></html>\n";
    response result{.body = std::move(out), .content_type = "text/html; charset=utf-8"};
    if (head)
    {
        result.representation_length = result.body.size();
        result.body.clear();
    }
    return result;
}

struct file_site
{
    file_settings options;
    std::string fallback, location, alias_name;
    std::optional<gateway::static_files> service;
    http::handler next;

    gateway::static_files_options settings() const
    {
        return {.index = "", .cache_control = options.cache_control};
    }

    file_site(file_settings opts, std::string type, std::string_view prefix, http::handler handler = {})
        : options(std::move(opts)), fallback(std::move(type)), location(prefix), next(std::move(handler))
    {
        if (options.alias && !options.root.filename().empty() && !location.ends_with('/'))
        {
            std::error_code error;
            if (!fs::is_directory(options.root, error))
            {
                alias_name = options.root.filename().string();
                options.root = options.root.parent_path();
            }
        }
        options.errors.clear();
        std::error_code ec;
        if (!next && fs::is_directory(options.root, ec))
        {
            service.emplace("/", options.root, settings());
        }
    }

    std::string_view local_path(std::string_view path) const
    {
        if (!options.alias)
        {
            return path;
        }
        if (!path.starts_with(location))
        {
            return {};
        }
        path.remove_prefix(location.size());
        if (!alias_name.empty())
        {
            return path.empty() ? std::string_view(alias_name) : std::string_view{};
        }
        if (!location.ends_with('/') && !path.empty() && !path.starts_with('/'))
        {
            return {};
        }
        return path.empty() ? "/" : path;
    }

    // Leave all validator comparisons and range slicing to static_files.
    // Disable a feature at the boundary by omitting its inputs and outputs.
    void filter_request(request& req) const
    {
        if (options.ranges && options.etag)
        {
            return;
        }
        auto value = req.header("If-Range");
        const bool skip_range =
            !options.ranges || (!options.etag && (value.starts_with('"') || value.starts_with("W/")));
        // With ETags disabled a concrete validator cannot match. Do not
        // accidentally turn it into a date-only conditional request.
        const auto none = req.header("If-None-Match");
        const bool mismatch = !options.etag && !none.empty() && none != "*";
        req.headers.erase_if(
            [&](const auto& field)
            {
                return (skip_range && pace::ascii::iequals(field.name, "Range")) ||
                       (mismatch && (pace::ascii::iequals(field.name, "If-None-Match") ||
                                     pace::ascii::iequals(field.name, "If-Modified-Since")));
            });
    }

    void filter_response(response& result) const
    {
        using expiration = file_settings::expiration;
        const bool ok = result.status == 200 || result.status == 206 || result.status == 304;
        const bool omit_ranges = !options.ranges || result.status == 304;
        if (result.status == 304)
        {
            result.content_type.clear();
            result.representation_length.reset();
        }
        if (omit_ranges || !options.etag || !ok)
        {
            result.headers.erase_if(
                [&](const auto& field)
                {
                    return (omit_ranges && pace::ascii::iequals(field.name, "Accept-Ranges")) ||
                           (!options.etag && pace::ascii::iequals(field.name, "ETag")) ||
                           (!ok && pace::ascii::iequals(field.name, "Cache-Control"));
                });
        }
        if (!ok || options.expires == expiration::off)
        {
            return;
        }
        append_expiration(options, result);
    }

    void set_type(response& result, std::string_view path) const
    {
        if (result.status != 200 && result.status != 206)
        {
            return;
        }
        if (!options.types)
        {
            if (result.content_type == "application/octet-stream")
            {
                result.content_type = fallback;
            }
            return;
        }
        if (auto dot = path.rfind('.'); dot != path.npos)
        {
            auto found = options.types->find(pace::ascii::to_lower(std::string(path.substr(dot + 1))));
            if (found != options.types->end())
            {
                result.content_type = found->second;
                return;
            }
        }
        result.content_type = fallback;
    }

    task<response> operator()(request req) const
    {
        std::string scratch;
        const auto original = request_uri(req, scratch);
        std::string uri(original);
        if (uri.empty())
        {
            co_return http::text("Bad Request\n", 400);
        }
        if (!options.tries.empty())
        {
            bool found = false;
            for (std::size_t i = 0; i + 1 < options.tries.size(); ++i)
            {
                std::string_view pattern = options.tries[i];
                const bool directory = pattern.ends_with('/');
                if (directory)
                {
                    pattern.remove_suffix(1);
                }
                auto candidate = expand(pattern, uri, {}, false);
                if (!candidate.starts_with('/'))
                {
                    candidate.insert(0, "/");
                }
                const auto name = local_path(candidate);
                if (name.empty() || !exists_below(options.root, name, directory))
                {
                    continue;
                }
                uri = std::move(candidate);
                found = true;
                break;
            }
            if (!found)
            {
                const auto& last = options.tries.back();
                if (last.starts_with('='))
                {
                    unsigned status{};
                    std::from_chars(last.data() + 1, last.data() + last.size(), status);
                    co_return response{.status = status};
                }
                auto target = expand(last, uri, query(req), true);
                co_return co_await internal_redirect(options.redirects, std::move(req), std::move(target));
            }
        }
        if (next)
        {
            // A hit remains in this location's content handler. A fallback
            // above performs a fresh location lookup instead.
            if (uri != original)
            {
                auto target = encode_uri_path(uri);
                if (auto args = query(req); !args.empty())
                {
                    target.append("?").append(args);
                }
                rewrite_target(req, std::move(target));
            }
            co_return co_await next(std::move(req));
        }
        auto path = local_path(uri);
        if (path.empty())
        {
            co_return http::text("Not Found\n", 404);
        }
        if (req.method != "GET" && req.method != "HEAD" && req.method != "POST")
        {
            co_return http::text("Method Not Allowed\n", 405);
        }
        if (uri.ends_with('/'))
        {
            for (const auto& index : options.indexes)
            {
                std::string target;
                if (index.starts_with('/'))
                {
                    target = index;
                }
                else
                {
                    auto name = std::string(path) + index;
                    if (!exists_below(options.root, name, false))
                    {
                        continue;
                    }
                    // Re-enter routing, so an index handled by another
                    // location is never accidentally returned as source.
                    target = encode_uri_path(uri + index);
                }
                if (auto args = query(req); !args.empty())
                {
                    target.append("?").append(args);
                }
                co_return co_await internal_redirect(options.redirects, std::move(req), std::move(target));
            }
            if (options.autoindex && req.method != "POST")
            {
                auto listing = list_directory(options.root, path, uri, req.method == "HEAD");
                if (listing.status == 200)
                {
                    options.apply(listing);
                }
                co_return listing;
            }
            if (exists_below(options.root, path, true))
            {
                co_return http::text("Forbidden\n", 403);
            }
            co_return http::text("Not Found\n", 404);
        }
        // An absent root is legal at configuration time. Retry opening it on
        // a request, so a mount appearing later does not require a reload.
        std::optional<gateway::static_files> late;
        if (!service)
        {
            try
            {
                late.emplace("/", options.root, settings());
            }
            catch (const std::system_error&)
            {
                co_return http::text("Not Found\n", 404);
            }
        }
        std::string args(query(req));
        if (path != std::string_view(req.target).substr(0, req.target.find('?')))
        {
            req.target = encode_uri_path(path);
            if (!req.target.starts_with('/'))
            {
                req.target.insert(0, "/");
            }
        }
        // Nginx first resolves a POST to a path. Missing files still get 404,
        // and directory redirects happen before a regular file rejects POST.
        filter_request(req);
        const bool missing_post = req.method == "POST" && !exists_below(options.root, path, false);
        auto result =
            missing_post ? http::text("Not Found\n", 404) : co_await (service ? *service : *late)(std::move(req));
        if (result.status == 404 && exists_below(options.root, path, true))
        {
            auto to = encode_uri_path(uri) + "/";
            if (!args.empty())
            {
                to.append("?").append(args);
            }
            response moved{.status = 301, .content_type = "", .headers = {{"Location", std::move(to)}}};
            options.apply(moved);
            co_return moved;
        }
        set_type(result, path);
        filter_response(result);
        co_return result;
    }
};
} // namespace

http::handler static_content(const file_settings& files, const std::string& default_type, std::string_view location)
{
    return file_site(files, default_type, location);
}

http::handler try_files(const file_settings& files, std::string_view location, http::handler next)
{
    if (files.tries.empty())
    {
        return next;
    }
    return file_site(files, {}, location, std::move(next));
}
} // namespace pacend
