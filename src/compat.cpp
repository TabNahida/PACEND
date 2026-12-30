#include "compat.hpp"
#include "access_log.hpp"
#include "master.hpp"

#include <pace/version.hpp>

#include <cerrno>
#include <charconv>
#include <fcntl.h>
#include <grp.h>
#include <iostream>
#include <limits>
#include <pwd.h>
#include <set>
#include <sys/resource.h>
#include <system_error>
#include <unistd.h>

namespace pacend
{
namespace
{
namespace fs = std::filesystem;
struct arguments
{
    fs::path prefix = PACEND_NGINX_PREFIX;
    fs::path file = PACEND_NGINX_CONF;
    std::string globals, signal, error;
    compatibility compat;
    bool test{}, dump{}, quiet{}, help{}, version{}, verbose{};

    arguments(int argc, char** argv)
    {
        for (int i = 1; i < argc; ++i)
        {
            if (compat.parse(i, argc, argv))
            {
                continue;
            }
            std::string_view flags = argv[i];
            if (!flags.starts_with('-') || flags.size() == 1)
            {
                throw std::invalid_argument("expected an nginx option, got " + std::string(flags));
            }
            flags.remove_prefix(1);
            while (!flags.empty())
            {
                const char option = flags.front();
                flags.remove_prefix(1);
                auto value = [&]() -> std::string
                {
                    if (!flags.empty())
                    {
                        return std::string(std::exchange(flags, {}));
                    }
                    if (++i >= argc)
                    {
                        throw std::invalid_argument(std::string("missing argument for -") + option);
                    }
                    return argv[i];
                };
                switch (option)
                {
                case '?':
                case 'h':
                    help = true;
                    break;
                case 'v':
                    version = true;
                    break;
                case 'V':
                    verbose = version = true;
                    break;
                case 't':
                    test = true;
                    break;
                case 'T':
                    test = dump = true;
                    break;
                case 'q':
                    quiet = true;
                    break;
                case 'p':
                    prefix = value();
                    break;
                case 'c':
                    file = value();
                    break;
                case 'g':
                    globals = value();
                    break;
                case 'e':
                    error = value();
                    break;
                case 's':
                    signal = value();
                    break;
                default:
                    throw std::invalid_argument(std::string("unknown option -") + option);
                }
            }
        }
        if (test && !signal.empty())
        {
            throw std::invalid_argument("-s cannot be combined with -t or -T");
        }
        prefix = fs::absolute(prefix);
        file = prefix / file;
    }
};

using sources = std::vector<std::pair<fs::path, std::string>>;

template <typename T> T integer(const directive& d, T min, T max)
{
    const auto& s = d.args.front();
    T result{};
    auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), result);
    if (ec != std::errc{} || ptr != s.data() + s.size() || result < min || result > max)
    {
        fail(d, "invalid " + d.name);
    }
    return result;
}

// Process changes run only in the freshly forked worker. Keep the master's credentials.
struct worker_settings
{
    std::string username;
    uid_t uid{};
    gid_t gid{};
    std::optional<rlim_t> nofile;
    std::optional<int> priority;
    fs::path directory;

    void user(const directive& d, const compatibility& compat)
    {
        if (::geteuid() != 0)
        {
            compat.difference(d, compat_level::policy, "unprivileged master cannot change worker identity");
            return;
        }
        username = d.args[0];
        const auto* account = ::getpwnam(username.c_str());
        if (!account)
        {
            fail(d, "unknown worker user " + username);
        }
        uid = account->pw_uid;
        const auto& groupname = d.args.size() > 1 ? d.args[1] : username;
        const auto* group = ::getgrnam(groupname.c_str());
        if (!group)
        {
            fail(d, "unknown worker group " + groupname);
        }
        gid = group->gr_gid;
    }

