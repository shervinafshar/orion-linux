#include <core/webextensions/granted_permissions.h>

#include <common/src/log.h>

#include <rfl/json.hpp>

#include <algorithm>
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

void
add_unique(std::vector<std::string>& into, const std::vector<std::string>& values)
{
    for(const auto& value : values) {
        if(std::find(into.begin(), into.end(), value) == into.end()) into.push_back(value);
    }
}

bool
remove_values(std::vector<std::string>& from, const std::vector<std::string>& values)
{
    const size_t before = from.size();
    std::erase_if(from, [&values](const std::string& v) {
        return std::find(values.begin(), values.end(), v) != values.end();
    });
    return from.size() != before;
}

} // namespace

GrantedPermissions&
GrantedPermissions::instance()
{
    static GrantedPermissions store;
    return store;
}

void
GrantedPermissions::set_directory(const std::string& directory)
{
    std::lock_guard lock(m_mutex);
    m_directory = directory;
    m_grants.clear();
}

GrantedPermissions::Grants&
GrantedPermissions::load(const std::string& extension_id)
{
    auto it = m_grants.find(extension_id);
    if(it != m_grants.end()) return it->second;
    Grants grants;
    if(!m_directory.empty()) {
        std::ifstream in(std::filesystem::path(m_directory) / file_name_for(extension_id));
        if(in) {
            std::stringstream text;
            text << in.rdbuf();
            if(auto parsed = rfl::json::read<Grants>(text.str())) grants = *parsed;
        }
    }
    return m_grants.emplace(extension_id, std::move(grants)).first->second;
}

void
GrantedPermissions::save(const std::string& extension_id)
{
    if(m_directory.empty()) return;
    const Grants& grants = m_grants[extension_id];
    const std::filesystem::path path = std::filesystem::path(m_directory) / file_name_for(extension_id);
    std::error_code ec;
    if(grants.permissions.empty() && grants.origins.empty()
       && grants.data_collection.value_or(std::vector<std::string>()).empty()) {
        std::filesystem::remove(path, ec);
        return;
    }
    std::filesystem::create_directories(m_directory, ec);
    const std::filesystem::path temporary = path.string() + ".tmp";
    {
        std::ofstream out(temporary, std::ios::trunc);
        out << rfl::json::write(grants);
        if(!out.good()) {
            orion::log_warning("permissions: cannot write %s", temporary.string().c_str());
            return;
        }
    }
    std::filesystem::rename(temporary, path, ec);
}

GrantedPermissions::Grants
GrantedPermissions::get(const std::string& extension_id)
{
    std::lock_guard lock(m_mutex);
    return load(extension_id);
}

void
GrantedPermissions::add(const std::string& extension_id, const Grants& grants)
{
    std::lock_guard lock(m_mutex);
    Grants& current = load(extension_id);
    add_unique(current.permissions, grants.permissions);
    add_unique(current.origins, grants.origins);
    if(grants.data_collection) {
        if(!current.data_collection) current.data_collection.emplace();
        add_unique(*current.data_collection, *grants.data_collection);
    }
    save(extension_id);
}

bool
GrantedPermissions::remove(const std::string& extension_id, const Grants& grants)
{
    std::lock_guard lock(m_mutex);
    Grants& current = load(extension_id);
    const bool removed_permissions = remove_values(current.permissions, grants.permissions);
    const bool removed_origins = remove_values(current.origins, grants.origins);
    bool removed_data = false;
    if(grants.data_collection && current.data_collection) {
        removed_data = remove_values(*current.data_collection, *grants.data_collection);
    }
    save(extension_id);
    return removed_permissions || removed_origins || removed_data;
}

} // namespace WebExtensions
