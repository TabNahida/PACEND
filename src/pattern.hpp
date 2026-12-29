#pragma once

#include "syntax.hpp"

#include <array>
#include <memory>

namespace pacend
{
// A match borrows from the subject and must be consumed before rewriting the URI.
using captures = std::array<std::string_view, 10>;
class pattern
{
public:
    pattern(const directive& d, std::string_view source, bool ignore_case = false);
    bool matches(std::string_view subject, captures* groups = nullptr) const;

private:
    struct program;
    std::shared_ptr<const program> code;
};
} // namespace pacend
