#include "platform/libsecret/browser_safe_storage.h"

#include <libsecret/secret.h>

#include <common/src/log.h>

namespace orion::libsecret {

std::vector<std::string>
lookup_browser_safe_storage(const std::vector<std::string>& applications)
{
    std::vector<std::string> secrets;
    for(const auto& application : applications) {
        GHashTable* attributes = g_hash_table_new(g_str_hash, g_str_equal);
        g_hash_table_insert(attributes, (gpointer)"application", (gpointer)application.c_str());
        GError* error = nullptr;
        // No schema: Chromium stores the entry under its own schema name, which we do not need to match.
        gchar* secret = secret_password_lookupv_sync(nullptr, attributes, nullptr, &error);
        g_hash_table_unref(attributes);
        if(error) {
            log_warning("lookup_browser_safe_storage: keyring unavailable for %s: %s", application.c_str(), error->message);
            g_clear_error(&error);
        }
        if(secret) {
            if(*secret) secrets.push_back(secret);
            secret_password_free(secret);
        }
    }
    return secrets;
}

} // namespace orion::libsecret
