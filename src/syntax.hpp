#pragma once

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pacend
{
struct directive
{
    std::string name;
    std::vector<std::string> args;
    std::vector<directive> children;
    bool block{};
    std::filesystem::path file;
    std::size_t line{};
};

// Includes are expanded in place. Lua blocks preserve their source in args[0].
std::vector<directive> parse_config(const std::filesystem::path& file);
// Parse -g first. For -T, return the unmodified main file and each included file once.
std::vector<directive> parse_config(const std::filesystem::path& file, std::string_view globals,
                                    std::vector<std::pair<std::filesystem::path, std::string>>* dump = nullptr);
// Nginx intervals in descending units, e.g. 1d12h30m. Bare numbers are seconds.
int lifetime_seconds(const directive& d, std::string_view text);
std::chrono::milliseconds timeout_value(const directive& d);
[[noreturn]] void fail(const directive& where, std::string_view message);
} // namespace pacend
