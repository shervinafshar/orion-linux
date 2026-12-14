#include <core/webextensions/private/tabs_v2.h>
#include <core/webextensions/runtime_impl.h>

#include <algorithm>

namespace WebExtensions {

namespace {

rfl::Generic
make_tab(const orion::TabDto& source, bool active)
{
    rfl::Generic::Object tab;
    tab.insert(std::make_pair(std::string("id"), rfl::Generic(source.id.value)));
    tab.insert(std::make_pair(std::string("windowId"), rfl::Generic(source.window_id.value)));
    tab.insert(std::make_pair(std::string("url"), rfl::Generic(source.uri)));
    tab.insert(std::make_pair(std::string("title"), rfl::Generic(source.name)));
    tab.insert(std::make_pair(std::string("index"), rfl::Generic(source.index)));
    tab.insert(std::make_pair(std::string("active"), rfl::Generic(active)));
    tab.insert(std::make_pair(std::string("highlighted"), rfl::Generic(active)));
    tab.insert(std::make_pair(std::string("selected"), rfl::Generic(active)));
    tab.insert(std::make_pair(std::string("pinned"), rfl::Generic(source.is_pinned)));
    tab.insert(std::make_pair(std::string("discarded"), rfl::Generic(source.is_suspended)));
    tab.insert(std::make_pair(std::string("incognito"), rfl::Generic(false)));
    tab.insert(std::make_pair(std::string("status"), rfl::Generic(std::string("complete"))));
    return rfl::Generic(std::move(tab));
}

void
resolve_active_tab(
    orion::CoreApi* api, v2::Promise<std::vector<rfl::Generic>> promise,
    const orion::TabId tab_id)
{
    if(!tab_id.value) {
        promise.resolve(std::vector<rfl::Generic>{});
        return;
    }
    api->get_tabs(
        {tab_id},
        [promise](orion::GetTabsReply reply) {
            if(reply.tabs.empty()) {
                promise.resolve(std::vector<rfl::Generic>{});
                return;
            }
            promise.resolve(std::vector<rfl::Generic>{make_tab(reply.tabs.front(), true)});
        });
}

} // namespace

TabsV2Impl::~TabsV2Impl()
{
    *m_alive = false;
    if(m_api) {
        m_api->tabs_change().clear_observer(&m_tabs_observer);
        m_api->windows_change().clear_observer(&m_windows_observer);
    }
}

void
TabsV2Impl::set_profile_world(
    std::weak_ptr<orion::bridge::ProfileWorld> profile_world)
{
    m_profile_world = profile_world;
    if(auto world = profile_world.lock(); world && !m_api) {
        observe_changes(world->core_api());
    }
}

void
TabsV2Impl::observe_changes(orion::CoreApi& api)
{
    m_api = &api;
    std::weak_ptr<bool> alive = m_alive;
    m_tabs_observer = api.tabs_change().add_observer(
        [this, alive](const orion::TabsChange& change) {
            auto a = alive.lock();
            if(a && *a) on_tabs_change(change);
        });
    m_windows_observer = api.windows_change().add_observer(
        [this, alive](const orion::WindowsChange& change) {
            auto a = alive.lock();
            if(a && *a) on_windows_change(change);
        });
}

// Calls emit(window) for each window in ids that belongs to this runtime's
// profile and private mode. Tabs of other profiles must not reach this
// profile's extensions.
template<typename Emit>
static void
for_runtime_windows(orion::CoreApi* api, std::weak_ptr<orion::bridge::ProfileWorld> profile_world,
    std::vector<orion::WindowId> ids, std::weak_ptr<bool> alive, Emit emit)
{
    auto world = profile_world.lock();
    if(!world || !world->runtime() || ids.empty()) return;
    const orion::ProfileId profile_id = world->runtime()->profile_id();
    const bool private_runtime = world->runtime()->private_mode() == orion::PrivateMode::yes;
    api->get_windows(ids, [profile_id, private_runtime, alive, emit](orion::GetWindowsReply reply) {
        auto a = alive.lock();
        if(!a || !*a) return;
        for(const auto& window : reply.windows) {
            if(window.profile_id != profile_id || window.is_private != private_runtime) continue;
            emit(window);
        }
    });
}

void
TabsV2Impl::on_tabs_change(const orion::TabsChange& change)
{
    // onRemoved first: the ids are gone from the database, so use the cache.
    for(const auto& tab_id : change.deleted) {
        auto it = m_tab_windows.find(tab_id.value);
        if(it == m_tab_windows.end()) continue; // not a tab of this runtime
        v2::TabsRemovedInfoStorage info{
            .windowId = static_cast<int>(it->second),
            .isWindowClosing = false,
        };
        m_tab_windows.erase(it);
        onRemoved.notify(static_cast<int>(tab_id.value), v2::from_storage(info));
    }

    std::vector<orion::WindowId> window_ids;
    for(const auto& tab : change.created) window_ids.push_back(tab.window_id);
    for(const auto& tab : change.updated) window_ids.push_back(tab.window_id);
    std::sort(window_ids.begin(), window_ids.end(),
        [](const auto& a, const auto& b) { return a.value < b.value; });
    window_ids.erase(std::unique(window_ids.begin(), window_ids.end()), window_ids.end());

    const bool url_changed = change.updated_uri;
    const bool title_changed = change.updated_name;
    const bool pinned_changed = change.updated_is_pinned;
    const bool discarded_changed = change.updated_is_suspended;
    auto created = change.created;
    auto updated = change.updated;

    for_runtime_windows(m_api, m_profile_world, window_ids, m_alive,
        [this, created, updated, url_changed, title_changed, pinned_changed, discarded_changed]
        (const orion::WindowDto& window) {
            for(const auto& tab : created) {
                if(!(tab.window_id == window.id)) continue;
                m_tab_windows[tab.id.value] = window.id.value;
                onCreated.notify(make_tab(tab, tab.id == window.selected_tab_id));
            }
            if(!url_changed && !title_changed && !pinned_changed && !discarded_changed) return;
            for(const auto& tab : updated) {
                if(!(tab.window_id == window.id)) continue;
                m_tab_windows[tab.id.value] = window.id.value;
                v2::TabsUpdatedChangeInfoStorage info{};
                if(url_changed) {
                    // The core reports the committed URL; WebKit has no
                    // separate "loading" step here, so report it complete.
                    info.url = tab.uri;
                    info.status = std::string("complete");
                }
                if(title_changed) info.title = tab.name;
                if(pinned_changed) info.pinned = tab.is_pinned;
                if(discarded_changed) info.discarded = tab.is_suspended;
                onUpdated.notify(static_cast<int>(tab.id.value), v2::from_storage(info),
                    make_tab(tab, tab.id == window.selected_tab_id));
            }
        });
}

void
TabsV2Impl::on_windows_change(const orion::WindowsChange& change)
{
    if(!change.updated_selected_tab_id) return;
    std::vector<orion::WindowId> window_ids;
    for(const auto& window : change.updated) window_ids.push_back(window.id);
    for_runtime_windows(m_api, m_profile_world, window_ids, m_alive,
        [this](const orion::WindowDto& window) {
            if(!window.selected_tab_id.value) return;
            v2::TabsActivatedInfoStorage info{
                .tabId = static_cast<int>(window.selected_tab_id.value),
                .windowId = static_cast<int>(window.id.value),
                .previousTabId = std::nullopt,
            };
            if(window.prev_selected_tab_id.value) {
                info.previousTabId = static_cast<int>(window.prev_selected_tab_id.value);
            }
            m_tab_windows[window.selected_tab_id.value] = window.id.value;
            onActivated.notify(v2::from_storage(info));
        });
}

void
TabsV2Impl::getCurrent(v2::Promise<rfl::Generic> promise)
{
    auto profile_world = m_profile_world.lock();
    if(!profile_world) {
        promise.resolve();
        return;
    }
    auto web_view_bridge = promise.webview().lock();
    if(!web_view_bridge) {
        promise.resolve();
        return;
    }
    const std::optional<int64_t> tab_id =
        web_view_bridge->web_view_tab_id();
    if(!tab_id) {
        promise.resolve();
        return;
    }

    rfl::Generic::Object tab;
    tab.insert(std::make_pair(std::string("id"), rfl::Generic(*tab_id)));
    tab.insert(std::make_pair(
        std::string("url"),
        rfl::Generic(web_view_bridge->web_view_uri())));
    promise.resolve(rfl::Generic(std::move(tab)));
}

void
TabsV2Impl::query(
    v2::Promise<std::vector<rfl::Generic>> promise,
    const v2::TabsQueryInfo&)
{
    auto profile_world = m_profile_world.lock();
    if(!profile_world) {
        promise.resolve(std::vector<rfl::Generic>{});
        return;
    }

    auto web_view_bridge = promise.webview().lock();
    const std::optional<int64_t> active_tab_id = web_view_bridge
        ? web_view_bridge->web_view_active_tab_id()
        : std::nullopt;
    if(active_tab_id) {
        resolve_active_tab(&profile_world->core_api(), promise, orion::TabId(*active_tab_id));
        return;
    }

    auto* runtime = profile_world->runtime();
    if(!runtime) {
        promise.resolve(std::vector<rfl::Generic>{});
        return;
    }
    orion::CoreApi* api = &profile_world->core_api();
    api->get_selected_window_id(
        runtime->profile_id(),
        [api, promise](orion::GetSelectedWindowIdReply selected_reply) {
            if(!selected_reply.window_exists) {
                promise.resolve(std::vector<rfl::Generic>{});
                return;
            }
            api->get_windows(
                {selected_reply.window_id},
                [api, promise](orion::GetWindowsReply windows_reply) {
                    if(windows_reply.windows.empty()) {
                        promise.resolve(std::vector<rfl::Generic>{});
                        return;
                    }
                    resolve_active_tab(
                        api, promise, windows_reply.windows.front().selected_tab_id);
                });
        });
}

} // namespace WebExtensions
