#include "syntax.hpp"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <set>
#include <stdexcept>
#include <utility>

#include <glob.h>

namespace pacend
{
namespace fs = std::filesystem;

int lifetime_seconds(const directive& d, std::string_view text)
{
    constexpr std::string_view units = "yMwdhms";
    constexpr int scales[] = {365 * 86400, 30 * 86400, 7 * 86400, 86400, 3600, 60, 1};
    const bool negative = text.starts_with('-');
    if (negative || text.starts_with('+'))
    {
        text.remove_prefix(1);
    }
    int seconds = 0;
    std::size_t minimum = 0;
    do
    {
        int number{};
        auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), number);
        if (ec != std::errc{} || text.starts_with('-'))
        {
            fail(d, "expected a time interval");
        }
        text.remove_prefix(end - text.data());
        auto unit = text.empty() ? units.size() - 1 : units.find(text.front());
        if (unit == units.npos || unit < minimum || number > (std::numeric_limits<int>::max() - seconds) / scales[unit])
        {
            fail(d, "invalid time interval");
        }
        seconds += number * scales[unit];
        minimum = unit + 1;
        if (!text.empty())
        {
            text.remove_prefix(1);
        }
    } while (!text.empty());
    return negative ? -seconds : seconds;
}

std::chrono::milliseconds timeout_value(const directive& d)
{
    const std::string_view text = d.args.front();
    if (text.ends_with("ms"))
    {
        int n{};
        const auto end = text.data() + text.size() - 2;
        auto [ptr, ec] = std::from_chars(text.data(), end, n);
        if (ec != std::errc{} || ptr != end || n <= 0)
        {
            fail(d, "invalid timeout for " + d.name);
        }
        return std::chrono::milliseconds(n);
    }
    const int n = lifetime_seconds(d, text);
    if (n <= 0 || text.starts_with('+') || n > std::numeric_limits<int>::max() / 1000)
    {
        fail(d, "invalid timeout for " + d.name);
    }
    return std::chrono::seconds(n);
}

[[noreturn]] void fail(const directive& where, std::string_view message)
{
    throw std::runtime_error(where.file.string() + ":" + std::to_string(where.line) + ": " + std::string(message));
}

namespace
{
constexpr std::string_view spaces = " \t\r\n";
constexpr std::string_view separators = " \t\r\n;{}";

struct loader
{
    fs::path directory;
    std::vector<std::pair<fs::path, std::string>>* dump;
    std::set<fs::path> dumped;
    std::vector<fs::path> active;

    void load(const directive& origin, const fs::path& path, std::vector<directive>& out, std::size_t depth,
              std::string_view globals = {});
};

struct parser
{
    loader& files;
    const fs::path& path;
    std::string_view text;
    std::size_t line = 1;
    bool command_line = false;

    void skip(std::size_t count)
    {
        line += static_cast<std::size_t>(std::ranges::count(text.substr(0, count), '\n'));
        text.remove_prefix(count);
    }

    void skip_line()
    {
        skip(std::min(text.find_first_of("\r\n"), text.size()));
    }

    void whitespace()
    {
        while (!text.empty())
        {
            if (text.starts_with('#'))
            {
                skip_line();
            }
            else if (spaces.contains(text.front()))
            {
                skip(1);
            }
            else
            {
                break;
            }
        }
    }

    std::string word(const directive& origin)
    {
        const char quote = text.starts_with('"') || text.starts_with('\'') ? text.front() : 0;
        if (quote)
        {
            skip(1);
        }
        std::string value;
        while (!text.empty())
        {
            char c = text.front();
            if (!quote && separators.contains(c))
            {
                return value;
            }
            skip(1);
            if (quote && c == quote)
            {
                if (!text.empty() && !separators.contains(text.front()) &&
                    !(origin.name == "if" && text.front() == ')'))
                {
                    fail(origin, "expected a separator after quoted argument");
                }
                return value;
            }
            if (c == '\\')
            {
                if (text.empty())
                {
                    fail(origin, "unfinished escape");
                }
                c = text.front();
                skip(1);
                switch (c)
                {
                case 'n':
                    c = '\n';
                    break;
                case 'r':
                    c = '\r';
                    break;
                case 't':
                    c = '\t';
                    break;
                default:
                    // Leave regex escapes such as \. for the directive consuming this argument.
                    if (!separators.contains(c) && !std::string_view("\\\"'#").contains(c))
                    {
                        value += '\\';
                    }
                }
            }
            else if (!quote && c == '$' && text.starts_with('{'))
            {
                const auto end = text.find_first_of("} \t\r\n;{", 1);
                if (end == text.npos || text[end] != '}')
                {
                    fail(origin, "unterminated variable");
                }
                value += c;
                value.append(text.substr(0, end + 1));
                skip(end + 1);
                continue;
            }
            value += c;
        }
        fail(origin, quote ? "unterminated quoted argument" : "expected ';' or '{'");
    }

    // Skip a Lua long string or long comment, whose closing delimiter has the same number of '='.
    bool long_string(const directive& origin)
    {
        if (!text.starts_with('['))
        {
            return false;
        }
        const auto end = text.find_first_not_of('=', 1);
        if (end == text.npos || text[end] != '[')
        {
            return false;
        }
        const auto close = "]" + std::string(end - 1, '=') + "]";
        const auto offset = text.find(close, end + 1);
        if (offset == text.npos)
        {
            fail(origin, "unterminated Lua long string or comment");
        }
        skip(offset + close.size());
        return true;
    }

