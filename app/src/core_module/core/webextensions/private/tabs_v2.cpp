#include <core/webextensions/private/tabs_v2.h>
#include <core/webextensions/runtime_impl.h>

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
    const rfl::Generic& message, const v2::TabsSendMessageOptions*)
{
    // TabsV2Impl and RuntimeImpl are both bases of WebExtensionsRuntimeImpl;
    // messaging state (listeners, pending replies) lives in RuntimeImpl.
    auto* runtime = static_cast<WebExtensionsRuntimeImpl*>(this);
    static_cast<RuntimeImpl*>(runtime)->send_message_to_tab(promise, tabId, message);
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

} // namespace WebExtensions
