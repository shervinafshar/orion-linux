#pragma once

#include <core/core_api.h>
#include <set>
#include <common/src/coroutine.h>
#include <core/webextensions/runtime.h>
#include <core/webextensions/extension.h>
#include <core/webextensions/private/action_v2.h>
#include <core/webextensions/private/notifications.h>
#include <core/webextensions/private/context_menus_v2.h>
#include <core/webextensions/private/alarms.h>
#include <core/webextensions/private/commands.h>
#include <core/webextensions/private/extension_api.h>
#include <core/webextensions/private/permissions.h>
#include <core/webextensions/private/runtime.h>
#include <core/webextensions/private/tabs_v2.h>
#include <core/webextensions/private/webrequest_v2.h>
#include <core/webextensions/private/webnavigation_v2.h>
#include <core/webextensions/private/windows.h>
#include <core/webextensions/private/scripting_v2.h>
#include <core/webextensions/private/storage.h>
#include <core/webextensions/private/i18n.h>
#include <core/webextensions/private/test.h>

namespace WebExtensions {

class WebExtensionsRuntimeImpl;

template<typename T, typename = void>
struct has_set_profile_world : std::false_type {};

template<typename T>
struct has_set_profile_world<T, std::void_t<
    decltype(std::declval<T&>().set_profile_world(
        std::declval<std::weak_ptr<orion::bridge::ProfileWorld>>()))
>> : std::true_type {};

template<typename T, typename = void>
struct has_set_storage : std::false_type {};

template<typename T>
struct has_set_storage<T, std::void_t<
    decltype(std::declval<T&>().set_storage(std::declval<StorageV2Impl*>()))
>> : std::true_type {};

template<typename T, typename = void>
struct has_script_source : std::false_type {};

template<typename T>
struct has_script_source<T, std::void_t<
    decltype(std::declval<T&>().script_source_for_extension(std::declval<WebExtension*>()))
>> : std::true_type {};

template<typename... Args>
class Implements : public Args... {
public:
    static constexpr int ImplementsCount = sizeof...(Args);
    void initialize_implementations(
        std::weak_ptr<orion::bridge::ProfileWorld> profile_world,
        StorageV2Impl* storage) {
        (call_set_profile_world<Args>(profile_world), ...);
        (call_set_storage<Args>(storage), ...);
    }
    std::vector<std::string>
    gather_script_source_for_extension(std::vector<std::string>& scripts, WebExtension* extension)
    {
        (call_script_source_for_extension<Args>(scripts, extension), ...);
        return scripts;
    }
private:
    template<typename T>
    void
    call_set_profile_world(std::weak_ptr<orion::bridge::ProfileWorld> profile_world)
    {
        if constexpr (has_set_profile_world<T>::value)
            static_cast<T&>(*this).set_profile_world(profile_world);
    }
    template<typename T>
    void
    call_set_storage(StorageV2Impl* storage)
    {
        if constexpr (has_set_storage<T>::value)
            static_cast<T&>(*this).set_storage(storage);
    }
    template<typename T>
    void
    call_script_source_for_extension(std::vector<std::string>& scripts, WebExtension* extension)
    {
        if constexpr (has_script_source<T>::value)
            return scripts.push_back(static_cast<T&>(*this).script_source_for_extension(extension));
    }
};

class WebExtensionsRuntimeImpl :
    public WebExtensionsRuntime,
    public Implements<
        AlarmsImpl, CommandsImpl, ActionV2Impl, NotificationsImpl, ContextMenusV2Impl, RuntimeImpl, PermissionsImpl, ExtensionImpl,
        WebRequestV2Impl, WebNavigationV2Impl, TabsV2Impl,
        StorageV2Impl, StorageAreaLocalV2Impl, StorageAreaSyncV2Impl,
        StorageAreaManagedV2Impl, StorageAreaSessionV2Impl,
        I18nImpl, WindowsImpl, ScriptingV2Impl, ContentScriptsImpl,
        PageAction, TestImpl>
{
public:
    std::vector<std::string> script_source_for_extension(
        WebExtension* extension, v2::SecurityProfile security_profile);
    explicit WebExtensionsRuntimeImpl(orion::bridge::ProfileWorld& profile_world);
    ~WebExtensionsRuntimeImpl();
    void initialize() override;
    detached_task reload_extensions();
    async_task<orion::Error> reload_extension(
        const orion::ExtensionId& extension_id);
    void clear_extensions();
public:
    orion::ProfileId profile_id() override;
    orion::PrivateMode private_mode() override;
    std::optional<WebExtensionList> get_extensions() override;
    bool is_ready() const override;
    void when_ready(std::function<void()> reply) override;
    std::shared_ptr<WebExtension> extension_for_id(
        orion::ExtensionId extension_id) const override;
    std::optional<std::string> document_uri(
        orion::ExtensionId extension_id,
        WebExtensionDocumentKind kind) const override;
    void configure_web_view(orion::bridge::WebViewBridge& web_view) override;
    void action_clicked(orion::ExtensionId extension_id) override;
    ActionBadge action_badge(
        const orion::ExtensionId& extension_id, std::optional<int64_t> tab_id) const override
    {
        return ActionV2Impl::badge_for(extension_id.value, tab_id);
    }
    std::optional<std::string> action_popup(
        const orion::ExtensionId& extension_id, std::optional<int64_t> tab_id) const override
    {
        return ActionV2Impl::popup_override_for(extension_id.value, tab_id);
    }
    std::optional<ActionIcon> action_icon(
        const orion::ExtensionId& extension_id, std::optional<int64_t> tab_id) const override
    {
        return ActionV2Impl::icon_for(extension_id.value, tab_id);
    }
    void web_view_navigation(int64_t tab_id, const WebNavigationEvent& event) override
    {
        WebNavigationV2Impl::on_navigation(tab_id, event);
    }
    // Configures every known web view again (extension set or content
    // scripts changed), so changes apply to their next page load.
    // tabs_only: leave extension pages (background, popup) alone. Removing
    // the message handlers of a running page drops its calls to the host
    // that are still in flight.
    void reconfigure_web_views(bool tabs_only = false);
    // True when Compatibility Mode is on for the site of this URL: no
    // extension may run in it.
    bool compat_mode_for_url(const std::string& url) const;
    // For scripting: the content script world of an extension, and a script
    // that installs the extension API there if it is not installed yet.
    static std::string isolated_world_name(const orion::ExtensionId& extension_id);
    std::string isolated_world_bootstrap(WebExtension& extension);
    void web_view_request(int64_t tab_id, const WebRequestEvent& event) override
    {
        WebRequestV2Impl::on_request(tab_id, event);
    }
    void web_view_request_blocking(
        int64_t tab_id, const WebRequestEvent& event, std::function<void(WebRequestDecision)> done) override
    {
        WebRequestV2Impl::on_request(tab_id, event, std::move(done));
    }
    std::vector<WebRequestBlockingFilter> web_request_blocking_filters() override
    {
        return WebRequestV2Impl::blocking_filters();
    }
    bool web_request_blocking_pending(const std::string& url, bool launch_window) override
    {
        // The installed extensions are not all added yet: the list exists
        // (empty) before the first one is.
        if(launch_window && !m_installed_extensions_loaded) return true;
        return WebRequestV2Impl::blocking_pending(url, launch_window);
    }
protected:
    async_task<void> on_extensions_change(orion::ExtensionsChange extension_change);
    async_task<std::shared_ptr<WebExtension>> add_extension(const orion::ExtensionDto& extension, bool hold_if_first_run = false);
    bool remove_extension(const orion::ExtensionId& extension_id);
    void notify_update();
private:
    std::weak_ptr<orion::bridge::ProfileWorld> m_profile_world;
    orion::ObserverId m_extensions_change_id;
    orion::ObserverId m_settings_change_id;
    // Websites (as in the per-website settings) with Compatibility Mode on.
    // No extension runs on them. shortcut: matched by host and subdomains,
    // ignoring the port; fine until per-port site settings exist.
    std::set<std::string> m_compat_sites;
    void load_compat_sites();
    void on_settings_change(const orion::SettingsChange& change);
    std::map<orion::ExtensionId, std::shared_ptr<WebExtension>> m_extensions;
    std::optional<WebExtensionList> m_extension_list;
    std::vector<std::function<void()>> m_pending_ready_replies;
    // True once the installed extensions of the profile are all added.
    bool m_installed_extensions_loaded = false;
    // Web views configured so far. When the extension set changes they are
    // configured again, so a newly installed or enabled extension's content
    // scripts apply without restarting the browser.
    std::vector<std::weak_ptr<orion::bridge::WebViewBridge>> m_configured_web_views;
};

} // namespace WebExtensions
