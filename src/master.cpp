#include "master.hpp"
#include "error_log.hpp"

#include <atomic>
#include <cerrno>
#include <charconv>
#include <cstdio>
#include <fcntl.h>
#include <poll.h>
#include <set>
#include <signal.h>
#include <stdexcept>
#include <sys/stat.h>
#include <sys/wait.h>
#include <system_error>
#include <thread>
#include <unistd.h>

namespace pacend
{
namespace
{
namespace fs = std::filesystem;

[[noreturn]] void failed(const char* action)
{
    throw std::system_error(errno, std::generic_category(), action);
}

struct descriptor
{
    int fd;
    explicit descriptor(int value) : fd(value) {}
    descriptor(const descriptor&) = delete;
    descriptor& operator=(const descriptor&) = delete;
    ~descriptor()
    {
        if (fd >= 0)
        {
            ::close(fd);
        }
    }
};

struct pid_file
{
    const fs::path& path;
    descriptor file;

    explicit pid_file(const fs::path& path)
        : path(path), file{::open(path.c_str(), O_WRONLY | O_CREAT | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0644)}
    {
        if (file.fd < 0)
        {
            failed("opening pid file");
        }
        struct stat info{};
        if (::fstat(file.fd, &info))
        {
            failed("checking pid file");
        }
        if (!S_ISREG(info.st_mode))
        {
            throw std::invalid_argument("expected a regular pid file");
        }
        struct flock lock{};
        lock.l_type = F_WRLCK;
        lock.l_whence = SEEK_SET;
        if (::fcntl(file.fd, F_SETLK, &lock) == -1)
        {
            failed("locking pid file (master already running?)");
        }
        const auto text = std::to_string(::getpid()) + "\n";
        if (::ftruncate(file.fd, 0) || ::write(file.fd, text.data(), text.size()) != ssize_t(text.size()))
        {
            failed("writing pid file");
        }
    }

