#pragma once

#include "compatibility.hpp"
#include <pace/http/app.hpp>

namespace pacend
{
class access_sink;

struct server
{
    pace::http::app app;
    pace::http::run_options options;
};

void worker_affinity(const directive& d, const compatibility& compat, pace::http::run_options& options);

server configure(const std::vector<directive>& tree, const std::filesystem::path& file,
                 const std::filesystem::path& prefix, const compatibility& compat, bool supervised = false,
                 std::shared_ptr<access_sink> log = {});
} // namespace pacend
