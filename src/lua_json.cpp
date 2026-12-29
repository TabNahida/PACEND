#include "lua_json.hpp"

#include <glaze/json/generic.hpp>
#include <glaze/json/read.hpp>
#include <lua.hpp>

#include <algorithm>
#include <cmath>
#include <exception>
#include <string>
#include <string_view>

namespace pacend
{
namespace
{
using json = glz::generic;
constexpr int depth_limit = 64;
constexpr auto array_mt = "pacend.cjson.array";

struct write_options : glz::opts
{
    bool escape_control_characters = true;
};

struct conversion_error
{
    const char* message;
};

std::string_view string_at(lua_State* L, int index)
{
    std::size_t n;
    auto data = lua_tolstring(L, index, &n);
    return {data, n};
}

// Only raw table access. Never call a Lua metamethod while building the C++ tree.
json from_lua(lua_State* L, int index, int depth)
{
    switch (lua_type(L, index))
    {
    case LUA_TNIL:
        return nullptr;
    case LUA_TLIGHTUSERDATA:
        if (!lua_touserdata(L, index))
        {
            return nullptr;
        }
        throw conversion_error{"expected cjson.null"};
    case LUA_TBOOLEAN:
        return lua_toboolean(L, index) != 0;
    case LUA_TNUMBER:
        if (!std::isfinite(lua_tonumber(L, index)))
        {
            throw conversion_error{"non-finite number"};
        }
        return lua_tonumber(L, index);
    case LUA_TSTRING:
        return string_at(L, index);
    case LUA_TTABLE:
        break;
    default:
        throw conversion_error{"unsupported JSON value"};
    }
    if (depth >= depth_limit)
    {
        throw conversion_error{"JSON nesting limit exceeded"};
    }

    json result = json::object_t{};
    int count = 0;
    double largest = 0;
    lua_pushnil(L);
    while (lua_next(L, index))
    {
        if (lua_type(L, -2) == LUA_TNUMBER)
        {
            const auto key = lua_tonumber(L, -2);
            if (key < 1 || key != std::trunc(key))
            {
                throw conversion_error{"invalid array index"};
            }
            largest = std::max(largest, key);
            ++count;
        }
        else if (lua_type(L, -2) == LUA_TSTRING)
        {
            result[string_at(L, -2)] = from_lua(L, lua_gettop(L), depth + 1);
        }
        else
        {
            throw conversion_error{"expected string key or array index"};
        }
        lua_pop(L, 1);
    }
    if (count != largest || (count && !result.get_object().empty()))
    {
        throw conversion_error{"sparse or mixed table"};
    }

    // Plain {} is an object. Preserve decoded [] even though it has no numeric keys.
    if (!count)
    {
        if (!result.get_object().empty() || !lua_getmetatable(L, index))
        {
            return result;
        }
        luaL_getmetatable(L, array_mt);
        const bool array = lua_rawequal(L, -1, -2);
        lua_pop(L, 2);
        if (!array)
        {
            return result;
        }
    }
    auto& values = result.data.emplace<json::array_t>();
    values.reserve(count);
    for (int i = 1; i <= count; ++i)
    {
        lua_rawgeti(L, index, i);
        values.push_back(from_lua(L, lua_gettop(L), depth + 1));
        lua_pop(L, 1);
    }
    return result;
}

void to_lua(lua_State* L, const json& value, int depth)
{
    if (value.is_null())
    {
        lua_pushlightuserdata(L, nullptr);
    }
    else if (value.is_boolean())
    {
        lua_pushboolean(L, value.get<bool>());
    }
    else if (value.is_number())
    {
        if (!std::isfinite(value.get_number()))
        {
            luaL_error(L, "non-finite number");
        }
        lua_pushnumber(L, value.get_number());
    }
    else if (value.is_string())
    {
        lua_pushlstring(L, value.get_string().data(), value.get_string().size());
    }
    else if (depth >= depth_limit)
    {
        luaL_error(L, "JSON nesting limit exceeded");
    }
    else if (value.is_array())
    {
        lua_createtable(L, static_cast<int>(value.get_array().size()), 0);
        luaL_getmetatable(L, array_mt);
        lua_setmetatable(L, -2);
        int i = 0;
        for (auto& element : value.get_array())
        {
            to_lua(L, element, depth + 1);
            lua_rawseti(L, -2, ++i);
        }
    }
    else
    {
        lua_createtable(L, 0, static_cast<int>(value.get_object().size()));
        for (auto& [key, element] : value.get_object())
        {
            lua_pushlstring(L, key.data(), key.size());
            to_lua(L, element, depth + 1);
            lua_rawset(L, -3);
        }
    }
}

int push_result(lua_State* L)
{
    luaL_checkstack(L, 2 * depth_limit + 4, "JSON nesting");
    to_lua(L, *static_cast<json*>(lua_touserdata(L, 1)), 0);
    return 1;
}

template <bool Encode> int convert(lua_State* L)
{
    const bool safe = lua_toboolean(L, lua_upvalueindex(1));
    const char* error = nullptr;
    const int args = lua_gettop(L);
    lua_pushcfunction(L, push_result);
    try
    {
        if (args != 1)
        {
            throw conversion_error{"expected one argument"};
        }
        json result;
        if constexpr (Encode)
        {
            if (!lua_checkstack(L, 2 * depth_limit + 4))
            {
                throw conversion_error{"insufficient Lua stack"};
            }
            auto& out = result.data.emplace<std::string>();
            if (glz::write<write_options{{.skip_null_members = false}}>(from_lua(L, 1, 0), out) ||
                !glz::validate_utf8(out.data(), out.size()))
            {
                throw conversion_error{"invalid JSON value"};
            }
        }
        else if (lua_type(L, 1) != LUA_TSTRING || glz::read<glz::opts_validate{}>(result, string_at(L, 1)))
        {
            throw conversion_error{"invalid JSON input"};
        }

        // Protect allocating Lua calls so a Lua error cannot jump over the C++ destructor.
        lua_pushlightuserdata(L, &result);
        if (lua_pcall(L, 1, 1, 0) == 0)
        {
            return 1;
        }
    }
    catch (const conversion_error& e)
    {
        error = e.message;
    }
    catch (const std::exception&)
    {
        error = "JSON conversion failed";
    }
    if (error)
    {
        lua_pushstring(L, error);
    }
    if (!safe)
    {
        return lua_error(L);
    }
    lua_pushnil(L);
    lua_insert(L, -2);
    return 2;
}
} // namespace

void register_lua_json(lua_State* L)
{
    luaL_newmetatable(L, array_mt);
    lua_getfield(L, LUA_REGISTRYINDEX, "_LOADED");
    for (bool safe : {false, true})
    {
        lua_createtable(L, 0, 4);
        lua_pushboolean(L, safe);
        lua_pushcclosure(L, convert<true>, 1);
        lua_setfield(L, -2, "encode");
        lua_pushboolean(L, safe);
        lua_pushcclosure(L, convert<false>, 1);
        lua_setfield(L, -2, "decode");
        lua_pushlightuserdata(L, nullptr);
        lua_setfield(L, -2, "null");
        lua_pushvalue(L, -3);
        lua_setfield(L, -2, "array_mt");
        lua_setfield(L, -2, safe ? "cjson.safe" : "cjson");
    }
    lua_pop(L, 2);
}
} // namespace pacend
