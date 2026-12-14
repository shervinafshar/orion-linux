#pragma once

#include <map>
#include <memory>

#include <core/core_api.h>

namespace WebExtensions {

class WebExtensionsRuntimeImpl;

class TabsV2Impl : public v2::Tabs {
public:
    ~TabsV2Impl();
    void set_profile_world(std::weak_ptr<orion::bridge::ProfileWorld> profile_world);
    void getCurrent(v2::Promise<rfl::Generic> promise) override;
    void query(
        v2::Promise<std::vector<rfl::Generic>> promise,
        const v2::TabsQueryInfo& query_info) override;
    void sendMessage(
        v2::Promise<rfl::Generic> promise, const int& tabId,
        const rfl::Generic& message, const v2::TabsSendMessageOptions* options) override;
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

} // namespace WebExtensions
