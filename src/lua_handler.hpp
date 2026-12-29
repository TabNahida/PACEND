#pragma once

#include <pace/http/types.hpp>

#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace pacend
{
class lua_handler
{
public:
    // Checks syntax without executing user code, including for pacend -t.
    lua_handler(std::string source, std::string chunk_name);

    pace::http::response operator()(const pace::http::request& req, std::string_view uri,
                                    std::string_view default_type) const;

    // A silent access phase may edit request headers and pass control to the content handler.
    std::optional<pace::http::response> access(pace::http::request& req, std::string_view uri,
                                               std::string_view default_type) const;

    // Both phases see the same ngx.ctx, response fields and request header edits.
    pace::http::response with_access(const lua_handler& before, pace::http::request& req, std::string_view uri,
                                     std::string_view default_type) const;

private:
    struct script;
    std::shared_ptr<const script> script_;
    std::optional<pace::http::response> run(const pace::http::request& req, std::string_view uri,
                                            std::string_view default_type, pace::http::header_map* edits,
                                            const lua_handler* before = nullptr) const;
};
} // namespace pacend
