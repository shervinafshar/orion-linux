#include <core/webextensions/private/webnavigation_v2.h>
#include <core/webextensions/runtime_impl.h>

#include <rfl/json.hpp>

#include <cctype>
#include <chrono>
#include <optional>
#include <regex>
#include <vector>

namespace WebExtensions {

namespace {

double
now_ms()
{
    using namespace std::chrono;
    return static_cast<double>(duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count());
}

struct ParsedUrl {
    std::string scheme;
    std::string host;
    std::optional<int> port;
    std::string path;
    std::string query;
    std::string without_fragment;
};

int
default_port(const std::string& scheme)
{
    if(scheme == "http" || scheme == "ws") return 80;
    if(scheme == "https" || scheme == "wss") return 443;
    if(scheme == "ftp") return 21;
    return -1;
}

ParsedUrl
parse_url(const std::string& url)
{
    ParsedUrl parsed;
    parsed.without_fragment = url.substr(0, url.find('#'));
    const std::string& u = parsed.without_fragment;
    const size_t colon = u.find(':');
    if(colon == std::string::npos) return parsed;
    parsed.scheme = u.substr(0, colon);
    for(auto& c : parsed.scheme) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    size_t rest = colon + 1;
    if(u.compare(rest, 2, "//") == 0) {
        rest += 2;
        const size_t authority_end = u.find_first_of("/?", rest);
        std::string authority = u.substr(rest, authority_end == std::string::npos ? std::string::npos : authority_end - rest);
        if(const size_t at = authority.rfind('@'); at != std::string::npos) authority.erase(0, at + 1);
        const size_t port_colon = authority.rfind(':');
        const bool ipv6 = !authority.empty() && authority.front() == '[';
        const size_t ipv6_end = ipv6 ? authority.find(']') : std::string::npos;
        if(port_colon != std::string::npos && (!ipv6 || port_colon > ipv6_end)) {
            try { parsed.port = std::stoi(authority.substr(port_colon + 1)); } catch(...) {}
            authority.erase(port_colon);
        }
        for(auto& c : authority) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        parsed.host = authority;
        rest = authority_end == std::string::npos ? u.size() : authority_end;
    }
    const size_t query = u.find('?', rest);
    parsed.path = u.substr(rest, query == std::string::npos ? std::string::npos : query - rest);
    if(query != std::string::npos) parsed.query = u.substr(query + 1);
    if(!parsed.port) {
        const int port = default_port(parsed.scheme);
        if(port >= 0) parsed.port = port;
    }
    return parsed;
}

bool
starts_with(const std::string& s, const std::string& p) { return s.compare(0, p.size(), p) == 0; }
bool
ends_with(const std::string& s, const std::string& p) { return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0; }

// One events.UrlFilter: every condition present must hold.
bool
url_filter_matches(const rfl::Generic::Object& filter, const ParsedUrl& url)
{
    auto str = [&filter](const char* key) -> std::optional<std::string> {
        auto value = filter.get(key);
        if(!value) return std::nullopt;
        auto s = value->to_string();
        return s ? std::optional<std::string>(*s) : std::nullopt;
    };
    struct Component { const char* name; const std::string& value; };
    // Chrome compares hosts case-insensitively; the parsed host is lower case.
    const Component components[] = {{"host", url.host}, {"path", url.path}, {"query", url.query}, {"url", url.without_fragment}};
    for(const auto& component : components) {
        const std::string base = component.name;
        if(auto v = str((base + "Contains").c_str()); v && component.value.find(*v) == std::string::npos) return false;
        if(auto v = str((base + "Equals").c_str()); v && component.value != *v) return false;
        if(auto v = str((base + "Prefix").c_str()); v && !starts_with(component.value, *v)) return false;
        if(auto v = str((base + "Suffix").c_str()); v && !ends_with(component.value, *v)) return false;
    }
    try {
        if(auto v = str("urlMatches"); v && !std::regex_search(url.without_fragment, std::regex(*v))) return false;
        if(auto v = str("originAndPathMatches")) {
            std::string origin_and_path = url.scheme + "://" + url.host;
            if(url.port && *url.port != default_port(url.scheme)) origin_and_path += ":" + std::to_string(*url.port);
            origin_and_path += url.path;
            if(!std::regex_search(origin_and_path, std::regex(*v))) return false;
        }
    } catch(const std::regex_error&) {
        return false;
    }
    if(auto schemes = filter.get("schemes"); schemes) {
        auto list = schemes->to_array();
        if(!list) return false;
        bool found = false;
        for(const auto& scheme : *list) {
            if(auto s = scheme.to_string(); s && *s == url.scheme) found = true;
        }
        if(!found) return false;
    }
    if(auto ports = filter.get("ports"); ports) {
        auto list = ports->to_array();
        if(!list || !url.port) return false;
        bool found = false;
        for(const auto& port : *list) {
            if(auto p = port.to_int(); p && *p == *url.port) found = true;
            if(auto range = port.to_array(); range && range->size() == 2) {
                auto lo = (*range)[0].to_int();
                auto hi = (*range)[1].to_int();
                if(lo && hi && *lo <= *url.port && *url.port <= *hi) found = true;
            }
        }
        if(!found) return false;
    }
    return true;
}

// Registration arguments are {"filters": {"url": [UrlFilter, ...]}}. No
// filters, or an empty url list, matches every URL; otherwise any one
// UrlFilter must match.
bool
registration_matches(const std::string& arguments_json, const ParsedUrl& url)
{
    auto arguments = rfl::json::read<rfl::Generic>(arguments_json);
    if(!arguments) return true;
    auto object = arguments->to_object();
    if(!object) return true;
    auto filters = object->get("filters");
    if(!filters) return true;
    auto filters_object = filters->to_object();
    if(!filters_object) return true;
    auto url_filters = filters_object->get("url");
    if(!url_filters) return true;
    auto list = url_filters->to_array();
    if(!list || list->empty()) return true;
    for(const auto& entry : *list) {
        if(auto filter = entry.to_object(); filter && url_filter_matches(*filter, url)) return true;
    }
    return false;
}

} // namespace

template<typename Details>
void
WebNavigationV2Impl::notify_matching(v2::Listener<Details>& listener, const std::string& url, const Details& details)
{
    auto* runtime = static_cast<WebExtensionsRuntimeImpl*>(this);
    const ParsedUrl parsed = parse_url(url);
    for(const auto& weak_extension : runtime->get_extensions().value_or(WebExtensionList())) {
        auto extension = weak_extension.lock();
        if(!extension) continue;
        listener.notify_extension_if(extension->extension_id().value,
            [&parsed](orion::bridge::WebViewBridge&, const auto& registration) {
                return registration_matches(registration.arguments_json, parsed);
            },
            details);
    }
}

void
WebNavigationV2Impl::on_navigation(int64_t tab_id, const WebNavigationEvent& event)
{
    const int tab = static_cast<int>(tab_id);
    const double time_stamp = now_ms();

    auto event_details = [&]() {
        return v2::WebNavigationEventDetailsStorage{
            .tabId = tab,
            .url = event.url,
            .frameId = 0,
            .parentFrameId = -1,
            .processId = std::nullopt,
            .timeStamp = time_stamp,
            .documentId = std::nullopt,
            .parentDocumentId = std::nullopt,
            .documentLifecycle = std::string("active"),
            .frameType = std::string("outermost_frame"),
        };
    };
    auto committed_details = [&]() {
        std::vector<std::string> qualifiers;
        if(event.forward_back) qualifiers.push_back("forward_back");
        return v2::WebNavigationCommittedDetailsStorage{
            .tabId = tab,
            .url = event.url,
            .frameId = 0,
            .parentFrameId = -1,
            .processId = std::nullopt,
            .timeStamp = time_stamp,
            .transitionType = event.transition_type,
            .transitionQualifiers = std::move(qualifiers),
            .documentId = std::nullopt,
            .parentDocumentId = std::nullopt,
            .documentLifecycle = std::string("active"),
            .frameType = std::string("outermost_frame"),
        };
    };

    switch(event.type) {
        case WebNavigationEventType::before_navigate: {
            const auto storage = event_details();
            notify_matching(onBeforeNavigate, event.url, v2::from_storage(storage));
            break;
        }
        case WebNavigationEventType::committed: {
            m_frames[tab_id] = FrameState{.url = event.url, .error_occurred = false};
            // A new main-frame document: the frames of the old one are gone.
            m_child_frames.erase(tab_id);
            const auto storage = committed_details();
            notify_matching(onCommitted, event.url, v2::from_storage(storage));
            break;
        }
        case WebNavigationEventType::dom_content_loaded: {
            const auto storage = event_details();
            notify_matching(onDOMContentLoaded, event.url, v2::from_storage(storage));
            break;
        }
        case WebNavigationEventType::completed: {
            const auto storage = event_details();
            notify_matching(onCompleted, event.url, v2::from_storage(storage));
            break;
        }
        case WebNavigationEventType::error_occurred: {
            auto& frame = m_frames[tab_id];
            frame.error_occurred = true;
            if(frame.url.empty()) frame.url = event.url;
            const v2::WebNavigationErrorDetailsStorage storage{
                .tabId = tab,
                .url = event.url,
                .frameId = 0,
                .parentFrameId = -1,
                .processId = std::nullopt,
                .timeStamp = time_stamp,
                .error = event.error,
                .documentId = std::nullopt,
                .parentDocumentId = std::nullopt,
                .documentLifecycle = std::string("active"),
                .frameType = std::string("outermost_frame"),
            };
            notify_matching(onErrorOccurred, event.url, v2::from_storage(storage));
            break;
        }
        case WebNavigationEventType::reference_fragment_updated: {
            m_frames[tab_id].url = event.url;
            const auto storage = committed_details();
            notify_matching(onReferenceFragmentUpdated, event.url, v2::from_storage(storage));
            break;
        }
        case WebNavigationEventType::history_state_updated: {
            m_frames[tab_id].url = event.url;
            const auto storage = committed_details();
            notify_matching(onHistoryStateUpdated, event.url, v2::from_storage(storage));
            break;
        }
    }
}

void
WebNavigationV2Impl::add_child_frame(int64_t tab_id, int frame_id, int parent_frame_id, std::string url)
{
    if(frame_id <= 0) return;
    auto& frames = m_child_frames[tab_id];
    if(frames.size() >= kMaxChildFramesPerTab && frames.find(frame_id) == frames.end()) return;
    frames[frame_id] = ChildFrame{parent_frame_id, std::move(url)};
}

void
WebNavigationV2Impl::remove_child_frame(int64_t tab_id, int frame_id)
{
    auto it = m_child_frames.find(tab_id);
    if(it == m_child_frames.end()) return;
    it->second.erase(frame_id);
    if(it->second.empty()) m_child_frames.erase(it);
}

void
WebNavigationV2Impl::forget_tab(int64_t tab_id)
{
    m_frames.erase(tab_id);
    m_child_frames.erase(tab_id);
}

namespace {

// The v2 *Details types only point into their *Storage, so the storage must
// outlive the resolve call.
v2::WebNavigationFrameDetailsStorage
main_frame_storage(int tab_id, const std::string& url, bool error_occurred)
{
    return v2::WebNavigationFrameDetailsStorage{
        .errorOccurred = error_occurred,
        .url = url,
        .parentFrameId = -1,
        .frameId = 0,
        .tabId = tab_id,
        .processId = std::nullopt,
        .documentId = std::nullopt,
        .parentDocumentId = std::nullopt,
        .documentLifecycle = std::string("active"),
        .frameType = std::string("outermost_frame"),
    };
}

v2::WebNavigationFrameDetailsStorage
child_frame_storage(int tab_id, int frame_id, int parent_frame_id, const std::string& url)
{
    return v2::WebNavigationFrameDetailsStorage{
        .errorOccurred = false,
        .url = url,
        .parentFrameId = parent_frame_id,
        .frameId = frame_id,
        .tabId = tab_id,
        .processId = std::nullopt,
        .documentId = std::nullopt,
        .parentDocumentId = std::nullopt,
        .documentLifecycle = std::string("active"),
        .frameType = std::string("sub_frame"),
    };
}

} // namespace

void
WebNavigationV2Impl::getFrame(
    v2::Promise<v2::WebNavigationFrameDetails> promise,
    const v2::WebNavigationGetFrameDetails& details)
{
    if(details.frameId == 0) {
        auto it = m_frames.find(details.tabId);
        if(it == m_frames.end()) {
            promise.resolve();
            return;
        }
        const auto storage = main_frame_storage(details.tabId, it->second.url, it->second.error_occurred);
        promise.resolve(v2::from_storage(storage));
        return;
    }
    auto tab = m_child_frames.find(details.tabId);
    if(tab == m_child_frames.end()) {
        promise.resolve();
        return;
    }
    auto frame = tab->second.find(details.frameId);
    if(frame == tab->second.end()) {
        promise.resolve();
        return;
    }
    const auto storage = child_frame_storage(
        details.tabId, details.frameId, frame->second.parent_frame_id, frame->second.url);
    promise.resolve(v2::from_storage(storage));
}

void
WebNavigationV2Impl::getAllFrames(
    v2::Promise<std::vector<v2::WebNavigationFrameDetails>> promise,
    const v2::WebNavigationGetAllFramesDetails& details)
{
    auto it = m_frames.find(details.tabId);
    if(it == m_frames.end()) {
        promise.resolve(std::vector<v2::WebNavigationFrameDetails>{});
        return;
    }
    std::vector<v2::WebNavigationFrameDetailsStorage> storages;
    storages.push_back(main_frame_storage(details.tabId, it->second.url, it->second.error_occurred));
    if(auto tab = m_child_frames.find(details.tabId); tab != m_child_frames.end()) {
        for(const auto& [frame_id, frame] : tab->second) {
            storages.push_back(child_frame_storage(details.tabId, frame_id, frame.parent_frame_id, frame.url));
        }
    }
    std::vector<v2::WebNavigationFrameDetails> result;
    result.reserve(storages.size());
    for(const auto& storage : storages) result.push_back(v2::from_storage(storage));
    promise.resolve(std::move(result));
}

} // namespace WebExtensions