    void apply_limits() const
    {
        if (nofile)
        {
            rlimit limit{};
            if (::getrlimit(RLIMIT_NOFILE, &limit))
            {
                throw std::system_error(errno, std::generic_category(), "getrlimit");
            }
            limit.rlim_cur = *nofile;
            if (*nofile > limit.rlim_max)
            {
                limit.rlim_max = *nofile;
            }
            if (::setrlimit(RLIMIT_NOFILE, &limit))
            {
                throw std::system_error(errno, std::generic_category(), "worker_rlimit_nofile");
            }
        }
        if (priority && ::setpriority(PRIO_PROCESS, 0, *priority))
        {
            throw std::system_error(errno, std::generic_category(), "worker_priority");
        }
    }

    void enter_worker() const
    {
        if (!username.empty())
        {
            if (::initgroups(username.c_str(), gid) || ::setgid(gid) || ::setuid(uid))
            {
                throw std::system_error(errno, std::generic_category(), "changing worker credentials");
            }
            if (::geteuid() != uid || ::getegid() != gid)
            {
                throw std::runtime_error("failed to change worker credentials");
            }
        }
        if (!directory.empty() && ::chdir(directory.c_str()))
        {
            throw std::system_error(errno, std::generic_category(), "working_directory");
        }
    }
};

struct plan
{
    std::vector<directive> tree;
    fs::path pid, error;
    bool daemon = true;
    worker_settings worker;
    std::shared_ptr<access_sink> access;

    explicit plan(const arguments& args, sources* dump = nullptr)
        : tree(parse_config(args.file, args.globals, dump)), pid(args.prefix / PACEND_NGINX_PID),
          error(PACEND_NGINX_ERROR)
    {
        std::set<std::string> seen;
        std::erase_if(tree,
                      [&](const directive& d)
                      {
                          if (d.name != "pid" && d.name != "daemon" && d.name != "error_log" &&
                              d.name != "master_process" && d.name != "user" && d.name != "worker_priority" &&
                              d.name != "worker_rlimit_nofile" && d.name != "working_directory")
                          {
                              return false;
                          }

                          if (!seen.insert(d.name).second || d.block || d.args.empty() ||
                              d.args.size() > ((d.name == "error_log" || d.name == "user") ? 2u : 1u) ||
                              d.args.front().empty() || d.args.back().empty())
                          {
                              fail(d, "invalid or repeated " + d.name);
                          }
                          const auto& value = d.args[0];

                          if (d.name == "user")
                          {
                              // A control client only locates the PID. The master validates
                              // the new worker identity with its own privileges on reload.
                              if (args.signal.empty())
                              {
                                  worker.user(d, args.compat);
                              }
                          }
                          else if (d.name == "worker_priority")
                          {
                              worker.priority = integer<int>(d, -20, 20);
                          }
                          else if (d.name == "worker_rlimit_nofile")
                          {
                              worker.nofile = integer<rlim_t>(d, 1, std::numeric_limits<rlim_t>::max() - 1);
                          }
                          else if (d.name == "working_directory")
                          {
                              worker.directory = args.prefix / value;
                          }
                          else if (d.name == "pid")
                          {
                              pid = args.prefix / value;
                          }
                          else if (d.name == "error_log")
                          {
                              if (value.starts_with("syslog:") || value.starts_with("memory:"))
                              {
                                  fail(d, "expected a file error_log or stderr");
                              }
                              static const std::set<std::string> levels = {"debug", "info", "notice", "warn",
                                                                           "error", "crit", "alert",  "emerg"};
                              if (d.args.size() == 2 && !levels.contains(d.args[1]))
                              {
                                  fail(d, "unknown error_log level");
                              }
                              if (d.args.size() == 2 && args.signal.empty())
                              {
                                  args.compat.difference(d, compat_level::behavior,
                                                         "the log destination is used without severity filtering");
                              }
                              error = value;
                          }
                          else if (d.name == "daemon")
                          {
                              if (value != "on" && value != "off")
                              {
                                  fail(d, "expected daemon on or off");
                              }
                              daemon = value == "on";
                          }
                          else if (value != "on")
                          {
                              fail(d, "master_process off is not supported");
                          }
                          return true;
                      });
        if (!args.error.empty() && !seen.contains("error_log"))
        {
            error = args.error;
        }
        if (error == "stderr")
        {
            error.clear();
        }
        else
        {
            error = args.prefix / error;
        }
        access = access_log(tree, args.prefix, PACEND_NGINX_ACCESS);
    }

