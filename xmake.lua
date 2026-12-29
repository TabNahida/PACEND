set_project("pacend")
local version = "0.1.0-alpha"
set_version(version)
set_xmakever("3.0.0")
set_languages("cxx23")
set_warnings("allextra")
add_rules("mode.debug", "mode.release", "mode.releasedbg")

local default_profile = is_plat("windows") and "full" or "integrated"
option("gateway_profile", {default = default_profile, values = {"integrated", "minimal", "full"},
    showmenu = true, description = "Integrated server or standalone TOML gateway (minimal HTTP/1 or full)"})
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

-- The gateway consumes installed PACE libraries. TOML stays in PACEND.
local gateway = get_config("gateway_profile") or default_profile
local integrated = gateway == "integrated"
local full = gateway ~= "minimal"
if is_plat("windows") then
    assert(not integrated, "Native Windows supports --gateway_profile=full or --gateway_profile=minimal")
    set_encodings("utf-8")
    set_runtimes(is_mode("debug") and "MTd" or "MT")
end
local pace_revision = "1.4.1"
add_requires("tab-repo@pace " .. pace_revision, {alias = "pace", configs = {
    cxxstandard = "cxx23", dns = full, tls = full, http2 = full, http3 = full,
    http_client = false, webtransport = false, websocket = false,
    lto = lto or nil, cxxflags = pace_flags, ldflags = profile,
}})
add_requires("glaze v9.1.0")
if integrated then
    -- Keep release binaries independent of Homebrew and distro-specific PCRE2/LuaJIT.
    add_requires("pcre2 10.50", {system = false, configs = {shared = false}})
    -- A release sysroot must not pick up the build host's zlib headers or binary.
    if is_plat("linux") and is_mode("release") then
        add_requires("zlib", {system = false, configs = {shared = false}})
    else
        add_requires("zlib")
    end
end
if integrated and has_config("lua") then
    includes("xmake/luajit.lua")
    add_requires("pacend-luajit 2.1.20260109", {alias = "luajit", system = false})
end

local use_mimalloc = integrated and is_plat("linux") and is_mode("release") and has_config("mimalloc")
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
    add_files("src/gateway/cli.cpp", "src/gateway/observe.cpp")
    add_packages("pace", "glaze")
    configure_server()
    add_defines('PACEND_VERSION="' .. version .. '"')
    for _, sample in ipairs({"pace", "static"}) do
        add_tests("gateway_" .. sample, {runargs = {"check", "-c", path.join(os.projectdir(), "gateway", sample .. ".toml")}})
    end
    if not integrated then
        set_basename("paced")
        add_files("src/gateway/standalone.cpp")
        add_defines("PACEND_GATEWAY_ONLY")
    else
        add_files("src/*.cpp")
        add_packages("pcre2", "zlib")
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
    end
target_end()

if not integrated then return end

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

if integrated and has_config("nginx_compat") then
    includes("xmake/compat.lua")
end
