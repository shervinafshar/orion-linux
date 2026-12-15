#include <algorithm>
#include <set>

#include <core/webextensions/extension.h>
#include <core/webextensions/private/permissions.h>
#include <core/webextensions/repository.h>
#include <core/webextensions/granted_permissions.h>
#include <core/webextensions/runtime_impl.h>
#include <rfl/json.hpp>

namespace WebExtensions {
namespace {

struct DataCollectionPermissions {
    std::optional<std::vector<std::string>> required;
    std::optional<std::vector<std::string>> optional;
};

struct FirefoxSpecificSettings {
    std::optional<DataCollectionPermissions> data_collection_permissions;
};

struct BrowserSpecificSettings {
    std::optional<FirefoxSpecificSettings> gecko;
};

struct PermissionManifest {
    std::optional<std::vector<std::string>> host_permissions;
    std::optional<BrowserSpecificSettings> browser_specific_settings;
};

bool
is_origin_permission(const std::string& permission)
{
    return permission == "<all_urls>" || permission.find("://") != std::string::npos;
}

std::vector<std::string>
sorted_values(const std::set<std::string>& values)
{
    return {values.begin(), values.end()};
}

} // namespace

void
PermissionsImpl::set_profile_world(
    std::weak_ptr<orion::bridge::ProfileWorld> profile_world)
{
    m_profile_world = profile_world;
}

void
PermissionsImpl::getAll(v2::Promise<v2::PermissionSet> promise)
{
    if(!extension_for(promise.extension_id())) {
        promise.reject("No extension with id " + promise.extension_id());
        return;
    }
    const v2::PermissionSetStorage permissions = active_permissions_for(promise.extension_id());
    const v2::PermissionSet permissions_view = v2::from_storage(permissions);
    promise.resolve(permissions_view);
}

void
PermissionsImpl::contains(
    v2::Promise<bool> promise, const v2::PermissionSet& permissions)
{
    if(!extension_for(promise.extension_id())) {
        promise.reject("No extension with id " + promise.extension_id());
        return;
    }
    promise.resolve(contains_all(active_permissions_for(promise.extension_id()), permissions));
}

void
PermissionsImpl::request(
    v2::Promise<bool> promise, const v2::PermissionSet& permissions)
{
    const std::string extension_id = promise.extension_id();
    auto extension = extension_for(extension_id);
    if(!extension) {
        promise.reject("No extension with id " + extension_id);
        return;
    }
    const v2::PermissionSetStorage active = active_permissions_for(extension_id);
    if(contains_all(active, permissions)) {
        promise.resolve(true); // nothing new to ask for
        return;
    }

    // Only optional permissions from the manifest may be requested. Manifest
    // V2 lists optional host patterns among optional_permissions.
    std::vector<std::string> optional_named;
    std::vector<std::string> optional_hosts = extension->optional_host_permissions();
    for(const auto& permission : extension->optional_permissions()) {
        (is_origin_permission(permission) ? optional_hosts : optional_named).push_back(permission);
    }
    const auto in = [](const std::vector<std::string>& list, const std::string& value) {
        return std::find(list.begin(), list.end(), value) != list.end();
    };
    const auto active_named = active.permissions.value_or(std::vector<std::string>());
    std::vector<std::string> ask_permissions;
    std::vector<std::string> ask_origins;
    if(permissions.permissions) {
        for(const auto& permission : *permissions.permissions) {
            if(in(active_named, permission)) continue;
            if(!in(optional_named, permission)) {
                promise.reject("Only permissions specified in the manifest may be requested.");
                return;
            }
            ask_permissions.push_back(permission);
        }
    }
    if(permissions.origins) {
        const bool optional_all = in(optional_hosts, "<all_urls>") || in(optional_hosts, "*://*/*");
        for(const auto& origin : *permissions.origins) {
            const std::vector<std::string> one{origin};
            const v2::PermissionSetStorage just_origin{.permissions = std::nullopt, .origins = one, .data_collection = std::nullopt};
            if(contains_all(active, v2::from_storage(just_origin))) continue;
            if(!in(optional_hosts, origin) && !optional_all) {
                promise.reject("Only permissions specified in the manifest may be requested.");
                return;
            }
            ask_origins.push_back(origin);
        }
    }
    // data_collection categories: only the manifest's optional ones can be asked.
    std::vector<std::string> ask_data;
    if(permissions.data_collection) {
        std::vector<std::string> optional_data;
        const auto manifest_data = extension->resources().data_for_path("manifest.json");
        if(manifest_data) {
            const std::string manifest_json(
                reinterpret_cast<const char*>(manifest_data->data), manifest_data->datalen);
            auto manifest = rfl::json::read<PermissionManifest>(manifest_json);
            if(manifest && manifest->browser_specific_settings
                && manifest->browser_specific_settings->gecko
                && manifest->browser_specific_settings->gecko->data_collection_permissions) {
                optional_data = manifest->browser_specific_settings->gecko->data_collection_permissions
                                    ->optional.value_or(std::vector<std::string>());
            }
        }
        const auto active_data = active.data_collection.value_or(std::vector<std::string>());
        for(const auto& category : *permissions.data_collection) {
            if(in(active_data, category)) continue;
            if(!in(optional_data, category)) {
                promise.reject("Only data collection permissions specified in the manifest may be requested.");
                return;
            }
            ask_data.push_back(category);
        }
    }
    if(ask_permissions.empty() && ask_origins.empty() && ask_data.empty()) {
        promise.resolve(true);
        return;
    }

    auto world = m_profile_world.lock();
    orion::PermissionPromptProvider* provider = world ? world->core_api().permission_prompt_provider() : nullptr;
    if(!provider) {
        promise.resolve(false); // nobody can say yes
        return;
    }
    const orion::PermissionPromptRequest prompt{
        .extension_id = extension_id,
        .extension_name = extension->default_title().value_or(extension_id),
        .permissions = ask_permissions,
        .origins = ask_origins,
        .data_collection = ask_data,
    };
    std::weak_ptr<bool> alive = m_alive;
    provider->prompt(prompt, [this, alive, promise, extension_id, ask_permissions, ask_origins, ask_data](bool allowed) {
        auto a = alive.lock();
        if(!a || !*a) return;
        if(!allowed) {
            promise.resolve(false);
            return;
        }
        GrantedPermissions::instance().add(extension_id, {.permissions = ask_permissions, .origins = ask_origins, .data_collection = ask_data});
        promise.resolve(true);
        const v2::PermissionSetStorage added{.permissions = ask_permissions, .origins = ask_origins, .data_collection = ask_data};
        onAdded.notify_extension(extension_id, v2::from_storage(added));
    });
}

void
PermissionsImpl::remove(
    v2::Promise<bool> promise, const v2::PermissionSet& permissions)
{
    const std::string extension_id = promise.extension_id();
    if(!extension_for(extension_id)) {
        promise.reject("No extension with id " + extension_id);
        return;
    }
    // Only granted optional permissions can be removed; required ones stay.
    GrantedPermissions::Grants grants{
        .permissions = permissions.permissions ? *permissions.permissions : std::vector<std::string>(),
        .origins = permissions.origins ? *permissions.origins : std::vector<std::string>(),
        .data_collection = permissions.data_collection ? std::optional(*permissions.data_collection) : std::nullopt,
    };
    const bool removed = GrantedPermissions::instance().remove(extension_id, grants);
    promise.resolve(removed);
    if(removed) {
        const v2::PermissionSetStorage set{.permissions = grants.permissions, .origins = grants.origins, .data_collection = grants.data_collection};
        onRemoved.notify_extension(extension_id, v2::from_storage(set));
    }
}

void
PermissionsImpl::addHostAccessRequest(
    v2::Promise<void> promise, const v2::HostAccessRequest&)
{
    promise.reject("permissions.addHostAccessRequest is not implemented");
}

void
PermissionsImpl::removeHostAccessRequest(
    v2::Promise<void> promise, const v2::HostAccessRequest&)
{
    promise.reject("permissions.removeHostAccessRequest is not implemented");
}

std::shared_ptr<WebExtension>
PermissionsImpl::extension_for(const std::string& extension_id) const
{
    auto profile_world = m_profile_world.lock();
    if(!profile_world) return nullptr;
    auto* runtime = profile_world->runtime();
    if(!runtime) return nullptr;
    for(const auto& weak_extension : runtime->get_extensions().value_or(WebExtensionList())) {
        auto extension = weak_extension.lock();
        if(extension && extension->extension_id().value == extension_id) {
            return extension;
        }
    }
    return nullptr;
}

v2::PermissionSetStorage
PermissionsImpl::active_permissions_for(const std::string& extension_id) const
{
    std::set<std::string> named_permissions;
    std::set<std::string> origins;
    std::set<std::string> data_collection;
    auto extension = extension_for(extension_id);
    if(!extension) {
        return {};
    }

    auto add_permission = [&](const std::string& permission) {
        if(is_origin_permission(permission)) {
            origins.insert(permission);
        } else {
            named_permissions.insert(permission);
        }
    };

    // WebExtension::permissions() is the effective named permission set. It
    // includes the declared debug permission only when debug mode grants it.
    for(const auto& permission : extension->permissions()) {
        add_permission(permission);
    }

    const auto manifest_data = extension->resources().data_for_path("manifest.json");
    if(manifest_data) {
        const std::string manifest_json(
            reinterpret_cast<const char*>(manifest_data->data), manifest_data->datalen);
        auto manifest = rfl::json::read<PermissionManifest>(manifest_json);
        if(manifest) {
            for(const auto& origin : manifest->host_permissions.value_or(std::vector<std::string>())) {
                origins.insert(origin);
            }
            if(manifest->browser_specific_settings
                && manifest->browser_specific_settings->gecko
                && manifest->browser_specific_settings->gecko->data_collection_permissions) {
                const auto& declared =
                    manifest->browser_specific_settings->gecko->data_collection_permissions->required;
                const auto declared_values = declared.value_or(std::vector<std::string>());
                data_collection.insert(declared_values.begin(), declared_values.end());
            }
        }
    }

    for(const auto& content_script : extension->content_scripts()) {
        origins.insert(content_script.matches.begin(), content_script.matches.end());
    }
    const auto granted = GrantedPermissions::instance().get(extension_id);
    for(const auto& origin : granted.origins) {
        origins.insert(origin);
    }
    for(const auto& category : granted.data_collection.value_or(std::vector<std::string>())) {
        data_collection.insert(category);
    }

    return {
        .permissions = sorted_values(named_permissions),
        .origins = sorted_values(origins),
        .data_collection = sorted_values(data_collection),
    };
}

bool
PermissionsImpl::contains_all(
    const v2::PermissionSetStorage& active, const v2::PermissionSet& requested)
{
    const auto active_named = active.permissions.value_or(std::vector<std::string>());
    const auto active_origins = active.origins.value_or(std::vector<std::string>());
    const auto active_data_collection =
        active.data_collection.value_or(std::vector<std::string>());
    const std::set<std::string> named_permissions(active_named.begin(), active_named.end());
    const std::set<std::string> origins(active_origins.begin(), active_origins.end());
    const std::set<std::string> data_collection(
        active_data_collection.begin(), active_data_collection.end());

    const auto all_present = [](const std::vector<std::string>* requested_values,
                                const std::set<std::string>& active_values) {
        return !requested_values || std::all_of(
            requested_values->begin(), requested_values->end(),
            [&](const std::string& value) { return active_values.contains(value); });
    };
    const auto all_origins_present = [&](const std::vector<std::string>* requested_values) {
        if(!requested_values) {
            return true;
        }
        return std::all_of(
            requested_values->begin(), requested_values->end(),
            [&](const std::string& value) {
                // Match-pattern permissions cover narrower requested patterns;
                // they are not limited to exact string equality.
                if(origins.contains(value) || origins.contains("<all_urls>")) {
                    return true;
                }
                return origins.contains("*://*/*")
                    && (value.starts_with("http://")
                        || value.starts_with("https://")
                        || value.starts_with("*://"));
            });
    };
    return all_present(requested.permissions, named_permissions)
        && all_origins_present(requested.origins)
        && all_present(requested.data_collection, data_collection);
}

} // namespace WebExtensions
