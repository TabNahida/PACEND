#include "compatibility.hpp"

#include <array>
#include <iostream>
#include <stdexcept>

namespace pacend
{
namespace
{
constexpr std::array levels{"strict", "tuning", "behavior", "policy"};
}

bool compatibility::parse(int& index, int argc, char** argv)
{
    std::string_view arg = argv[index];
    if (arg == "--compat-level")
    {
        if (++index == argc)
        {
            throw std::invalid_argument("missing argument for --compat-level");
        }
        arg = argv[index];
    }
    else if (arg.starts_with("--compat-level="))
    {
        arg.remove_prefix(std::string_view("--compat-level=").size());
    }
    else
    {
        return false;
    }
    if (selected)
    {
        throw std::invalid_argument("duplicate --compat-level");
    }
    for (std::size_t i = 0; i < levels.size(); ++i)
    {
        if (arg == levels[i] || arg == std::to_string(i))
        {
            selected = static_cast<compat_level>(i);
            return true;
        }
    }
    throw std::invalid_argument("invalid --compat-level (expected strict, tuning, behavior or policy, 0-3)");
}

void compatibility::difference(const directive& d, compat_level required, std::string_view reason) const
{
    const auto level = levels[static_cast<std::size_t>(required)];
    const auto message = std::string("[") + level + "] " + d.name + ": " + std::string(reason);
    if (selected.value_or(compat_level::strict) < required)
    {
        fail(d, message + ". To accept this difference, specify --compat-level " + level);
    }
    std::cerr << "pacend: " << d.file.string() << ':' << d.line << ": warning: " << message << '\n';
}
} // namespace pacend
