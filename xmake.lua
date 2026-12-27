set_project("pacend")
local version = "0.2.0"
set_version(version)
set_xmakever("3.0.0")
set_languages("cxx23")
set_warnings("allextra")
add_rules("mode.debug", "mode.release", "mode.releasedbg")

option("lua", {default = true, showmenu = true, description = "Enable OpenResty-style LuaJIT handlers"})
option("mimalloc", {default = true, showmenu = true, description = "Use mimalloc in Linux release builds"})
option("pgo_generate", {default = "", showmenu = true, description = "Instrument PACEND and PACE for LLVM PGO (output directory)"})
option("pgo_use")
    set_default("")
    set_showmenu(true)
    set_description("Optimize PACEND and PACE with a merged LLVM .profdata file")
    before_check(function ()
        import("core.project.config")
        local generate = config.get("pgo_generate") or ""
        local use = config.get("pgo_use") or ""
        if generate == "" and use == "" then return end
        assert(generate == "" or use == "", "choose either --pgo_generate or --pgo_use")
        assert(is_mode("release") and is_plat("linux"), "LLVM PGO requires a Linux release build")
        assert(use == "" or os.isfile(use), "missing LLVM profile: " .. use)
    end)
option_end()
option("nginx_compat", {default = false, showmenu = true, description = "Build nginx CLI, master and nginx symlink"})
option("nginx_prefix", {default = "", showmenu = true, description = "Override nginx's compiled-in prefix"})
option("nginx_conf", {default = "", showmenu = true, description = "Override nginx's compiled-in configuration path"})
option("nginx_pid", {default = "", showmenu = true, description = "Default PID file in nginx mode"})
option("nginx_error_log", {default = "", showmenu = true, description = "Default error log in nginx mode"})
option("nginx_access_log", {default = "", showmenu = true, description = "Default access log in nginx mode"})
add_repositories("tab-repo https://github.com/TabNahida/repo-xmake.git")

local generate = get_config("pgo_generate") or ""
local use = get_config("pgo_use") or ""
local profile
if generate ~= "" then
    profile = "-fprofile-generate=" .. path.absolute(generate)
elseif use ~= "" then
    profile = "-fprofile-use=" .. path.absolute(use)
end
local lto = is_mode("release") and (is_plat("macosx") or profile ~= nil)

-- Discard unused library sections at the final link without requiring LTO.
local trim_sections = is_plat("linux") and is_mode("release")
local pace_flags = profile
if trim_sections then
    pace_flags = "-ffunction-sections -fdata-sections" .. (profile and (" " .. profile) or "")
end

-- Only the PACE libraries. The unrelated paced executable and its TOML parser stay disabled.
add_requires("tab-repo@pace 1.3.10", {alias = "pace", configs = {
    cxxstandard = "cxx23", dns = true, tls = true, http2 = true, http3 = true,
    http_client = false, webtransport = false, websocket = false,
    lto = lto or nil, cxxflags = pace_flags, ldflags = profile,
}})
add_requires("glaze v9.1.0", "pcre2", "zlib")
if has_config("lua") then
    add_requires("luajit")
end

local use_mimalloc = is_plat("linux") and is_mode("release") and has_config("mimalloc")
if use_mimalloc then
    add_requires("mimalloc v3.7.2", {system = false, configs = {override = true, shared = false}})
end

local function configure_server()
    if is_mode("release") then
        set_optimize("fastest")
    end
    if trim_sections then
        add_cxxflags("-ffunction-sections", "-fdata-sections")
        add_ldflags("-Wl,--gc-sections")
    end
    if lto then
        set_policy("build.optimization.lto", true)
    end
    if profile then
        add_cxxflags(profile, {force = true})
        add_ldflags(profile, {force = true})
    end
    if use_mimalloc then
        add_packages("mimalloc")
        add_defines("PACEND_MIMALLOC")
        -- Pull the overriding allocator out of the archive even with a static C++ runtime.
        add_ldflags("-Wl,-u,mi_malloc", {force = true})
    end
end

target("pacend")
    set_kind("binary")
    add_files("src/*.cpp")
    add_packages("pace", "glaze", "pcre2", "zlib")
    configure_server()
    add_defines('PACEND_VERSION="' .. version .. '"')
    if not has_config("nginx_compat") then
        remove_files("src/compat.cpp", "src/master.cpp", "src/access_log.cpp")
    end
    if has_config("lua") then
        add_defines("PACEND_LUA")
        add_packages("luajit")
    else
        remove_files("src/lua_*.cpp")
    end
    add_tests("config", {runargs = {"-t", "-c", path.join(os.projectdir(), "conf/nginx.conf")}})
    if has_config("lua") then
        add_tests("openresty", {runargs = {"-t", "-c", path.join(os.projectdir(), "conf/openresty.conf")}})
    end
target_end()

-- Optional control for measuring the cost of PACEND routing over PACE itself.
target("pace_proxy")
    set_kind("binary")
    set_default(false)
    add_files("benchmarks/pace_proxy.cpp")
    add_packages("pace")
    configure_server()
target_end()

target("syntax_tests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("src/syntax.cpp", "tests/syntax.cpp")
    add_tests("default")
target_end()

if has_config("nginx_compat") then
    includes("xmake/compat.lua")
end
