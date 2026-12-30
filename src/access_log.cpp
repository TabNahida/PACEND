#include "access_log.hpp"
#include "error_log.hpp"
#include "files.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <mutex>
#include <set>
#include <string>
#include <system_error>
#include <thread>
#include <unistd.h>

namespace pacend
{
namespace
{
using namespace std::literals;
namespace fs = std::filesystem;
using clock_type = std::chrono::steady_clock;

// Each distinct path has one writer, shared by all the scopes that use it.
class log_file
{
    fs::path file;
    std::ofstream output;
    std::string pending, batch;
    std::size_t dropped{};
    std::mutex queue, disk;
    std::condition_variable ready;
    std::once_flag launched;
    bool closing = false;
    std::thread writer;

    void drain()
    {
        std::size_t lost;
        batch.clear();
        {
            std::lock_guard guard(queue);
            pending.swap(batch);
            lost = std::exchange(dropped, 0);
        }
        if (lost && log_enabled(severity::warn))
        {
            std::fprintf(stderr, "pacend: dropped %zu access log entries (queue full)\n", lost);
        }
        if (output && !batch.empty() && !(output << batch << std::flush) && log_enabled(severity::error))
        {
            std::fprintf(stderr, "pacend: access log write failed: %s\n", file.c_str());
        }
    }

    void flush()
    {
        for (;;)
        {
            std::unique_lock lock(queue);
            ready.wait(lock, [this] { return closing || !pending.empty() || dropped; });
            if (closing && pending.empty() && !dropped)
            {
                return;
            }
            lock.unlock();
            std::lock_guard guard(disk);
            drain();
        }
    }

public:
    explicit log_file(fs::path path) : file(std::move(path)) {}

    ~log_file()
    {
        if (writer.joinable())
        {
            {
                std::lock_guard guard(queue);
                closing = true;
            }
            ready.notify_one();
            writer.join(); // Drain the last batch before closing the file.
        }
    }

    void reopen()
    {
        std::ofstream fresh(file, std::ios::app);
        if (!fresh)
        {
            throw std::system_error(errno, std::generic_category(), "access_log " + file.string());
        }
        std::lock_guard guard(disk);
        drain();
        output = std::move(fresh);
    }

    void write(std::string_view line)
    {
        std::call_once(launched, [this] { writer = std::thread(&log_file::flush, this); });
        std::lock_guard guard(queue);
        const bool idle = pending.empty() && !dropped;
        if (pending.size() + line.size() <= 4 * 1024 * 1024)
        {
            pending += line;
        }
        else
        {
            ++dropped;
        }
        if (idle)
        {
            ready.notify_one();
        }
    }
};

enum class escape_mode
{
    normal,
    json,
    none
};

void append(std::string& line, std::string_view value, escape_mode escape)
{
    constexpr auto hex = "0123456789ABCDEF";
    if (escape == escape_mode::none)
    {
        line += value;
        return;
    }
    if (value.empty() && escape == escape_mode::normal)
    {
        line += '-';
    }
    for (unsigned char c : value)
    {
        if (escape == escape_mode::json && (c == '"' || c == '\\'))
        {
            line.append(1, '\\').append(1, c);
        }
        else if (c < 32 || (escape == escape_mode::normal && (c > 126 || c == '"' || c == '\\')))
        {
            line.append(escape == escape_mode::json ? "\\u00" : "\\x").append(1, hex[c >> 4]).append(1, hex[c & 15]);
        }
        else
        {
            line += static_cast<char>(c);
        }
    }
}

std::string_view timestamp(bool iso)
{
    thread_local std::time_t last{};
    thread_local char local[48]{}, utc_offset[48]{};
    auto now = std::time(nullptr);
    if (now != last)
    {
        std::tm t{};
        if (!localtime_r(&now, &t) || !std::strftime(local, sizeof(local), "%d/%b/%Y:%H:%M:%S %z", &t))
        {
            return "-";
        }
        auto n = std::strftime(utc_offset, sizeof(utc_offset), "%Y-%m-%dT%H:%M:%S%z", &t);
        if (n < 5 || n + 1 >= sizeof(utc_offset))
        {
            return "-";
        }
        utc_offset[n + 1] = 0;
        utc_offset[n] = utc_offset[n - 1];
        utc_offset[n - 1] = utc_offset[n - 2];
        utc_offset[n - 2] = ':';
        last = now;
    }
    return iso ? utc_offset : local;
}

template <typename Duration> std::string seconds(Duration duration)
{
    const auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(duration).count();
    return std::to_string(millis / 1000) + "." + std::to_string(millis % 1000 + 1000).substr(1);
}

struct format
{
    struct part
    {
        std::string text;
        bool literal{};
        std::optional<expression> request{};
    };
    std::vector<part> fields;
    escape_mode escape{};
    bool needs_headers{};

