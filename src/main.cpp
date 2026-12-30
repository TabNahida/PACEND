#include "allocator.hpp"
#include "gateway/cli.hpp"
#include "server.hpp"
#ifdef PACEND_COMPAT
#include "compat.hpp"
#endif

#include <pace/version.hpp>

#include <iostream>
#include <stdexcept>

namespace
{
void usage()
{
    std::cout << "Usage: pacend (check|run) -c FILE.toml | --features | --version\n"
                 "Usage: pacend [-tq] [-p prefix] [-c nginx.conf]\n"
                 "  -t  Validate configuration, files, TLS identities and Lua without binding\n"
                 "  -q  Suppress informational messages\n"
                 "  -p  Resolve relative paths under prefix (default: configuration directory)\n"
                 "  -c  Configuration file (default: conf/nginx.conf)\n"
                 "  -v  Print version\n"
              << pacend::compatibility::help;
}
} // namespace

int main(int argc, char** argv)
{
    try
    {
        pacend::configure_allocator();
#ifdef PACEND_COMPAT
        const auto name = std::filesystem::path(argv[0]).filename();
        if (name == "nginx" || name == "openresty")
        {
            return pacend::nginx_main(argc, argv);
        }
        if (argc > 1 && std::string_view(argv[1]) == "--nginx")
        {
            return pacend::nginx_main(argc - 1, argv + 1);
        }
#endif
        const std::string_view action = argc > 1 ? argv[1] : "";
        if (action == "check" || action == "run" || action == "--features" || action == "--version")
        {
            return pacend::gateway_main(argc, argv);
        }
        pacend::compatibility compat;
        bool check = false, quiet = false;
        std::filesystem::path config = "conf/nginx.conf", prefix;
        for (int i = 1; i < argc; ++i)
        {
            if (compat.parse(i, argc, argv))
            {
                continue;
            }
            const std::string_view arg = argv[i];
            if (arg == "-h" || arg == "--help")
            {
                usage();
                return 0;
            }
            if (arg == "-v" || arg == "-V")
            {
                std::cout << "pacend/" PACEND_VERSION " PACE/" << pace::version().string
#ifdef PACEND_LUA
                          << " LuaJIT"
#endif
                          << '\n';
                return 0;
            }
            if (arg == "-t" || arg == "--check-config" || arg == "-tq" || arg == "-qt")
            {
                check = true;
                quiet |= arg == "-tq" || arg == "-qt";
            }
            else if (arg == "-q")
            {
                quiet = true;
            }
            else if ((arg == "-c" || arg == "--config") && i + 1 < argc)
            {
                config = argv[++i];
            }
            else if (arg == "-p" && i + 1 < argc)
            {
                prefix = std::filesystem::absolute(argv[++i]);
            }
            else
            {
                throw std::invalid_argument("unknown or incomplete option: " + std::string(arg));
            }
        }
        config = std::filesystem::absolute(prefix / config);
        auto daemon = pacend::configure(pacend::parse_config(config), config,
                                        prefix.empty() ? config.parent_path() : prefix, compat);
        if (check)
        {
            // PACE validates synchronously. Its lazy task binds only when resumed.
            (void)daemon.app.serve();
            if (!quiet)
            {
                std::cout << "pacend: configuration " << config << " test is successful\n";
            }
            return 0;
        }
        if (!quiet)
        {
            daemon.options.on_listening = [workers = daemon.options.workers](auto endpoints)
            {
                for (const auto& address : endpoints)
                {
                    std::cerr << "pacend: listening on " << address.address << ':' << address.port << " (" << workers
                              << " workers)\n";
                }
            };
        }
        daemon.options.on_reload = [](std::exception_ptr failure)
        {
            if (failure)
            {
                try
                {
                    std::rethrow_exception(failure);
                }
                catch (const std::exception& e)
                {
                    std::cerr << "pacend: certificate reload failed: " << e.what() << '\n';
                }
            }
        };
        daemon.app.run(daemon.options);
    }
    catch (const std::exception& error)
    {
        std::cerr << "pacend: " << error.what() << '\n';
        return 1;
    }
}
