#pragma once

#include "routes.hpp"

namespace pacend
{
struct fastcgi_settings
{
    std::vector<directive> params;
    std::string index, server_name;
    std::chrono::milliseconds connect_timeout{60000}, send_timeout{60000}, read_timeout{60000};
    bool headers = true, body = true;
    void read(const directive& d);
};

http::handler fastcgi(const directive& pass, const fastcgi_settings& settings, const std::filesystem::path& root,
                      const variables& vars, std::uint16_t quic_port);
} // namespace pacend
