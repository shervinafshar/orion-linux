#pragma once

#include <map>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <core/core_api.h>

namespace WebExtensions {

class WebExtensionsRuntimeImpl;
class WebExtension;

class TabsV2Impl : public v2::Tabs {
public:
    ~TabsV2Impl();

    // The tabs.* constants (TAB_ID_NONE and others).
    static std::string script_source_for_extension(WebExtension* extension);
    void set_profile_world(std::weak_ptr<orion::bridge::ProfileWorld> profile_world);
    void getCurrent(v2::Promise<rfl::Generic> promise) override;
    void query(
        v2::Promise<std::vector<rfl::Generic>> promise,
        const v2::TabsQueryInfo& query_info) override;
    void sendMessage(
        v2::Promise<rfl::Generic> promise, const int& tabId,
        const rfl::Generic& message, const v2::TabsSendMessageOptions* options) override;
    void create(
        v2::Promise<rfl::Generic> promise,
        const v2::TabsCreateProperties& create_properties) override;
    void get(v2::Promise<rfl::Generic> promise, const int& tabId) override;
    void update(
        v2::Promise<rfl::Generic> promise, const int* tabId,
        const v2::TabsUpdateProperties& update_properties) override;
    void remove(v2::Promise<void> promise, const rfl::Generic& tab_ids) override;
    void executeScript(
        v2::Promise<std::vector<rfl::Generic>> promise, const int* tabId,
        const v2::TabsInjectDetails& details) override;
    void insertCSS(
        v2::Promise<void> promise, const int* tabId, const v2::TabsInjectDetails& details) override;
    void removeCSS(
        v2::Promise<void> promise, const int* tabId, const v2::TabsRemoveCSSDetails& details) override;
private:
    std::weak_ptr<orion::bridge::ProfileWorld> m_profile_world;

    // tabs.onCreated/onUpdated/onRemoved/onActivated come from the core's
    // tab and window change observers.
    void observe_changes(orion::CoreApi& api);
    void on_tabs_change(const orion::TabsChange& change);
    void on_windows_change(const orion::WindowsChange& change);
    orion::CoreApi* m_api = nullptr;
    orion::ObserverId m_tabs_observer{};
    orion::ObserverId m_windows_observer{};
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    std::map<int64_t, int64_t> m_tab_windows; // tab id -> window id, for onRemoved
};

// Opens url (absolute, or relative to the extension's base URL) in a new tab
// for tabs.create and runtime.openOptionsPage. The window is window_id, else
// the caller's window, else the selected window. done gets the new tab as a
// tabs.Tab object, or an error message.
void open_extension_tab(
    std::weak_ptr<orion::bridge::ProfileWorld> profile_world,
    std::weak_ptr<orion::bridge::WebViewBridge> caller,
    const std::string& extension_id,
    std::string url,
    std::optional<int64_t> window_id,
    bool active,
    bool pinned,
    std::function<void(std::optional<std::string> error, rfl::Generic tab)> done);

} // namespace WebExtensions
