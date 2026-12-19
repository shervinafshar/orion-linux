#include <core/webextensions/private/tabs_v2.h>
#include <core/webextensions/extension.h>
#include <core/webextensions/runtime_impl.h>

#include <algorithm>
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

} // namespace

TabsV2Impl::~TabsV2Impl()
{
    *m_alive = false;
    if(m_api) {
        m_api->tabs_change().clear_observer(&m_tabs_observer);
        m_api->windows_change().clear_observer(&m_windows_observer);
    }
}

std::string
TabsV2Impl::script_source_for_extension(WebExtension*)
{
    return R"v2tabs(
(function(){
    const implementations = window.__webextensions_v2_implementations__ =
        window.__webextensions_v2_implementations__ || {};

    implementations["Tabs.TAB_ID_NONE"] = () => -1;
    implementations["Tabs.SPLIT_VIEW_ID_NONE"] = () => -1;
    implementations["Tabs.TAB_INDEX_NONE"] = () => -1;
    implementations["Tabs.MAX_CAPTURE_VISIBLE_TAB_CALLS_PER_SECOND"] = () => 2;
})();
)v2tabs";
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
        static_cast<WebExtensionsRuntimeImpl*>(this)->forget_tab(tab_id.value);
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

namespace {

// Copy of the TabsQueryInfo fields we support. The generated struct only
// holds pointers that do not outlive the call.
struct TabsQueryFilter {
    std::optional<bool> active;
    std::optional<bool> pinned;
    std::optional<bool> discarded;
    std::optional<bool> current_window;
    std::optional<int64_t> window_id;
    std::optional<int64_t> index;
    std::optional<std::string> title;
    std::vector<std::string> url_patterns;
};

constexpr int64_t WINDOW_ID_CURRENT = -2;

// Glob with '*' as the only wildcard, used for title and for the parts of
// a match pattern.
bool
glob_match(const std::string& pattern, const std::string& text)
{
    size_t p = 0, t = 0, star = std::string::npos, mark = 0;
    while(t < text.size()) {
        if(p < pattern.size() && pattern[p] == '*') {
            star = p++;
            mark = t;
        } else if(p < pattern.size() && pattern[p] == text[t]) {
            ++p; ++t;
        } else if(star != std::string::npos) {
            p = star + 1;
            t = ++mark;
        } else {
            return false;
        }
    }
    while(p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

// WebExtension match pattern: <all_urls> or scheme://host/path, where scheme
// may be '*' (http or https), host may be '*' or start with '*.', and the
// path is a glob. The port is ignored, as in Chrome.
bool
url_matches_pattern(const std::string& pattern, const std::string& url)
{
    if(pattern == "<all_urls>") {
        return url.starts_with("http://") || url.starts_with("https://")
            || url.starts_with("file://") || url.starts_with("ftp://");
    }
    const auto sep = pattern.find("://");
    const auto url_sep = url.find("://");
    if(sep == std::string::npos || url_sep == std::string::npos) return false;

    const std::string scheme = pattern.substr(0, sep);
    const std::string url_scheme = url.substr(0, url_sep);
    if(scheme == "*") {
        if(url_scheme != "http" && url_scheme != "https") return false;
    } else if(scheme != url_scheme) {
        return false;
    }

    const std::string rest = pattern.substr(sep + 3);
    const std::string url_rest = url.substr(url_sep + 3);
    const auto slash = rest.find('/');
    const auto url_slash = url_rest.find('/');
    const std::string host = rest.substr(0, slash);
    const std::string path = slash == std::string::npos ? "/" : rest.substr(slash);
    std::string url_host = url_rest.substr(0, url_slash);
    const std::string url_path = url_slash == std::string::npos ? "/" : url_rest.substr(url_slash);
    if(const auto at = url_host.rfind('@'); at != std::string::npos) url_host = url_host.substr(at + 1);
    if(!url_host.starts_with("[")) {
        if(const auto colon = url_host.find(':'); colon != std::string::npos) url_host = url_host.substr(0, colon);
    }

    if(host != "*") {
        if(host.starts_with("*.")) {
            const std::string base = host.substr(2);
            if(url_host != base && !url_host.ends_with("." + base)) return false;
        } else if(host != url_host) {
            return false;
        }
    }
    return glob_match(path, url_path);
}

bool
tab_matches(const TabsQueryFilter& filter, const orion::TabDto& tab, bool active, bool in_current_window)
{
    if(filter.active && *filter.active != active) return false;
    if(filter.pinned && *filter.pinned != tab.is_pinned) return false;
    if(filter.discarded && *filter.discarded != tab.is_suspended) return false;
    if(filter.current_window && *filter.current_window != in_current_window) return false;
    if(filter.index && *filter.index != tab.index) return false;
    if(filter.title && !glob_match(*filter.title, tab.name)) return false;
    if(!filter.url_patterns.empty()) {
        bool any = false;
        for(const auto& pattern : filter.url_patterns) {
            if(url_matches_pattern(pattern, tab.uri)) { any = true; break; }
        }
        if(!any) return false;
    }
    return true;
}

struct TabsQueryState {
    TabsQueryFilter filter;
    std::vector<orion::WindowDto> windows;
    size_t next = 0;
    int64_t current_window_id = 0;
    std::vector<rfl::Generic> result;
};

void
query_next_window(orion::CoreApi* api, std::shared_ptr<TabsQueryState> state,
    v2::Promise<std::vector<rfl::Generic>> promise)
{
    if(state->next >= state->windows.size()) {
        promise.resolve(std::move(state->result));
        return;
    }
    const orion::WindowDto window = state->windows[state->next++];
    api->get_tabs_by_query({ .window_id = window.id },
        [api, state, promise, window](orion::GetTabsReply reply) {
            const bool in_current = window.id.value == state->current_window_id;
            for(const auto& tab : reply.tabs) {
                const bool active = tab.id == window.selected_tab_id;
                if(tab_matches(state->filter, tab, active, in_current)) {
                    state->result.push_back(make_tab(tab, active));
                }
            }
            query_next_window(api, state, promise);
        });
}

} // namespace

void
TabsV2Impl::sendMessage(
    v2::Promise<rfl::Generic> promise, const int& tabId,
    const rfl::Generic& message, const v2::TabsSendMessageOptions* options)
{
    // TabsV2Impl and RuntimeImpl are both bases of WebExtensionsRuntimeImpl;
    // messaging state (listeners, pending replies) lives in RuntimeImpl.
    auto* runtime = static_cast<WebExtensionsRuntimeImpl*>(this);
    static_cast<RuntimeImpl*>(runtime)->send_message_to_tab(
        promise, tabId, message, options && options->frameId
            ? std::optional<int>(*options->frameId) : std::nullopt);
}

void
TabsV2Impl::query(
    v2::Promise<std::vector<rfl::Generic>> promise,
    const v2::TabsQueryInfo& query_info)
{
    auto profile_world = m_profile_world.lock();
    if(!profile_world) {
        promise.resolve(std::vector<rfl::Generic>{});
        return;
    }
    auto* runtime = profile_world->runtime();
    if(!runtime) {
        promise.resolve(std::vector<rfl::Generic>{});
        return;
    }

    auto state = std::make_shared<TabsQueryState>();
    auto& filter = state->filter;
    if(query_info.active) filter.active = *query_info.active;
    if(query_info.highlighted) filter.active = *query_info.highlighted;
    if(query_info.pinned) filter.pinned = *query_info.pinned;
    if(query_info.discarded) filter.discarded = *query_info.discarded;
    if(query_info.currentWindow) filter.current_window = *query_info.currentWindow;
    if(query_info.lastFocusedWindow) filter.current_window = *query_info.lastFocusedWindow;
    if(query_info.index) filter.index = *query_info.index;
    if(query_info.title) filter.title = *query_info.title;
    if(query_info.windowId) {
        if(*query_info.windowId == WINDOW_ID_CURRENT) filter.current_window = true;
        else filter.window_id = *query_info.windowId;
    }
    if(query_info.url) {
        if(auto s = query_info.url->to_string(); s) {
            filter.url_patterns.push_back(*s);
        } else if(auto arr = query_info.url->to_array(); arr) {
            for(const auto& item : *arr) {
                if(auto p = item.to_string(); p) filter.url_patterns.push_back(*p);
            }
        }
    }

    // The caller's window is "current"; a background page has none, so use
    // the selected window instead.
    auto web_view_bridge = promise.webview().lock();
    const std::optional<int64_t> caller_window_id = web_view_bridge
        ? web_view_bridge->web_view_window_id()
        : std::nullopt;

    orion::CoreApi* api = &profile_world->core_api();
    const orion::ProfileId profile_id = runtime->profile_id();
    const bool private_runtime = runtime->private_mode() == orion::PrivateMode::yes;

    api->get_selected_window_id(profile_id,
        [api, state, promise, profile_id, private_runtime, caller_window_id]
        (orion::GetSelectedWindowIdReply selected_reply) {
            state->current_window_id = caller_window_id
                ? *caller_window_id
                : (selected_reply.window_exists ? selected_reply.window_id.value : 0);

            api->get_windows_by_query(profile_id,
                [api, state, promise, private_runtime](orion::GetWindowsReply windows_reply) {
                    for(const auto& window : windows_reply.windows) {
                        // Only open windows of this runtime's mode; saved tab
                        // groups without a UI window are not "tabs" to extensions.
                        if(!window.has_ui_window) continue;
                        if(window.is_private != private_runtime) continue;
                        if(state->filter.window_id && *state->filter.window_id != window.id.value) continue;
                        state->windows.push_back(window);
                    }
                    query_next_window(api, state, promise);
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

void
TabsV2Impl::executeScript(
    v2::Promise<std::vector<rfl::Generic>> promise, const int* tabId, const v2::TabsInjectDetails& details)
{
    static_cast<WebExtensionsRuntimeImpl*>(this)->tabs_execute_script(promise, tabId, details);
}

void
TabsV2Impl::insertCSS(v2::Promise<void> promise, const int* tabId, const v2::TabsInjectDetails& details)
{
    static_cast<WebExtensionsRuntimeImpl*>(this)->tabs_inject_css(promise, tabId, details.code, details.file, false);
}

void
TabsV2Impl::removeCSS(v2::Promise<void> promise, const int* tabId, const v2::TabsRemoveCSSDetails& details)
{
    static_cast<WebExtensionsRuntimeImpl*>(this)->tabs_inject_css(promise, tabId, details.code, details.file, true);
}

} // namespace WebExtensions
