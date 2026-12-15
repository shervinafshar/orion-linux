#include <core/webextensions/private/tabs_v2.h>
#include <core/webextensions/extension.h>
#include <core/webextensions/runtime_impl.h>

#include <cctype>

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

void
TabsV2Impl::set_profile_world(
    std::weak_ptr<orion::bridge::ProfileWorld> profile_world)
{
    m_profile_world = profile_world;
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

namespace {

bool
has_scheme(const std::string& url)
{
    const auto colon = url.find(':');
    if(colon == std::string::npos || colon == 0) return false;
    for(size_t i = 0; i < colon; ++i) {
        const char c = url[i];
        if(!(std::isalnum(static_cast<unsigned char>(c)) || c == '+' || c == '-' || c == '.')) return false;
    }
    return true;
}

void
create_tab_in_window(
    orion::CoreApi* api,
    std::weak_ptr<orion::bridge::WebViewBridge> caller,
    orion::WindowId window_id, std::string url, bool active, bool pinned,
    std::function<void(std::optional<std::string>, rfl::Generic)> done)
{
    orion::CreateTabQuery query{};
    query.window_id = window_id;
    query.uri = url;
    query.is_pinned = pinned;
    api->create_tab(query,
        [api, caller, window_id, active, done](orion::CreateTabReply reply) {
            if(reply.err) {
                done(reply.err.message(), rfl::Generic());
                return;
            }
            // Must run before the tab change reaches the window's tab view.
            if(active) {
                if(auto bridge = caller.lock()) {
                    bridge->web_view_select_created_tab(window_id.value, reply.id.value);
                }
            }
            api->get_tabs({reply.id}, [active, done](orion::GetTabsReply tabs_reply) {
                if(tabs_reply.tabs.empty()) {
                    done(std::nullopt, rfl::Generic());
                    return;
                }
                done(std::nullopt, make_tab(tabs_reply.tabs.front(), active));
            });
        });
}

} // namespace

void
open_extension_tab(
    std::weak_ptr<orion::bridge::ProfileWorld> profile_world_weak,
    std::weak_ptr<orion::bridge::WebViewBridge> caller,
    const std::string& extension_id,
    std::string url,
    std::optional<int64_t> window_id,
    bool active,
    bool pinned,
    std::function<void(std::optional<std::string>, rfl::Generic)> done)
{
    auto profile_world = profile_world_weak.lock();
    auto* runtime = profile_world ? profile_world->runtime() : nullptr;
    if(!runtime) {
        done(std::string("Extension runtime is not available"), rfl::Generic());
        return;
    }
    if(url.empty()) url = "orion://newtab/";
    if(url.rfind("javascript:", 0) == 0) {
        done(std::string("javascript: URLs are not allowed"), rfl::Generic());
        return;
    }
    if(!has_scheme(url)) {
        // Relative to the extension: "options.html" or "/options.html".
        auto extension = runtime->extension_for_id(orion::ExtensionId(extension_id));
        if(!extension) {
            done(std::string("Unknown extension"), rfl::Generic());
            return;
        }
        while(!url.empty() && url.front() == '/') url.erase(0, 1);
        url = extension->resources().scheme() + "://" + extension_id + "/" + url;
    }

    orion::CoreApi* api = &profile_world->core_api();
    if(!window_id) {
        if(auto bridge = caller.lock()) window_id = bridge->web_view_window_id();
    }
    if(window_id) {
        create_tab_in_window(api, caller, orion::WindowId(*window_id), url, active, pinned, done);
        return;
    }
    // A background page has no window: use the selected one.
    api->get_selected_window_id(runtime->profile_id(),
        [api, caller, url, active, pinned, done](orion::GetSelectedWindowIdReply reply) {
            if(!reply.window_exists) {
                done(std::string("No window to open the tab in"), rfl::Generic());
                return;
            }
            create_tab_in_window(api, caller, reply.window_id, url, active, pinned, done);
        });
}

void
TabsV2Impl::create(
    v2::Promise<rfl::Generic> promise,
    const v2::TabsCreateProperties& props)
{
    std::optional<int64_t> window_id;
    // WINDOW_ID_CURRENT (-2) and other negatives mean the caller's window.
    if(props.windowId && *props.windowId >= 0) window_id = *props.windowId;
    const bool active = props.active ? *props.active : (props.selected ? *props.selected : true);
    const bool pinned = props.pinned ? *props.pinned : false;
    open_extension_tab(m_profile_world, promise.webview(), promise.extension_id(),
        props.url ? *props.url : std::string(), window_id, active, pinned,
        [promise](std::optional<std::string> error, rfl::Generic tab) {
            if(error) promise.reject(*error);
            else promise.resolve(std::move(tab));
        });
}

namespace {

// Looks up a tab that belongs to this runtime (open window of the same
// profile and private mode). done gets the tab and its window, or nullopt.
using OwnTabDone = std::function<void(std::optional<std::pair<orion::TabDto, orion::WindowDto>>)>;

void
find_own_tab(std::weak_ptr<orion::bridge::ProfileWorld> profile_world_weak, int64_t tab_id, OwnTabDone done)
{
    auto profile_world = profile_world_weak.lock();
    auto* runtime = profile_world ? profile_world->runtime() : nullptr;
    if(!runtime || tab_id <= 0) {
        done(std::nullopt);
        return;
    }
    orion::CoreApi* api = &profile_world->core_api();
    const orion::ProfileId profile_id = runtime->profile_id();
    const bool private_runtime = runtime->private_mode() == orion::PrivateMode::yes;
    api->get_tabs({orion::TabId(tab_id)},
        [api, profile_id, private_runtime, done](orion::GetTabsReply tabs_reply) {
            if(tabs_reply.tabs.empty()) {
                done(std::nullopt);
                return;
            }
            const orion::TabDto tab = tabs_reply.tabs.front();
            api->get_windows({tab.window_id},
                [tab, profile_id, private_runtime, done](orion::GetWindowsReply windows_reply) {
                    if(windows_reply.windows.empty()) {
                        done(std::nullopt);
                        return;
                    }
                    const orion::WindowDto& window = windows_reply.windows.front();
                    if(window.profile_id != profile_id || window.is_private != private_runtime
                        || !window.has_ui_window) {
                        done(std::nullopt);
                        return;
                    }
                    done(std::make_pair(tab, window));
                });
        });
}

std::string
no_tab_message(int64_t tab_id)
{
    return "No tab with id: " + std::to_string(tab_id) + ".";
}

} // namespace

void
TabsV2Impl::get(v2::Promise<rfl::Generic> promise, const int& tabId)
{
    const int64_t id = tabId;
    find_own_tab(m_profile_world, id, [promise, id](auto found) {
        if(!found) promise.reject(no_tab_message(id));
        else promise.resolve(make_tab(found->first, found->first.id == found->second.selected_tab_id));
    });
}

void
TabsV2Impl::update(
    v2::Promise<rfl::Generic> promise, const int* tabId,
    const v2::TabsUpdateProperties& props)
{
    // shortcut: url, muted, openerTabId and the other properties are not
    // applied (the core has no navigate-from-extension call yet); only
    // active/highlighted/selected and pinned are. Reject a url so the caller
    // does not assume it navigated. Upgrade when a navigate call exists.
    if(props.url) {
        promise.reject("tabs.update: the url property is not supported");
        return;
    }
    std::optional<int64_t> id;
    if(tabId) id = *tabId;
    else if(auto bridge = promise.webview().lock()) id = bridge->web_view_active_tab_id();
    if(!id) {
        promise.reject("tabs.update: no tab to update");
        return;
    }
    const bool activate = (props.active && *props.active)
        || (props.highlighted && *props.highlighted) || (props.selected && *props.selected);
    const std::optional<bool> pinned = props.pinned ? std::optional<bool>(*props.pinned) : std::nullopt;
    auto profile_world = m_profile_world.lock();
    if(!profile_world) {
        promise.reject(no_tab_message(*id));
        return;
    }
    orion::CoreApi* api = &profile_world->core_api();
    const int64_t tab_id = *id;
    find_own_tab(m_profile_world, tab_id, [api, promise, tab_id, activate, pinned](auto found) {
        if(!found) {
            promise.reject(no_tab_message(tab_id));
            return;
        }
        const orion::TabDto tab = found->first;
        const orion::WindowDto window = found->second;
        auto finish = [api, promise, tab_id]() {
            api->get_tabs({orion::TabId(tab_id)}, [api, promise](orion::GetTabsReply reply) {
                if(reply.tabs.empty()) {
                    promise.resolve(rfl::Generic());
                    return;
                }
                const orion::TabDto updated = reply.tabs.front();
                api->get_windows({updated.window_id}, [promise, updated](orion::GetWindowsReply windows) {
                    const bool active = !windows.windows.empty()
                        && windows.windows.front().selected_tab_id == updated.id;
                    promise.resolve(make_tab(updated, active));
                });
            });
        };
        auto select = [api, tab, window, activate, finish]() {
            if(!activate || window.selected_tab_id == tab.id) {
                finish();
                return;
            }
            orion::UpdateWindowQuery query{};
            query.id = window.id;
            query.selected_tab_id = tab.id;
            query.update_selected_tab_id = true;
            api->update_window(query, [finish](orion::Error) { finish(); });
        };
        if(pinned && *pinned != tab.is_pinned) {
            orion::UpdateTabQuery query{};
            query.id = tab.id;
            query.window_id = tab.window_id;
            query.is_pinned = *pinned;
            query.update_is_pinned = true;
            api->update_tab(query, [select](orion::Error) { select(); });
        } else {
            select();
        }
    });
}

void
TabsV2Impl::remove(v2::Promise<void> promise, const rfl::Generic& tab_ids)
{
    std::vector<int64_t> ids;
    if(auto one = tab_ids.to_int(); one) {
        ids.push_back(*one);
    } else if(auto arr = tab_ids.to_array(); arr) {
        for(const auto& item : *arr) {
            if(auto v = item.to_int(); v) ids.push_back(*v);
        }
    }
    auto profile_world = m_profile_world.lock();
    if(!profile_world || ids.empty()) {
        promise.resolve();
        return;
    }
    orion::CoreApi* api = &profile_world->core_api();
    struct State { std::vector<orion::TabId> owned; std::optional<std::string> error; size_t pending; };
    auto state = std::make_shared<State>();
    state->pending = ids.size();
    for(const int64_t id : ids) {
        find_own_tab(m_profile_world, id, [api, promise, state, id](auto found) {
            if(found) state->owned.push_back(found->first.id);
            else if(!state->error) state->error = no_tab_message(id);
            if(--state->pending) return;
            if(state->error) {
                promise.reject(*state->error);
                return;
            }
            api->delete_tabs(state->owned, [promise](orion::Error err) {
                if(err) promise.reject(err.message());
                else promise.resolve();
            });
        });
    }
}

} // namespace WebExtensions