    format(const directive& d, const variables& vars)
    {
        if (d.block || d.args.size() < 2 || d.args[0].empty())
        {
            fail(d, "invalid log_format");
        }
        std::size_t i = 1;
        if (d.args[i].starts_with("escape="))
        {
            const auto& mode = d.args[i++];
            if (mode == "escape=json")
            {
                escape = escape_mode::json;
            }
            else if (mode == "escape=none")
            {
                escape = escape_mode::none;
            }
            else if (mode != "escape=default")
            {
                fail(d, "unknown log_format escape mode");
            }
        }
        if (i == d.args.size())
        {
            fail(d, "missing log_format template");
        }
        static const std::set<std::string> special = {"time_local", "time_iso8601", "status",          "pid",
                                                      "msec",       "request_time", "body_bytes_sent", "remote_user"};
        for (; i < d.args.size(); ++i)
        {
            std::string_view input = d.args[i];
            while (!input.empty())
            {
                auto dollar = input.find('$');
                if (dollar)
                {
                    fields.push_back({std::string(input.substr(0, dollar)), true});
                }
                if (dollar == input.npos)
                {
                    break;
                }
                input.remove_prefix(dollar + 1);
                const bool braced = input.starts_with('{');
                if (braced)
                {
                    input.remove_prefix(1);
                }
                std::size_t n = 0;
                while (n < input.size() && (std::isalnum(static_cast<unsigned char>(input[n])) || input[n] == '_'))
                {
                    ++n;
                }
                if (!n || (braced && (n == input.size() || input[n] != '}')))
                {
                    fail(d, "invalid log_format variable");
                }
                auto& field = fields.emplace_back(std::string(input.substr(0, n)), false);
                input.remove_prefix(n + braced);
                if (field.text.starts_with("sent_http_") && field.text.size() > 10)
                {
                    needs_headers = true;
                    std::replace(field.text.begin() + 10, field.text.end(), '_', '-');
                }
                else if (!special.contains(field.text))
                {
                    field.request.emplace(d, "$" + field.text, vars);
                }
            }
        }
    }
};

struct destination
{
    log_file* file;
    std::shared_ptr<const format> layout;
    std::optional<expression> condition{};
};
using destinations = std::vector<destination>;

// Snapshot only request metadata, before a proxy or rewrite mutates it. Body
// bytes never enter the log queue. Internal redirects retain the outer record.
class record
{
    const destinations* logs;
    clock_type::time_point started;
    http::request req;
    unsigned status{};
    std::size_t bytes{};
    http::header_map headers;
    std::string type;

    void render(const destination& dst) const
    {
        if (dst.condition)
        {
            auto enabled = dst.condition->render(req, 0);
            if (enabled.empty() || enabled == "0")
            {
                return;
            }
        }
        std::string line;
        line.reserve(128 + req.target.size());
        for (const auto& part : dst.layout->fields)
        {
            auto value = [&](std::string_view data) { append(line, data, dst.layout->escape); };
            const auto& key = part.text;
            if (part.literal)
            {
                line += key;
            }
            else if (part.request)
            {
                value(part.request->render(req, 0));
            }
            else if (key == "time_local" || key == "time_iso8601")
            {
                line += timestamp(key == "time_iso8601");
            }
            else if (key == "pid")
            {
                line += std::to_string(::getpid());
            }
            else if (key == "msec")
            {
                line += seconds(std::chrono::system_clock::now().time_since_epoch());
            }
            else if (key == "request_time")
            {
                line += seconds(clock_type::now() - started);
            }
            else if (key == "status")
            {
                line += status ? std::to_string(status) : "000";
            }
            else if (key == "body_bytes_sent")
            {
                line += std::to_string(bytes);
            }
            else if (key == "sent_http_content_type" && headers.get("content-type").empty())
            {
                value(type);
            }
            else if (key.starts_with("sent_http_"))
            {
                value(headers.get(std::string_view(key).substr(10)));
            }
            else
            {
                value({});
            }
        }
        line += '\n';
        dst.file->write(line);
    }

public:
    record(const destinations& list, const http::request& src)
        : logs(is_internal(src) ? nullptr : &list), started(clock_type::now())
    {
        if (!logs)
        {
            return;
        }
        req.method = src.method;
        req.target = src.target;
        req.version = src.version;
        req.headers = src.headers;
        req.connection = src.connection;
    }

