#pragma once

#include "syntax.hpp"

#include <optional>

namespace pacend
{
// A process-level opt-in. Configuration files, includes and -g cannot relax it.
enum class compat_level
{
    strict,
    tuning,
    behavior,
    policy
};

class compatibility
{
    std::optional<compat_level> selected;

public:
    static constexpr auto help =
        "  --compat-level strict|tuning|behavior|policy  Allow cumulative differences (0-3, default strict)\n";
    bool parse(int& index, int argc, char** argv);
    void difference(const directive& d, compat_level required, std::string_view reason) const;
};
} // namespace pacend
