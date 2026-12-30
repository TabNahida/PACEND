#include "lua_handler.hpp"
#include "error_log.hpp"
#include "lua_json.hpp"

#include <lua.hpp>

#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace pacend
{
namespace
{
using namespace pace::http;
using namespace std::literals;

// Keep Lua conventions (multiple values, tables, pcall, etc.) on the Lua side.
// Only materialize headers, query arguments and request body if a script asks for them.
constexpr auto bootstrap = R"lua(
local var, get_headers, edit_header = ...
local function add(t, k, v)
    local prev = t[k]
    if prev == nil then t[k] = v
    elseif type(prev) == 'table' then prev[#prev + 1] = v
    else t[k] = {prev, v} end
end

local function unescape(s)
    return (s:gsub('+', ' '):gsub('%%(%x%x)', function(hex)
        return string.char(tonumber(hex, 16))
    end))
end

local function parse_args(args, limit)
    local result, count = {}, 0
    limit = limit or 100
    for item in (args or ''):gmatch('[^&]+') do
        if limit > 0 and count >= limit then return result, 'truncated' end
        local sep = item:find('=', 1, true)
        local key = unescape(sep and item:sub(1, sep - 1) or item)
        if key ~= '' then add(result, key, not sep or unescape(item:sub(sep + 1))) end
        count = count + 1
    end
    return result
end

local managed = {['content-length']=true, ['transfer-encoding']=true, connection=true,
                 ['keep-alive']=true, ['proxy-connection']=true, trailer=true, upgrade=true, te=true}
local function field(name, value)
    assert(type(name) == 'string' and name:match("^[A-Za-z0-9!#$%%&'*+.^_`|~-]+$"), 'invalid HTTP field name')
    assert(not managed[name:lower()], 'cannot edit protocol-managed field')
    if value ~= nil then
        assert(type(value) == 'string' or type(value) == 'number', 'invalid HTTP field value')
        value = tostring(value)
        assert(not value:find('[%z\1-\8\10-\31\127]'), 'invalid HTTP field value')
    end
    return value
end

local function set_header(name, value)
    local checked = field(name, value)
    assert(name:lower() ~= 'host', 'cannot change request authority')
    edit_header(name, checked)
end

local function header_key(k) return (k:lower():gsub('_', '-')) end
local header_lookup = {__index=function(t, k) return rawget(t, header_key(k)) end}
local req = {
    get_method = function() return var('request_method') end,
    read_body = function() end, -- PACE has already buffered the body.
    get_body_data = function() return var('request_body') end,
    get_headers = function(limit, raw)
        local fields, truncated = get_headers(limit or 100)
        local result = {}
        for i = 1, #fields, 2 do
            local name = fields[i]
            add(result, raw and name or name:lower(), fields[i+1])
        end
        if not raw then setmetatable(result, header_lookup) end
        return result, truncated
    end,
    set_header = set_header,
    clear_header = function(name) set_header(name, nil) end,
    get_uri_args = function(limit) return parse_args(var('args'), limit) end,
    get_post_args = function(limit) return parse_args(var('request_body'), limit) end,
}

local constants = {OK=0, HTTP_OK=200, HTTP_CREATED=201, HTTP_NO_CONTENT=204,
    HTTP_MOVED_PERMANENTLY=301, HTTP_MOVED_TEMPORARILY=302, HTTP_BAD_REQUEST=400,
    HTTP_UNAUTHORIZED=401, HTTP_FORBIDDEN=403, HTTP_NOT_FOUND=404, HTTP_NOT_ALLOWED=405,
    HTTP_TOO_MANY_REQUESTS=429, HTTP_INTERNAL_SERVER_ERROR=500, HTTP_SERVICE_UNAVAILABLE=503}
local defaults, variables, methods = {__index=constants}, {__index=function(_, k) return var(k) end}, {__index=req}
local globals = {__index=_G}
local stop, done = {}, {}

local function invoke(code, ngx)
    local env = setmetatable({ngx=ngx}, globals)
    env._G = env
    setfenv(code, env)
    local ok, err = pcall(code)
    setfenv(code, _G)
    if ok or err == done then return true end
    if err == stop then return false end
    error(err, 0)
end

return function(code, before)
    local fields, body = {}, nil
    local ngx = setmetatable({
        ctx={}, status=200, var=setmetatable({}, variables), req=setmetatable({}, methods),
        header=setmetatable({}, {
            __index=function(_, k) return fields[header_key(k)] end,
            __newindex=function(_, k, v)
                k = header_key(k)
                fields[k] = field(k, v)
            end
        }),
    }, defaults)

    local function append(v)
        if type(v) == 'table' then
            for i=1,#v do append(v[i]) end
        else body[#body+1] = tostring(v) end
    end
    function ngx.print(...)
        body = body or {}
        for i=1,select('#', ...) do append((select(i, ...))) end
        return 1
    end
    function ngx.say(...)
        ngx.print(...)
        body[#body+1] = '\n'
        return 1
    end
    function ngx.exit(status)
        if status == 0 then error(done, 0) end
        ngx.status = status
        error(stop, 0)
    end
    function ngx.redirect(uri, status)
        ngx.header.Location = uri
        return ngx.exit(status or 302)
    end

    local ok = not before or (invoke(before, ngx) and not body)
    if ok then ok = invoke(code, ngx) end
    local status = tonumber(ngx.status)
    assert(status and status >= 200 and status <= 599 and status % 1 == 0, 'invalid HTTP status')
    return status, fields, body and table.concat(body), ok
end
)lua"sv;

struct exchange
{
    const request& req;
    std::string_view uri;
    header_map* edits;
    std::optional<header_map> local{};

    const header_map& headers() const
    {
        return local ? *local : req.headers;
    }
};

// The synchronous Lua call cannot yield onto another worker. No Lua object retains
// a pointer to a request, even when a user module keeps a reference to an API function.
thread_local exchange* active{};

std::string_view string_at(lua_State* L, int index)
{
    std::size_t len;
    const char* data = lua_tolstring(L, index, &len);
    if (!data)
    {
        throw std::runtime_error("invalid Lua response");
    }
    return {data, len};
}

int push(lua_State* L, std::string_view value)
{
    lua_pushlstring(L, value.data(), value.size());
    return 1;
}

int variable(lua_State* L)
{
    if (!active)
    {
        return luaL_error(L, "no active request");
    }
    luaL_checktype(L, 1, LUA_TSTRING);
    const auto key = string_at(L, 1);
    const auto& req = active->req;
    if (key == "uri")
    {
        return push(L, active->uri);
    }
    if (key == "request_uri")
    {
        return push(L, req.target);
    }
    if (key == "request_method")
    {
        return push(L, req.method);
    }
    if (key == "request_body" && !req.body.empty())
    {
        return push(L, req.body);
    }
    if (key == "scheme")
    {
        return push(L, req.connection && req.connection->secure ? "https" : "http");
    }
    if (key == "remote_addr" && req.connection && req.connection->peer)
    {
        return push(L, req.connection->peer->address);
    }
    if (key == "host")
    {
        auto host = req.header("host");
        const auto bracket = host.find(']');
        host = host.substr(0, bracket == host.npos ? host.find(':') : bracket + 1);
        if (host.ends_with('.'))
        {
            host.remove_suffix(1);
        }
        return push(L, pace::ascii::to_lower(std::string(host)));
    }
    if (key.starts_with("http_"))
    {
        std::string field(key.substr(5));
        std::replace(field.begin(), field.end(), '_', '-');
        const auto& headers = active->headers();
        if (const auto* found = headers.find(field); found != headers.end())
        {
            return push(L, found->value);
        }
    }
    const auto query = req.target.find('?');
    if (query != req.target.npos)
    {
        auto args = std::string_view(req.target).substr(query + 1);
        if (key == "args" || key == "query_string")
        {
            return push(L, args);
        }
        if (key.starts_with("arg_"))
        {
            while (!args.empty())
            {
                const auto end = args.find('&');
                const auto item = args.substr(0, end);
                const auto sep = item.find('=');
                if (sep != item.npos && pace::ascii::iequals(item.substr(0, sep), key.substr(4)))
                {
                    return push(L, item.substr(sep + 1));
                }
                if (end == args.npos)
                {
                    break;
                }
                args.remove_prefix(end + 1);
            }
        }
    }
    lua_pushnil(L);
    return 1;
}

int get_headers(lua_State* L)
{
    if (!active)
    {
        return luaL_error(L, "no active request");
    }
    const auto& headers = active->headers();
    const auto limit = luaL_checkinteger(L, 1);
    const auto size = limit > 0 ? std::min(headers.size(), static_cast<std::size_t>(limit)) : headers.size();
    lua_createtable(L, static_cast<int>(2 * size), 0);
    int index = 0;
    for (std::size_t i = 0; i < size; ++i)
    {
        push(L, headers[i].name);
        lua_rawseti(L, -2, ++index);
        push(L, headers[i].value);
        lua_rawseti(L, -2, ++index);
    }
    if (size == headers.size())
    {
        return 1;
    }
    lua_pushliteral(L, "truncated");
    return 2;
}

int edit_header(lua_State* L)
{
    if (!active)
    {
        return luaL_error(L, "no active request");
    }
    const auto name = string_at(L, 1);
    if (!active->edits)
    {
        active->edits = &active->local.emplace(active->req.headers);
    }
    active->edits->erase_if([name](const auto& field) { return pace::ascii::iequals(field.name, name); });
    if (!lua_isnil(L, 2))
    {
        active->edits->push_back({std::string(name), std::string(string_at(L, 2))});
    }
    return 0;
}

using state = std::unique_ptr<lua_State, decltype(&lua_close)>;

state new_state()
{
    state vm(luaL_newstate(), lua_close);
    if (!vm)
    {
        throw std::bad_alloc();
    }
    return vm;
}

void check(lua_State* L, int result)
{
    if (result != 0)
    {
        auto message = lua_tostring(L, -1);
        throw std::runtime_error(message ? message : "Lua error");
    }
}

void load(lua_State* L, std::string_view source, const char* name)
{
    check(L, luaL_loadbufferx(L, source.data(), source.size(), name, "t"));
}

state new_worker()
{
    auto vm = new_state();
    auto* L = vm.get();
    luaL_openlibs(L);
    register_lua_json(L);
    load(L, bootstrap, "=pacend");
    lua_pushcfunction(L, variable);
    lua_pushcfunction(L, get_headers);
    lua_pushcfunction(L, edit_header);
    check(L, lua_pcall(L, 3, 1, 0)); // Keep the runner at stack index 1.
    return vm;
}
} // namespace

struct lua_handler::script
{
    std::string source;
    std::string name;
};

lua_handler::lua_handler(std::string source, std::string chunk_name)
    : script_(std::make_shared<script>(std::move(source), std::move(chunk_name)))
{
    load(new_state().get(), script_->source, script_->name.c_str());
}

std::optional<pace::http::response> lua_handler::run(const request& req, std::string_view uri,
                                                     std::string_view default_type, header_map* edits,
                                                     const lua_handler* before) const
{
    try
    {
        thread_local auto vm = new_worker();
        thread_local std::unordered_map<std::shared_ptr<const script>, int> chunks;
        auto* L = vm.get();
        exchange current{req, uri, edits};
        struct cleanup
        {
            lua_State* L;
            ~cleanup()
            {
                active = nullptr;
                lua_settop(L, 1);
            }
        } guard{L};

        auto push_chunk = [L](const std::shared_ptr<const script>& chunk)
        {
            auto it = chunks.find(chunk);
            if (it == chunks.end())
            {
                load(L, chunk->source, chunk->name.c_str());
                it = chunks.emplace(chunk, luaL_ref(L, LUA_REGISTRYINDEX)).first;
            }
            lua_rawgeti(L, LUA_REGISTRYINDEX, it->second);
        };
        lua_pushvalue(L, 1);
        push_chunk(script_);
        if (before)
        {
            push_chunk(before->script_);
        }
        active = &current;
        check(L, lua_pcall(L, before ? 2 : 1, 4, 0));
        // Stack: runner, status, fields, body (nil if silent), may continue.
        const bool access_only = edits && !before;
        if (access_only && lua_isnil(L, 4) && lua_toboolean(L, 5))
        {
            return std::nullopt;
        }

        response out{.status = static_cast<unsigned>(lua_tointeger(L, 2)), .content_type = std::string(default_type)};
        if (!lua_isnil(L, 4))
        {
            out.body = string_at(L, 4);
        }
        lua_pushnil(L);
        while (lua_next(L, 3))
        {
            const auto name = string_at(L, -2);
            const auto value = string_at(L, -1);
            if (name == "content-type")
            {
                out.content_type = value;
            }
            else
            {
                out.headers.push_back({std::string(name), std::string(value)});
            }
            lua_pop(L, 1);
        }
        return out;
    }
    catch (const std::exception& e)
    {
        if (log_enabled(severity::error))
        {
            std::fprintf(stderr, "pacend: %s%s%s: %s\n", before ? before->script_->name.c_str() : "",
                         before ? " -> " : "", script_->name.c_str(), e.what());
        }
        return text("Internal Server Error\n", 500);
    }
}

pace::http::response lua_handler::operator()(const request& req, std::string_view uri, std::string_view type) const
{
    return std::move(*run(req, uri, type, nullptr));
}

std::optional<pace::http::response> lua_handler::access(request& req, std::string_view uri, std::string_view type) const
{
    return run(req, uri, type, &req.headers);
}

pace::http::response lua_handler::with_access(const lua_handler& before, request& req, std::string_view uri,
                                              std::string_view type) const
{
    return std::move(*run(req, uri, type, &req.headers, &before));
}
} // namespace pacend
