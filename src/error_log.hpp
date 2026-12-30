#pragma once

#include <array>
#include <string_view>

namespace pacend
{
enum class severity
{
    debug,
    info,
    notice,
    warn,
    error,
    crit,
    alert,
    emerg
};

inline constexpr std::array<std::string_view, 8> severity_names{"debug", "info", "notice", "warn",
                                                                "error", "crit", "alert",  "emerg"};

// Set once before forking or starting any worker threads. CLI diagnostics and
// compatibility warnings are independent of the running service's error log.
inline severity error_threshold = severity::error;
inline bool log_enabled(severity level)
{
    return level >= error_threshold;
}
} // namespace pacend