    ~pid_file()
    {
        // Do not remove a replacement file installed at the same path.
        struct stat ours{}, current{};
        if (!::fstat(file.fd, &ours) && !::lstat(path.c_str(), &current) && ours.st_dev == current.st_dev &&
            ours.st_ino == current.st_ino)
        {
            ::unlink(path.c_str());
        }
    }
};

void ready(int fd)
{
    if (fd < 0)
    {
        return;
    }
    while (::write(fd, "1", 1) == -1 && errno == EINTR)
    {
    }
    ::close(fd);
}

// The same readiness handshake is used for worker replacement and daemon
// startup. A failed child closes the pipe without sending the success byte.
pid_t launch(const std::function<int(int)>& run, bool daemon = false)
{
    int fds[2];
    if (::pipe(fds))
    {
        failed("creating startup pipe");
    }
    descriptor reader{fds[0]};
    const auto child = ::fork();
    if (child == 0)
    {
        ::close(reader.fd);
        try
        {
            ::_exit(run(fds[1]));
        }
        catch (const std::exception& e)
        {
            if (log_enabled(severity::error))
            {
                std::fprintf(stderr, "pacend: %s\n", e.what());
            }
            ::_exit(1);
        }
    }
    const int error = errno;
    ::close(fds[1]);
    if (child < 0)
    {
        throw std::system_error(error, std::generic_category(), "fork");
    }

    pollfd event{reader.fd, POLLIN, 0};
    int result;
    do
    {
        result = ::poll(&event, 1, daemon ? -1 : 30000);
    } while (result < 0 && errno == EINTR);
    if (result > 0)
    {
        char value;
        ssize_t n;
        do
        {
            n = ::read(reader.fd, &value, 1);
        } while (n < 0 && errno == EINTR);
        if (n == 1 && value == '1')
        {
            return child;
        }
    }
    ::kill(child, SIGKILL);
    while (::waitpid(child, nullptr, 0) < 0 && errno == EINTR)
    {
    }
    throw std::runtime_error(result == 0 ? "worker startup timed out" : "startup failed, check error log");
}

void discard(int target)
{
    descriptor null{::open("/dev/null", O_RDWR)};
    if (null.fd < 0 || ::dup2(null.fd, target) < 0)
    {
        failed("redirecting daemon stream");
    }
    if (null.fd == target)
    {
        null.fd = -1;
    }
}

void reopen_logs(const std::function<void()>& reopen)
{
    try
    {
        if (reopen)
        {
            reopen();
        }
    }
    catch (const std::exception& e)
    {
        if (log_enabled(severity::error))
        {
            std::fprintf(stderr, "pacend: reopening logs: %s\n", e.what());
        }
    }
}

int worker(int notice, bool quiet, const std::function<server()>& load, const std::function<void()>& reopen)
{
    // Only the master handles process control. PACE installs its own SIGTERM
    // handler for graceful draining before invoking on_listening.
    sigset_t mask;
    sigemptyset(&mask);
    for (int sig : {SIGUSR1, SIGINT, SIGQUIT, SIGHUP})
    {
        sigaddset(&mask, sig);
    }
    if (::sigprocmask(SIG_SETMASK, &mask, nullptr))
    {
        failed("setting worker signal mask");
    }

    auto service = load();
    // Never retire the previous generation until every worker has successfully
    // applied its CPU affinity. PACE calls on_worker_start after on_listening.
    std::atomic_size_t remaining{service.options.workers};
    const bool wait_for_workers = bool(service.options.on_worker_start);
    if (wait_for_workers)
    {
        service.options.on_worker_start =
            [start = std::move(service.options.on_worker_start), &remaining, notice](auto index)
        {
            start(index);
            if (--remaining == 0)
            {
                ready(notice);
            }
        };
    }
    auto previous = std::move(service.options.on_listening);
    service.options.on_listening = [&](auto endpoints)
    {
        // Drop privileges before starting the log signal thread and reporting readiness.
        if (previous)
        {
            previous(endpoints);
        }
        if (reopen)
        {
            // Wait outside a signal handler so reopening may safely use C++ and the
            // logger's locks. This thread lives until the worker process exits.
            std::thread(
                [reopen]
                {
                    sigset_t logs;
                    sigemptyset(&logs);
                    sigaddset(&logs, SIGUSR1);
                    int sig;
                    while (::sigwait(&logs, &sig) == 0)
                    {
                        reopen_logs(reopen);
                    }
                })
                .detach();
        }
        if (quiet)
        {
            discard(STDERR_FILENO);
        }
        if (!wait_for_workers)
        {
            ready(notice);
        }
    };
    service.app.run(std::move(service.options));
    return 0;
}

int master(int notice, const fs::path& path, const std::function<server()>& load, const std::function<void()>& reopen)
{
    sigset_t signals;
    sigemptyset(&signals);
    for (int sig : {SIGTERM, SIGINT, SIGQUIT, SIGHUP, SIGUSR1, SIGCHLD})
    {
        sigaddset(&signals, sig);
        ::signal(sig, SIG_DFL);
    }
    if (::sigprocmask(SIG_BLOCK, &signals, nullptr))
    {
        failed("blocking master signals");
    }
    // Some systems discard a default-ignored SIGCHLD even when blocked.
    ::signal(SIGCHLD, [](int) {});
    ::signal(SIGPIPE, SIG_IGN);
    const bool quiet = notice >= 0 && !reopen;
    if (notice >= 0)
    {
        if (::setsid() == -1)
        {
            failed("setsid");
        }
        discard(STDIN_FILENO);
        discard(STDOUT_FILENO);
    }
    pid_file owner(path);
    if (reopen)
    {
        reopen();
    }
    auto start = [&]
    {
        return launch(
            [&](int fd)
            {
                ::close(owner.file.fd);
                if (notice >= 0)
                {
                    ::close(notice);
                }
                return worker(fd, quiet, load, reopen);
            });
    };
    auto current = start();
    std::set<pid_t> children{current};
    if (quiet)
    {
        discard(STDERR_FILENO);
    }
    ready(notice);
    notice = -1;

    bool stopping = false;
    int exit_code = 0;
    while (!children.empty())
    {
        int sig;
        const int err = ::sigwait(&signals, &sig);
        if (err == EINTR)
        {
            continue;
        }
        if (err)
        {
            throw std::system_error(err, std::generic_category(), "sigwait");
        }
        if (sig == SIGCHLD)
        {
            // Old generations drain concurrently. Coalesced SIGCHLD may cover
            // several exits, so always reap all completed children.
            int status;
            for (pid_t id; (id = ::waitpid(-1, &status, WNOHANG)) > 0;)
            {
                children.erase(id);
                if (id == current && !stopping)
                {
                    if (log_enabled(severity::alert))
                    {
                        std::fprintf(stderr, "pacend: serving child exited unexpectedly\n");
                    }
                    exit_code = 1;
                    stopping = true;
                }
            }
        }
        else if (sig == SIGUSR1)
        {
            reopen_logs(reopen);
            for (auto id : children)
            {
                ::kill(id, SIGUSR1);
            }
        }
        else if (sig == SIGHUP)
        {
            if (stopping)
            {
                continue;
            }
            try
            {
                auto next = start();
                children.insert(next);
                ::kill(current, SIGTERM);
                current = next;
                if (log_enabled(severity::notice))
                {
                    std::fprintf(stderr, "pacend: configuration reloaded\n");
                }
            }
            catch (const std::exception& e)
            {
                if (log_enabled(severity::error))
                {
                    std::fprintf(stderr, "pacend: reload failed, keeping previous configuration: %s\n", e.what());
                }
            }
        }
        else
        {
            for (auto id : children)
            {
                ::kill(id, stopping ? SIGKILL : SIGTERM);
            }
            stopping = true;
        }
    }
    return exit_code;
}
} // namespace

int supervise(const fs::path& pid, bool daemonize, const std::function<server()>& load,
              const std::function<void()>& reopen)
{
    if (!daemonize)
    {
        return master(-1, pid, load, reopen);
    }
    launch([&](int fd) { return master(fd, pid, load, reopen); }, true);
    return 0;
}

bool signal_master(const fs::path& pid, std::string_view command)
{
    int sig;
    if (command == "reload")
    {
        sig = SIGHUP;
    }
    else if (command == "reopen")
    {
        sig = SIGUSR1;
    }
    else if (command == "stop")
    {
        sig = SIGTERM;
    }
    else if (command == "quit")
    {
        sig = SIGQUIT;
    }
    else
    {
        throw std::invalid_argument("expected reload, reopen, stop or quit");
    }

    descriptor file{::open(pid.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK)};
    if (file.fd < 0)
    {
        if (errno == ENOENT)
        {
            return false;
        }
        failed("opening pid file");
    }
    // A plain pid is not enough: signal only the process owning our write
    // lock. A stale file or an original nginx pid is left to the caller.
    struct flock lock{};
    lock.l_type = F_RDLCK;
    lock.l_whence = SEEK_SET;
    if (::fcntl(file.fd, F_GETLK, &lock) == -1)
    {
        failed("checking pid lock");
    }
    if (lock.l_type != F_WRLCK || lock.l_pid <= 0)
    {
        return false;
    }
    char buffer[32];
    auto n = ::read(file.fd, buffer, sizeof(buffer));
    if (n < 0)
    {
        failed("reading pid file");
    }
    if (n && buffer[n - 1] == '\n')
    {
        --n;
    }
    pid_t owner{};
    auto [end, ec] = std::from_chars(buffer, buffer + n, owner);
    if (ec != std::errc{} || end != buffer + n || owner != lock.l_pid)
    {
        return false;
    }
    if (::kill(owner, sig) < 0)
    {
        if (errno == ESRCH)
        {
            return false;
        }
        failed("signalling master");
    }
    return true;
}
} // namespace pacend
