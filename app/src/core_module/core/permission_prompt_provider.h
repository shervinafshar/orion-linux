#pragma once

#include <functional>
#include <string>
#include <vector>

namespace orion {

// An extension asking for optional permissions (permissions.request).
struct PermissionPromptRequest {
    std::string extension_id;
    std::string extension_name;
    std::vector<std::string> permissions; // API names: "tabs", "bookmarks", ...
    std::vector<std::string> origins;     // match patterns: "https://*.example.com/*", "<all_urls>"
    std::vector<std::string> data_collection; // Firefox data collection categories: "browsingActivity", ...
};

// Host-implemented prompt, set with CoreApi::set_permission_prompt_provider.
// reply(true) grants everything asked for; reply(false) denies. Called and
// answered on the core main thread.
class PermissionPromptProvider {
public:
    virtual ~PermissionPromptProvider() = default;
    virtual void prompt(const PermissionPromptRequest& request, std::function<void(bool allowed)> reply) = 0;
};

} // namespace orion