    std::string lua_source(const directive& origin)
    {
        const auto source = text;
        std::size_t braces = 1;
        while (!text.empty())
        {
            if (text.starts_with("--"))
            {
                skip(2);
                if (!long_string(origin))
                {
                    skip_line();
                }
                continue;
            }
            if (long_string(origin))
            {
                continue;
            }
            const auto c = text.front();
            skip(1);
            if (c == '"' || c == '\'')
            {
                while (!text.empty() && text.front() != c)
                {
                    skip(text.starts_with('\\') && text.size() > 1 ? 2 : 1);
                }
                if (text.empty())
                {
                    fail(origin, "unterminated Lua string");
                }
                skip(1);
            }
            else if (c == '{')
            {
                ++braces;
            }
            else if (c == '}' && --braces == 0)
            {
                return std::string(source.substr(0, source.size() - text.size() - 1));
            }
        }
        fail(origin, "unterminated " + origin.name);
    }

    void include(const directive& origin, std::vector<directive>& out, std::size_t depth)
    {
        if (origin.block || origin.args.size() != 1 || origin.args.front().empty())
        {
            fail(origin, "include requires one file name or mask");
        }
        const auto pattern = files.directory / origin.args.front();
        if (pattern.native().find_first_of("*?[") == std::string::npos)
        {
            files.load(origin, pattern, out, depth);
            return;
        }

        glob_t matches{};
        const auto result = glob(pattern.c_str(), 0, nullptr, &matches);
        auto cleanup = std::unique_ptr<glob_t, decltype(&globfree)>(&matches, globfree);
        if (result != 0 && result != GLOB_NOMATCH)
        {
            fail(origin, "cannot expand " + pattern.string());
        }
        for (std::size_t i = 0; i < matches.gl_pathc; ++i)
        {
            files.load(origin, matches.gl_pathv[i], out, depth);
        }
    }

    void read(std::vector<directive>& out, std::size_t depth = 0, const directive* block = nullptr)
    {
        while (true)
        {
            whitespace();
            directive item{.file = path, .line = line};
            if (text.empty())
            {
                if (block)
                {
                    fail(*block, "missing '}'");
                }
                return;
            }
            if (block && text.starts_with('}'))
            {
                skip(1);
                return;
            }
            item.name = word(item);
            if (item.name.empty() && (!block || block->name != "map"))
            {
                fail(item, "expected directive name");
            }
            whitespace();
            while (!text.empty() && !separators.contains(text.front()))
            {
                item.args.push_back(word(item));
                whitespace();
            }
            item.block = text.starts_with('{');
            if (item.block && command_line)
            {
                fail(item, "block directives are not allowed in -g");
            }
            if (!item.block && !text.starts_with(';'))
            {
                fail(item, "expected ';' or '{'");
            }
            skip(1);
            if ((item.block || item.name == "include") && depth >= 128)
            {
                fail(item, "too many nested blocks or includes");
            }
            if (item.name == "include")
            {
                include(item, out, depth + 1);
                continue;
            }
            if (item.name == "content_by_lua_block" || item.name == "access_by_lua_block")
            {
                if (!item.block || !item.args.empty())
                {
                    fail(item, item.name + " requires a Lua block and no arguments");
                }
                item.args.push_back(lua_source(item));
            }
            else if (item.block)
            {
                read(item.children, depth + 1, &item);
            }
            out.push_back(std::move(item));
        }
    }
};

void loader::load(const directive& origin, const fs::path& path, std::vector<directive>& out, std::size_t depth,
                  std::string_view globals)
{
    std::error_code error;
    const auto resolved = fs::canonical(path, error);
    if (error || !fs::is_regular_file(resolved, error))
    {
        fail(origin, "cannot open configuration file " + path.string());
    }
    if (std::ranges::find(active, resolved) != active.end())
    {
        fail(origin, "recursive include of " + path.string());
    }

    std::ifstream input(path, std::ios::binary);
    if (!input)
    {
        fail(origin, "cannot read configuration file " + path.string());
    }
    const std::string source(std::istreambuf_iterator<char>{input}, {});
    if (auto nul = source.find('\0'); nul != source.npos)
    {
        const auto line = std::ranges::count(std::string_view(source).substr(0, nul), '\n') + 1;
        fail({.file = path, .line = static_cast<std::size_t>(line)}, "unexpected NUL byte");
    }
    if (dump && dumped.insert(resolved).second)
    {
        dump->emplace_back(path, source);
    }
    active.push_back(resolved);
    if (!globals.empty())
    {
        const fs::path command_line = "command line";
        parser{*this, command_line, globals, 1, true}.read(out);
    }
    parser{*this, path, source}.read(out, depth);
    active.pop_back();
}
} // namespace

std::vector<directive> parse_config(const fs::path& file)
{
    return parse_config(file, {});
}

std::vector<directive> parse_config(const fs::path& file, std::string_view globals,
                                    std::vector<std::pair<fs::path, std::string>>* dump)
{
    const auto path = fs::absolute(file);
    if (dump)
    {
        dump->clear();
    }
    loader files{path.parent_path(), dump, {}, {}};
    std::vector<directive> result;
    files.load({.file = path, .line = 1}, path, result, 0, globals);
    return result;
}
} // namespace pacend