    void head(const http::response& reply)
    {
        if (!logs)
        {
            return;
        }
        status = reply.status;
        headers = reply.headers;
        type = reply.content_type;
        if (req.method != "HEAD" && status != 204 && status != 304)
        {
            bytes = reply.body.size();
        }
    }

    void sent(std::size_t count)
    {
        bytes += count;
    }
    void set_status(unsigned code)
    {
        status = code;
    }

    ~record()
    {
        if (!logs)
        {
            return;
        }
        try
        {
            for (const auto& dst : *logs)
            {
                render(dst);
            }
        }
        catch (...)
        {
        } // Logging failures must not abort a request.
    }
};

class transfer_log final : public gateway::request_observer
{
    record line;

public:
    transfer_log(const destinations& logs, const http::request& req) : line(logs, req) {}

    void finish(gateway::request_outcome outcome) noexcept override
    {
        line.set_status(outcome.status);
    }

    void finish_http1(gateway::request_outcome outcome, gateway::http1_transfer transfer) noexcept override
    {
        finish(outcome);
        line.sent(transfer.body_bytes_sent);
    }
};

class access_config final : public access_sink, public std::enable_shared_from_this<access_config>
{
    using policy = std::shared_ptr<const destinations>;
    std::map<fs::path, log_file> files;
    std::map<const directive*, policy> policies;
    std::map<std::string, std::shared_ptr<const format>> formats;
    std::map<const http::detail::streaming_function*, policy> direct_logs;
    std::weak_ptr<const http::detail::handler_base> routes;

    void bind(directive& scope, const fs::path& prefix, policy inherited, const fs::path& default_path,
              const variables& vars)
    {
        std::shared_ptr<destinations> own;
        bool off = false;
        std::erase_if(scope.children,
                      [&](const directive& d)
                      {
                          if (d.name != "access_log")
                          {
                              return false;
                          }
                          if (d.block || d.args.empty() || d.args.size() > 3 || d.args[0].empty() ||
                              d.args[0].contains('$') || d.args[0].starts_with("syslog:"))
                          {
                              fail(d, "expected access_log off or a static file and optional format");
                          }
                          if (off || (d.args[0] == "off" && (own || d.args.size() != 1)))
                          {
                              fail(d, "invalid access_log off");
                          }
                          if (!own)
                          {
                              own = std::make_shared<destinations>();
                          }
                          if (d.args[0] == "off")
                          {
                              off = true;
                          }
                          else
                          {
                              auto it = formats.find(d.args.size() >= 2 ? d.args[1] : "combined");
                              if (it == formats.end())
                              {
                                  fail(d, "unknown access_log format " + d.args[1]);
                              }
                              auto path = prefix / d.args[0];
                              own->push_back({&files.try_emplace(path, path).first->second, it->second});
                              if (d.args.size() == 3)
                              {
                                  const auto& cond = d.args[2];
                                  if (!cond.starts_with("if=") || cond.size() == 3)
                                  {
                                      fail(d, "expected access_log path format if=expression");
                                  }
                                  own->back().condition.emplace(d, std::string_view(cond).substr(3), vars);
                              }
                          }
                          return true;
                      });
        if (own)
        {
            inherited = std::move(own);
        }
        if (!inherited)
        {
            auto path = prefix / default_path;
            inherited = std::make_shared<destinations>(
                destinations{{&files.try_emplace(path, path).first->second, formats.at("combined")}});
        }
        if (scope.name != "http")
        {
            policies.emplace(&scope, inherited);
        }
        for (auto& child : scope.children)
        {
            if ((scope.name == "http" && child.name == "server") || child.name == "location")
            {
                bind(child, prefix, inherited, default_path, vars);
            }
        }
    }

public:
    access_config(std::vector<directive>& tree, const fs::path& prefix, const fs::path& default_path)
    {
        for (auto& http : tree)
        {
            if (http.name != "http")
            {
                continue;
            }
            variables vars;
            std::vector<const directive*> maps;
            for (const auto& d : http.children)
            {
                if (d.name == "map" && d.block && d.args.size() == 2)
                {
                    maps.push_back(&d);
                }
            }
            vars.maps(maps);
            directive combined;
            combined.args = {
                "combined",
                R"($remote_addr - $remote_user [$time_local] "$request" $status $body_bytes_sent "$http_referer" "$http_user_agent")"};
            formats.emplace("combined", std::make_shared<format>(combined, vars));
            std::erase_if(http.children,
                          [&](const directive& d)
                          {
                              if (d.name != "log_format")
                              {
                                  return false;
                              }
                              auto layout = std::make_shared<format>(d, vars);
                              if (!formats.emplace(d.args.front(), std::move(layout)).second)
                              {
                                  fail(d, "duplicate log_format " + d.args.front());
                              }
                              return true;
                          });
            bind(http, prefix, nullptr, default_path, vars);
        }
    }

