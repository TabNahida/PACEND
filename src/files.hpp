#pragma once

#include "routes.hpp"

#include <optional>

namespace pacend
{
// Internal redirects must re-enter this server's location table, not a
// different virtual host. Keep the reverse reference weak to avoid a cycle.
struct file_redirects
{
    using routes = std::map<std::string, http::handler, std::less<>>;
    routes named;
    struct site;
    std::weak_ptr<const site> table;
};

struct file_settings : expiration_policy
{
    struct error_page
    {
        std::string target;
        std::optional<unsigned> status; // absent: original code, zero: use target's result
    };
    using mime_map = std::map<std::string, std::string>;
    std::shared_ptr<const mime_map> types;
    std::filesystem::path root;
    bool alias{}, sendfile{}, autoindex{};
    bool etag = true, ranges = true;
    std::vector<std::string> indexes{"index.html"};
    std::vector<std::string> tries;
    std::map<unsigned, error_page> errors;
    std::shared_ptr<file_redirects> redirects;

    void read(const directive& d, const std::filesystem::path& prefix);
};

http::handler static_content(const file_settings& files, const std::string& default_type, std::string_view location);
http::handler try_files(const file_settings& files, std::string_view location, http::handler next);
http::handler error_pages(const file_settings& files, http::handler inner);
http::handler with_redirects(const std::shared_ptr<file_redirects>& redirects, http::handler primary);
pace::task<http::response> internal_redirect(std::shared_ptr<file_redirects> redirects, http::request req,
                                             std::string target);
void rewrite_target(http::request& req, std::string target);
bool is_internal(const http::request& req);
std::string_view original_request_uri(const http::request& req);
} // namespace pacend
