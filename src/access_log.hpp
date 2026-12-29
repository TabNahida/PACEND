#pragma once

#include "syntax.hpp"
#include <pace/gateway/observer.hpp>
#include <pace/http/router.hpp>

namespace pacend
{
class access_sink : public pace::gateway::observer
{
public:
    virtual void reopen() = 0;
    virtual pace::http::handler wrap(const directive& scope, pace::http::handler inner, bool streaming,
                                     pace::http::handler& direct) = 0;
    virtual bool observe_routes(const pace::http::handler& root) = 0;
};

// Bind log destinations to the same configuration nodes used by the router.
// No files or threads are opened when testing the configuration.
std::shared_ptr<access_sink> access_log(std::vector<directive>& tree, const std::filesystem::path& prefix,
                                        const std::filesystem::path& default_path);
} // namespace pacend
