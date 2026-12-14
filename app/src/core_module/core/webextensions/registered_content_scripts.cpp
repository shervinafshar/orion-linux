#include <core/webextensions/registered_content_scripts.h>

#include <common/src/log.h>

#include <rfl/json.hpp>

#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace WebExtensions {

namespace {

std::string
file_name_for(const std::string& extension_id)
{
    std::string name;
    for(const char c : extension_id) {
        name += std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' ? c : '_';
    }
    return name + ".json";
}

} // namespace

RegisteredContentScripts&
RegisteredContentScripts::instance()
{
    static RegisteredContentScripts store;
    return store;
}

void
RegisteredContentScripts::set_directory(const std::string& directory)
{
    std::lock_guard lock(m_mutex);
    m_directory = directory;
    m_scripts.clear();
}

std::vector<RegisteredContentScripts::Script>&
RegisteredContentScripts::load(const std::string& extension_id)
{
    auto it = m_scripts.find(extension_id);
    if(it != m_scripts.end()) return it->second;
    std::vector<Script> scripts;
    if(!m_directory.empty()) {
        std::ifstream in(std::filesystem::path(m_directory) / file_name_for(extension_id));
        if(in) {
            std::stringstream text;
            text << in.rdbuf();
            if(auto parsed = rfl::json::read<std::vector<Script>>(text.str())) scripts = *parsed;
        }
    }
    return m_scripts.emplace(extension_id, std::move(scripts)).first->second;
}

void
RegisteredContentScripts::save(const std::string& extension_id)
{
    if(m_directory.empty()) return;
    std::vector<Script> persistent;
    for(const auto& script : m_scripts[extension_id]) {
        if(script.persist_across_sessions) persistent.push_back(script);
    }
    const std::filesystem::path path = std::filesystem::path(m_directory) / file_name_for(extension_id);
    std::error_code ec;
    if(persistent.empty()) {
        std::filesystem::remove(path, ec);
        return;
    }
    std::filesystem::create_directories(m_directory, ec);
    const std::filesystem::path temporary = path.string() + ".tmp";
    {
        std::ofstream out(temporary, std::ios::trunc);
        out << rfl::json::write(persistent);
        if(!out.good()) {
            orion::log_warning("content scripts: cannot write %s", temporary.string().c_str());
            return;
        }
    }
    std::filesystem::rename(temporary, path, ec);
}

std::vector<RegisteredContentScripts::Script>
RegisteredContentScripts::get(const std::string& extension_id)
{
    std::lock_guard lock(m_mutex);
    return load(extension_id);
}

void
RegisteredContentScripts::set(const std::string& extension_id, std::vector<Script> scripts)
{
    std::lock_guard lock(m_mutex);
    load(extension_id) = std::move(scripts);
    save(extension_id);
}

} // namespace WebExtensions
