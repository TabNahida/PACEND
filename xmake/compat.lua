target("pacend")
    add_defines("PACEND_COMPAT")
    add_tests("nginx", {runargs = {"--nginx", "-t", "-p", path.join(os.projectdir(), "conf"), "-c", "nginx.conf"}})
    on_load(function (target)
        -- Follow the upstream source distribution by default. A packaged installation
        -- can set its own paths without installing or running another web server.
        local function setting(name, option, default)
            local value = get_config(option)
            if not value or value == "" then value = default end
            if value:find('["\r\n\\]') then raise("Invalid nginx path: %s", value) end
            target:add("defines", 'PACEND_NGINX_' .. name .. '="' .. value .. '"')
        end
        setting("PREFIX", "nginx_prefix", "/usr/local/nginx")
        setting("CONF", "nginx_conf", "conf/nginx.conf")
        setting("PID", "nginx_pid", "logs/nginx.pid")
        setting("ERROR", "nginx_error_log", "logs/error.log")
        setting("ACCESS", "nginx_access_log", "logs/access.log")
    end)
    after_build(function (target)
        os.vrunv("ln", {"-sfn", "pacend", path.join(target:targetdir(), "nginx")})
    end)
target_end()