    server build(const arguments& args) const
    {
        return configure(tree, args.file, args.prefix, args.compat, true, access);
    }
};

void redirect_errors(const fs::path& file)
{
    if (file.empty())
    {
        return;
    }
    int fd = ::open(file.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    if (fd < 0)
    {
        throw std::system_error(errno, std::generic_category(), file.string());
    }
    if (fd != STDERR_FILENO)
    {
        int result = ::dup2(fd, STDERR_FILENO);
        const int saved = errno;
        ::close(fd);
        if (result < 0)
        {
            throw std::system_error(saved, std::generic_category(), "dup2");
        }
    }
}
} // namespace

int nginx_main(int argc, char** argv)
{
    const arguments args(argc, argv);
    if (args.version || args.help)
    {
        std::cerr << "nginx version: PACEND/" PACEND_VERSION " (PACE/" << pace::version().string << ")\n";
        if (args.help)
        {
            std::cerr << "Usage: nginx [-?hvVtTq] [-p prefix] [-e file] [-c filename] [-g directives] "
                         "[-s stop|quit|reopen|reload]\n"
                      << compatibility::help;
        }
        if (args.verbose)
        {
            std::cerr << "configure arguments: --prefix=" PACEND_NGINX_PREFIX " --conf-path=" PACEND_NGINX_CONF
                         " --pid-path=" PACEND_NGINX_PID " --error-log-path=" PACEND_NGINX_ERROR
                         " --http-log-path=" PACEND_NGINX_ACCESS "\n";
        }
        if (!args.test)
        {
            return 0;
        }
    }

    sources dump;
    std::optional<plan> initial(std::in_place, args, args.dump ? &dump : nullptr);
    if (!args.signal.empty())
    {
        if (!signal_master(initial->pid, args.signal))
        {
            throw std::runtime_error("no PACEND master owns " + initial->pid.string());
        }
        return 0;
    }

    // Validate before opening a listener or acquiring the PID file. On HUP, a
    // failed build in the new worker leaves the old PACE generation serving.
    (void)initial->build(args).app.serve();
    if (args.test)
    {
        if (!args.quiet)
        {
            std::cerr << "nginx: configuration file " << args.file.string() << " test is successful (PACEND)\n";
        }
        for (const auto& [path, text] : dump)
        {
            std::cout << "# configuration file " << path.string() << ":\n" << text << '\n';
        }
        return 0;
    }
    auto pid = initial->pid;
    auto error = initial->error;
    auto daemon = initial->daemon;
    initial.reset();
    std::weak_ptr<access_sink> access;
    auto load = [&]
    {
        plan next(args);
        if (next.pid != pid || next.daemon != daemon || next.error != error)
        {
            throw std::runtime_error("changing pid, daemon or error_log requires a restart");
        }
        auto service = next.build(args);
        if (next.access)
        {
            next.access->reopen();
        }
        access = next.access;
        next.worker.apply_limits();
        // PACE binds all listeners and loads the certificates before calling this
        // hook, and only starts serving after it returns. A failed drop aborts startup.
        service.options.on_listening = [worker = std::move(next.worker)](auto) { worker.enter_worker(); };
        return service;
    };
    auto reopen = [&]
    {
        redirect_errors(error);
        if (auto sink = access.lock())
        {
            sink->reopen();
        }
    };
    return supervise(pid, daemon, load, reopen);
}
} // namespace pacend
