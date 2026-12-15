#pragma once

#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace WebExtensions {

// Optional permissions and host patterns the user granted to extensions
// through permissions.request, kept in one JSON file per extension (by
// extension id, a UUID unique across profiles) so they survive restarts.
class GrantedPermissions {
public:
    struct Grants {
        std::vector<std::string> permissions;
        std::vector<std::string> origins;
        // Firefox data_collection_permissions categories the user allowed.
        std::optional<std::vector<std::string>> data_collection;
    };

    static GrantedPermissions& instance();

    // Where the files live; set once by CoreApi. Without it grants are kept
    // in memory only.
    void set_directory(const std::string& directory);

    Grants get(const std::string& extension_id);
    void add(const std::string& extension_id, const Grants& grants);
    // Returns whether anything was granted before.
    bool remove(const std::string& extension_id, const Grants& grants);

private:
    Grants& load(const std::string& extension_id);
    void save(const std::string& extension_id);

    std::mutex m_mutex;
    std::string m_directory;
    std::map<std::string, Grants> m_grants;
};

} // namespace WebExtensions
