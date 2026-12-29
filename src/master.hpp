#pragma once

#include "server.hpp"

#include <filesystem>
#include <functional>
#include <string_view>

namespace pacend
{
// load runs in each new child. reopen runs in the master at startup, then in
// both processes on USR1 without reparsing a possibly edited configuration.
int supervise(const std::filesystem::path& pid, bool daemonize, const std::function<server()>& load,
              const std::function<void()>& reopen = {});
bool signal_master(const std::filesystem::path& pid, std::string_view command);
} // namespace pacend
