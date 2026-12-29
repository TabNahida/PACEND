#include "routes.hpp"

#include <glaze/json/write.hpp>
#include <pace/version.hpp>

namespace pacend
{
std::unique_ptr<gateway::request_observer> status_monitor::start(std::size_t site, const http::request& req)
{
    requests.fetch_add(1, std::memory_order_relaxed);
    return access ? access->start(site, req) : nullptr;
}

struct snapshot
{
    std::string_view pacend, pace;
    std::size_t workers;
    std::uint64_t requests, active, accepted, rejected, quic_active, quic_accepted;
};

http::response status_monitor::report() const
{
    snapshot data{PACEND_VERSION,
                  pace::version().string,
                  workers,
                  requests.load(),
                  connections.active.load(),
                  connections.accepted.load(),
                  connections.rejected.load(),
                  connections.quic_active.load(),
                  connections.quic_accepted.load()};
    return http::json(glz::write_json(data).value());
}
} // namespace pacend
