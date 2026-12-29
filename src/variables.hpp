#pragma once

#include "pattern.hpp"
#include <map>
#include <optional>
#include <pace/http/types.hpp>

namespace pacend
{
struct mapping;
class variables;

class expression
{
public:
    expression() = default;
    const std::string* literal() const
    {
        return parts.size() == 1 && !parts[0].variable ? &parts[0].value : nullptr;
    }
    bool is_variable(std::string_view key) const
    {
        return parts.size() == 1 && parts[0].variable && !parts[0].lookup && parts[0].value == key;
    }
    expression(const directive& d, std::string_view source, const variables& vars);
    std::string render(const pace::http::request& req, std::uint16_t quic_port, const captures* groups = nullptr) const;

private:
    struct part
    {
        std::string value;
        bool variable;
        std::shared_ptr<const mapping> lookup{};
    };
    std::vector<part> parts;
    std::optional<pattern> location;
};

// Compiled expressions own their dependencies. The directive tree lives only during setup.
class variables
{
    struct definition
    {
        const directive* source;
        mutable std::shared_ptr<const mapping> value{};
        mutable bool compiling{};
    };
    std::map<std::string, definition, std::less<>> definitions;

public:
    std::optional<pattern> location;
    void maps(const std::vector<const directive*>& nodes);
    void set(const directive& d);
    std::shared_ptr<const mapping> find(std::string_view name) const;
};
} // namespace pacend
