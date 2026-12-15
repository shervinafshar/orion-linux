#pragma once

#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace WebExtensions {

// A js or css entry that starts with this holds source code, not a file path.
// Only contentScripts.register writes such entries.
inline constexpr const char kInlineCodePrefix[] = "orion-inline-code:";

// Content scripts an extension added at run time with
// scripting.registerContentScripts. Those with persistAcrossSessions (the
// default) are kept in one JSON file per extension id.
class RegisteredContentScripts {
public:
    struct Script {
        std::string id;
        std::vector<std::string> matches;
        std::vector<std::string> exclude_matches;
        std::vector<std::string> js;
        std::vector<std::string> css;
        bool all_frames = false;
        std::optional<std::string> run_at; // "document_start" | "document_end" | "document_idle"
        std::optional<std::string> world;  // "ISOLATED" | "MAIN"
        bool persist_across_sessions = true;
    };

    static RegisteredContentScripts& instance();
    void set_directory(const std::string& directory);

    std::vector<Script> get(const std::string& extension_id);
    void set(const std::string& extension_id, std::vector<Script> scripts);

private:
    std::vector<Script>& load(const std::string& extension_id);
    void save(const std::string& extension_id);

    std::mutex m_mutex;
    std::string m_directory;
    std::map<std::string, std::vector<Script>> m_scripts;
};

} // namespace WebExtensions
