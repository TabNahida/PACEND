-- Use LuaJIT's own VM generator and platform unwind flags. Both must agree
-- with the C runtime when ngx.exit unwinds through a protected Lua call.
package("pacend-luajit")
    set_homepage("https://luajit.org/")
    set_license("MIT")
    set_urls("https://github.com/LuaJIT/LuaJIT.git")
    add_versions("2.1.20260109", "707c12bf00dafdfd3899b1a6c36435dbbf6c7022")
    add_links("luajit")
    add_syslinks("m", "dl")
    on_install("macosx", "linux", "bsd", function (package)
        local args = {"-C", "src", "-j4", "BUILDMODE=static", "libluajit.a"}
        if package:is_plat("macosx") then
            table.insert(args, "MACOSX_DEPLOYMENT_TARGET=" .. (os.getenv("MACOSX_DEPLOYMENT_TARGET") or "11.0"))
        elseif package:is_plat("bsd") then
            -- LuaJIT defaults to gcc. FreeBSD ships Clang as cc.
            table.insert(args, "CC=cc")
        end
        os.vrunv(package:is_plat("bsd") and "gmake" or "make", args)
        os.cp("src/libluajit.a", package:installdir("lib"))
        for _, header in ipairs({"lua.h", "lua.hpp", "lualib.h", "luaconf.h", "lauxlib.h", "luajit.h"}) do
            os.cp("src/" .. header, package:installdir("include"))
        end
    end)
package_end()