    bool empty() const
    {
        return files.empty();
    }

    void reopen() override
    {
        for (auto& [_, file] : files)
        {
            file.reopen();
        }
    }

    bool observe_routes(const http::handler& root) override
    {
        // The app owns the route table. A strong back-reference would retain the log writers on reload.
        routes = http::detail::handler_access::get(root)->weak_from_this();
        return !direct_logs.empty();
    }

    std::unique_ptr<gateway::request_observer> start(std::size_t, const http::request& req) override
    {
        // Reuse the listener, vhost and location selectors. Only the unwrapped proxy's
        // stable stream identity is registered; every other path logs in wrap().
        if (req.version == "HTTP/1.1" && req.method == "GET" && req.connection && !req.connection->secure)
        {
            if (auto root = routes.lock())
            {
                if (auto it = direct_logs.find(root->stream_for(req)); it != direct_logs.end())
                {
                    return std::make_unique<transfer_log>(*it->second, req);
                }
            }
        }
        return {};
    }

    http::handler wrap(const directive& scope, http::handler inner, bool streaming, http::handler& direct) override
    {
        auto logs = policies.at(&scope);
        if (logs->empty())
        {
            return inner;
        }
        if (direct)
        {
            if (std::ranges::any_of(*logs, [](const auto& dst) { return dst.layout->needs_headers; }))
            {
                direct = {};
            }
            else
            {
                direct_logs.emplace(http::detail::select_stream(direct, {}), logs);
            }
        }
        if (!streaming)
        {
            return [owner = shared_from_this(), logs,
                    inner = std::move(inner)](http::request req) -> pace::task<http::response>
            {
                record line(*logs, req);
                auto reply = co_await inner(std::move(req));
                line.head(reply);
                co_return reply;
            };
        }
        return [owner = shared_from_this(), logs, inner = std::move(inner)](
                   http::request req, http::body_reader& reader, http::body_writer& writer) -> pace::task<void>
        {
            record line(*logs, req);
            auto out = http::detail::body_access::writer(
                [&](http::response reply, auto length)
                {
                    line.head(reply);
                    return writer.start(std::move(reply), length);
                },
                [&](std::string_view bytes) -> pace::task<void>
                {
                    co_await writer.write(bytes);
                    line.sent(bytes.size());
                },
                [&](std::optional<http::response> head, auto ownership)
                {
                    if (!head)
                    {
                        return writer.takeover(ownership);
                    }
                    line.set_status(head->status);
                    return writer.accept_tunnel(std::move(*head), ownership);
                },
                [&](http::header_map trailers) { return writer.finish(std::move(trailers)); },
                [&](const http::response& head) { return writer.inform(head); });
            const auto* stream = http::detail::select_stream(inner, req);
            if (!stream)
            {
                throw std::logic_error("expected a streaming handler");
            }
            co_await (*stream)(std::move(req), reader, out);
        };
    }
};
} // namespace

std::shared_ptr<access_sink> access_log(std::vector<directive>& tree, const std::filesystem::path& prefix,
                                        const std::filesystem::path& default_path)
{
    auto config = std::make_shared<access_config>(tree, prefix, default_path);
    return config->empty() ? nullptr : config;
}

} // namespace pacend
