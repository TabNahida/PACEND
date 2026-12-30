#include "server.hpp"

#if defined(__linux__) || defined(__FreeBSD__)
#include <cerrno>
#include <system_error>
#ifdef __FreeBSD__
#include <sys/cpuset.h>
#include <sys/param.h>
#else
#include <sched.h>
#endif
#endif

namespace pacend
{
#if defined(__linux__) || defined(__FreeBSD__)
namespace
{
#ifdef __FreeBSD__
using cpu_mask = cpuset_t;
int read_mask(cpu_mask& mask)
{
    return cpuset_getaffinity(CPU_LEVEL_WHICH, CPU_WHICH_TID, -1, sizeof(mask), &mask);
}
int bind_mask(cpu_mask& mask)
{
    return cpuset_setaffinity(CPU_LEVEL_WHICH, CPU_WHICH_TID, -1, sizeof(mask), &mask);
}
#else
using cpu_mask = cpu_set_t;
int read_mask(cpu_mask& mask)
{
    return sched_getaffinity(0, sizeof(mask), &mask);
}
int bind_mask(cpu_mask& mask)
{
    return sched_setaffinity(0, sizeof(mask), &mask);
}
#endif

cpu_mask parse_mask(const directive& d, std::string_view value, const cpu_mask& available)
{
    cpu_mask mask{};
    int cpu = 0;
    bool any = false;
    for (auto it = value.rbegin(); it != value.rend(); ++it)
    {
        if (*it == ' ')
        {
            continue;
        }
        if (cpu >= CPU_SETSIZE || (*it != '0' && *it != '1'))
        {
            fail(d, "invalid worker_cpu_affinity mask");
        }
        if (*it == '1')
        {
            if (!CPU_ISSET(cpu, &available))
            {
                fail(d, "worker_cpu_affinity requests unavailable CPU " + std::to_string(cpu));
            }
            CPU_SET(cpu, &mask);
            any = true;
        }
        ++cpu;
    }
    if (!any)
    {
        fail(d, "worker_cpu_affinity needs a nonempty CPU set");
    }
    return mask;
}
} // namespace
#endif

void worker_affinity(const directive& d, const compatibility& compat, pace::http::run_options& options)
{
#if defined(__linux__) || defined(__FreeBSD__)
    (void)compat;
    cpu_mask available{};
    if (read_mask(available) != 0)
    {
        fail(d, "reading CPU affinity: " + std::system_category().message(errno));
    }
    std::vector<cpu_mask> masks;
    if (d.args.front() == "auto")
    {
        if (d.args.size() > 2)
        {
            fail(d, "worker_cpu_affinity auto takes at most one mask");
        }
        if (d.args.size() == 2)
        {
            available = parse_mask(d, d.args.back(), available);
        }
        for (int cpu = 0; cpu < CPU_SETSIZE && masks.size() < options.workers; ++cpu)
        {
            if (CPU_ISSET(cpu, &available))
            {
                auto& mask = masks.emplace_back();
                CPU_SET(cpu, &mask);
            }
        }
        if (masks.empty())
        {
            fail(d, "no CPUs available for worker_cpu_affinity");
        }
    }
    else
    {
        if (d.args.size() != options.workers)
        {
            fail(d, "expected one CPU mask per worker");
        }
        for (const auto& value : d.args)
        {
            masks.push_back(parse_mask(d, value, available));
        }
    }
    // PACE calls this on the worker itself, after the service drops privileges.
    options.on_worker_start = [masks = std::move(masks)](std::size_t index)
    {
        auto mask = masks[index % masks.size()];
        if (bind_mask(mask) != 0)
        {
            throw std::system_error(errno, std::generic_category(), "applying worker_cpu_affinity");
        }
    };
#else
    (void)options;
    if (d.args.size() != 1 || d.args.front() != "auto")
    {
        fail(d, "explicit worker CPU masks are not supported on this platform");
    }
    compat.difference(d, compat_level::tuning, "this platform schedules worker threads without CPU pinning");
#endif
}
} // namespace pacend
