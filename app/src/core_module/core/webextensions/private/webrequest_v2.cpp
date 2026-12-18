#include <core/webextensions/private/webrequest_v2.h>
#include <core/webextensions/runtime_impl.h>

#include <rfl/json.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <optional>

namespace WebExtensions {

namespace {

double
now_ms()
{
    using namespace std::chrono;
    return static_cast<double>(duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count());
}

struct UrlParts {
    std::string scheme;
    std::string host;
    std::string path; // path, query included, starting with "/"
};

UrlParts
split_url(const std::string& url)
{
    UrlParts parts;
    const std::string u = url.substr(0, url.find('#'));
    const size_t colon = u.find("://");
    if(colon == std::string::npos) return parts;
    parts.scheme = u.substr(0, colon);
    const size_t host_start = colon + 3;
    const size_t path_start = u.find_first_of("/?", host_start);
    std::string authority = u.substr(host_start, path_start == std::string::npos ? std::string::npos : path_start - host_start);
    if(const size_t at = authority.rfind('@'); at != std::string::npos) authority.erase(0, at + 1);
    const bool ipv6 = !authority.empty() && authority.front() == '[';
    const size_t port = authority.rfind(':');
    if(port != std::string::npos && (!ipv6 || port > authority.find(']'))) authority.erase(port);
    parts.host = authority;
    for(auto& c : parts.scheme) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for(auto& c : parts.host) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    parts.path = path_start == std::string::npos ? "/" : u.substr(path_start);
    if(!parts.path.empty() && parts.path.front() == '?') parts.path = "/" + parts.path;
    return parts;
}

// Glob with '*' only (match patterns use no other wildcard).
bool
glob_match(const std::string& pattern, const std::string& text)
{
    size_t p = 0, t = 0, star = std::string::npos, mark = 0;
    while(t < text.size()) {
        if(p < pattern.size() && (pattern[p] == text[t])) { ++p; ++t; }
        else if(p < pattern.size() && pattern[p] == '*') { star = p++; mark = t; }
        else if(star != std::string::npos) { p = star + 1; t = ++mark; }
        else return false;
    }
    while(p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

// A WebExtension match pattern: <all_urls> or scheme://host/path.
bool
pattern_matches(const std::string& pattern, const UrlParts& url)
{
    if(url.scheme.empty()) return false;
    const bool web_scheme = url.scheme == "http" || url.scheme == "https" || url.scheme == "ws" || url.scheme == "wss";
    if(pattern == "<all_urls>") return web_scheme;
    const size_t sep = pattern.find("://");
    if(sep == std::string::npos) return false;
    const std::string scheme = pattern.substr(0, sep);
    const size_t path_start = pattern.find('/', sep + 3);
    const std::string host = pattern.substr(sep + 3, path_start == std::string::npos ? std::string::npos : path_start - sep - 3);
    const std::string path = path_start == std::string::npos ? "/*" : pattern.substr(path_start);

    if(scheme == "*") {
        if(!web_scheme) return false;
    } else if(scheme != url.scheme) {
        return false;
    }
    if(host != "*") {
        if(host.rfind("*.", 0) == 0) {
            const std::string base = host.substr(2);
            if(url.host != base && !(url.host.size() > base.size()
                && url.host.compare(url.host.size() - base.size() - 1, base.size() + 1, "." + base) == 0)) return false;
        } else if(host != url.host) {
            return false;
        }
    }
    return glob_match(path, url.path);
}

struct HostPermissionManifest {
    std::optional<std::vector<std::string>> host_permissions;
    std::optional<std::vector<rfl::Generic>> permissions;
};

std::optional<std::vector<std::string>>
string_list(const rfl::Generic::Object& object, const char* key)
{
    auto value = object.get(key);
    if(!value) return std::nullopt;
    auto list = value->to_array();
    if(!list) return std::nullopt;
    std::vector<std::string> out;
    for(const auto& item : *list) {
        if(auto s = item.to_string()) out.push_back(*s);
    }
    return out;
}

// addListener(callback, filter, extraInfoSpec): {"filter": {urls, types, tabId, ...}}.
bool
registration_matches(const std::string& arguments_json, int64_t tab_id, const UrlParts& url, const std::string& type)
{
    auto arguments = rfl::json::read<rfl::Generic>(arguments_json);
    if(!arguments) return false;
    auto object = arguments->to_object();
    if(!object) return false;
    auto filter_value = object->get("filter");
    if(!filter_value) return false; // the filter is required
    auto filter = filter_value->to_object();
    if(!filter) return false;

    auto urls = string_list(*filter, "urls");
    if(!urls) return false;
    if(!std::any_of(urls->begin(), urls->end(), [&](const std::string& p){ return pattern_matches(p, url); })) return false;

    if(auto types = string_list(*filter, "types"); types && !types->empty()) {
        if(std::find(types->begin(), types->end(), type) == types->end()) return false;
    }
    if(auto tab = filter->get("tabId")) {
        if(auto id = tab->to_int(); id && *id != tab_id) return false;
    }
    return true;
}

// True when the registration's extraInfoSpec asks for "blocking".
bool
registration_blocking(const std::string& arguments_json)
{
    auto arguments = rfl::json::read<rfl::Generic>(arguments_json);
    if(!arguments) return false;
    auto object = arguments->to_object();
    if(!object) return false;
    auto spec = string_list(*object, "extraInfoSpec");
    return spec && std::find(spec->begin(), spec->end(), "blocking") != spec->end();
}

// A blocking listener's return value: {cancel: true} or {redirectUrl: "..."}.
void
merge_response(WebRequestDecision& decision, const std::string& response_json)
{
    auto response = rfl::json::read<rfl::Generic>(response_json);
    if(!response) return;
    auto object = response->to_object();
    if(!object) return;
    if(auto cancel = object->get("cancel"); cancel && cancel->to_bool() && *cancel->to_bool()) decision.cancel = true;
    if(decision.redirect_url.empty()) {
        if(auto redirect = object->get("redirectUrl"); redirect && redirect->to_string()) decision.redirect_url = *redirect->to_string();
    }
}

// True when the registration's filter has a url pattern for web traffic
// (http, https, ws, wss, <all_urls>). Extensions often register an early
// listener for their own moz-extension:// resources; that one says nothing
// about the listener that filters pages.
bool
registration_sees_web(const std::string& arguments_json)
{
    auto arguments = rfl::json::read<rfl::Generic>(arguments_json);
    if(!arguments) return false;
    auto object = arguments->to_object();
    if(!object) return false;
    auto filter = object->get("filter");
    if(!filter) return false;
    auto filter_object = filter->to_object();
    if(!filter_object) return false;
    auto urls = string_list(*filter_object, "urls");
    if(!urls) return false;
    return std::any_of(urls->begin(), urls->end(), [](const std::string& p) {
        return p == "<all_urls>" || p.rfind("*://", 0) == 0 || p.rfind("http://", 0) == 0 || p.rfind("https://", 0) == 0
            || p.rfind("ws://", 0) == 0 || p.rfind("wss://", 0) == 0;
    });
}

} // namespace

const std::vector<std::string>&
WebRequestV2Impl::host_patterns(const std::shared_ptr<WebExtension>& extension)
{
    const std::string id = extension->extension_id().value;
    if(auto it = m_host_patterns.find(id); it != m_host_patterns.end()) return it->second;

    std::vector<std::string> patterns;
    for(const auto& permission : extension->permissions()) {
        if(permission == "<all_urls>" || permission.find("://") != std::string::npos) patterns.push_back(permission);
    }
    if(const auto data = extension->resources().data_for_path("manifest.json")) {
        const std::string json(reinterpret_cast<const char*>(data->data), data->datalen);
        if(auto manifest = rfl::json::read<HostPermissionManifest>(json)) {
            for(const auto& p : manifest->host_permissions.value_or(std::vector<std::string>())) patterns.push_back(p);
            // Manifest V2 lists host patterns among "permissions".
            for(const auto& p : manifest->permissions.value_or(std::vector<rfl::Generic>())) {
                if(auto s = p.to_string(); s && (*s == "<all_urls>" || s->find("://") != std::string::npos)) {
                    patterns.push_back(*s);
                }
            }
        }
    }
    return m_host_patterns.emplace(id, std::move(patterns)).first->second;
}

void
WebRequestV2Impl::on_request(int64_t tab_id, const WebRequestEvent& event, std::function<void(WebRequestDecision)> done)
{
    auto* runtime = static_cast<WebExtensionsRuntimeImpl*>(this);
    const UrlParts url = split_url(event.url);
    const int tab = static_cast<int>(tab_id);
    const double time_stamp = now_ms();
    const int frame_id = event.main_frame ? 0 : (event.resource_type == "sub_frame" ? 1 : 0);
    const int parent_frame_id = event.main_frame ? -1 : (event.resource_type == "sub_frame" ? 0 : -1);

    // The page a subresource belongs to. shortcut: thirdParty compares host
    // names, not registrable domains; upgrade when a public suffix list is at hand.
    const UrlParts document = split_url(event.document_url);
    const std::optional<std::string> document_url =
        event.document_url.empty() ? std::nullopt : std::optional<std::string>(event.document_url);
    const std::optional<std::string> initiator = event.document_url.empty() || document.host.empty()
        ? std::nullopt
        : std::optional<std::string>(document.scheme + "://" + document.host);
    const bool third_party = !event.document_url.empty() && document.host != url.host;
    const std::string frame_type = frame_id == 0 ? "outermost_frame" : "sub_frame";

    std::string request_id;
    if(event.type == WebRequestEventType::completed) {
        auto it = m_main_request_ids.find(tab_id);
        if(it == m_main_request_ids.end()) return; // no request seen for this document
        request_id = it->second;
        m_main_request_ids.erase(it);
    } else {
        request_id = std::to_string(m_next_request_id++);
        if(event.main_frame) m_main_request_ids[tab_id] = request_id;
    }

    // Each extension gets the event only for URLs within its host permissions.
    auto for_each_allowed = [&](auto&& notify) {
        for(const auto& weak_extension : runtime->get_extensions().value_or(WebExtensionList())) {
            auto extension = weak_extension.lock();
            if(!extension) continue;
            const auto& patterns = host_patterns(extension);
            if(!std::any_of(patterns.begin(), patterns.end(), [&](const std::string& p){ return pattern_matches(p, url); })) continue;
            notify(extension->extension_id().value);
        }
    };
    // Blocking listeners are called separately, with a reply (below).
    auto matches = [&](orion::bridge::WebViewBridge&, const auto& registration) {
        return registration_matches(registration.arguments_json, tab_id, url, event.resource_type)
            && !registration_blocking(registration.arguments_json);
    };

    if(event.type == WebRequestEventType::before_request) {
        const v2::WebRequestOnBeforeRequestDetailsStorage before{
            .requestId = request_id,
            .url = event.url,
            .method = event.method,
            .frameId = frame_id,
            .parentFrameId = parent_frame_id,
            .tabId = tab,
            .type = event.resource_type,
            .timeStamp = time_stamp,
            .requestBody = std::nullopt,
            .documentId = std::nullopt,
            .parentDocumentId = std::nullopt,
            .documentLifecycle = std::string("active"),
            .frameType = frame_type,
            .initiator = initiator,
            .incognito = std::nullopt,
            .cookieStoreId = std::nullopt,
            .originUrl = document_url,
            .documentUrl = document_url,
            .urlClassification = std::nullopt,
            .thirdParty = third_party,
        };
        std::vector<rfl::Generic> headers;
        for(const auto& [name, value] : event.request_headers) {
            rfl::Generic::Object header;
            header["name"] = name;
            header["value"] = value;
            headers.emplace_back(header);
        }
        const v2::WebRequestOnBeforeSendHeadersDetailsStorage send_headers{
            .requestId = request_id,
            .url = event.url,
            .method = event.method,
            .frameId = frame_id,
            .parentFrameId = parent_frame_id,
            .tabId = tab,
            .type = event.resource_type,
            .timeStamp = time_stamp,
            .requestHeaders = std::move(headers),
            .documentId = std::nullopt,
            .parentDocumentId = std::nullopt,
            .documentLifecycle = std::string("active"),
            .frameType = frame_type,
            .initiator = initiator,
            .incognito = std::nullopt,
            .cookieStoreId = std::nullopt,
            .originUrl = document_url,
            .documentUrl = document_url,
            .urlClassification = std::nullopt,
            .thirdParty = third_party,
        };
        for_each_allowed([&](const std::string& extension_id) {
            onBeforeRequest.notify_extension_if(extension_id, matches, v2::from_storage(before));
            onBeforeSendHeaders.notify_extension_if(extension_id, matches, v2::from_storage(send_headers));
        });
        if(!done) return;

        auto pending = std::make_shared<PendingDecision>();
        pending->done = std::move(done);
        const auto details = v2::from_storage(before);
        for_each_allowed([&](const std::string& extension_id) {
            if(pending->finished) return;
            onBeforeRequest.for_each_extension_registration(extension_id,
                [&](orion::bridge::WebViewBridge& webview, int listener, const auto& registration) {
                    if(!registration_matches(registration.arguments_json, tab_id, url, event.resource_type)
                        || !registration_blocking(registration.arguments_json)) return;
                    const uint64_t token = m_next_token++;
                    m_pending_tokens[token] = PendingToken{pending, extension_id};
                    ++pending->remaining;
                    onBeforeRequest.notify_one_reply(webview, listener, registration.script_world, std::to_string(token), details);
                });
        });
        if(pending->remaining == 0) {
            pending->finished = true;
            pending->done({});
        }
        // shortcut: replies that never come leave tokens behind; drop the oldest past 4096.
        while(m_pending_tokens.size() > 4096) m_pending_tokens.erase(m_pending_tokens.begin());
        return;
    }

    const v2::WebRequestOnCompletedDetailsStorage completed{
        .requestId = request_id,
        .url = event.url,
        .method = event.method,
        .frameId = 0,
        .parentFrameId = -1,
        .tabId = tab,
        .type = std::string("main_frame"),
        .timeStamp = time_stamp,
        .fromCache = false,
        .statusCode = event.status_code,
        .statusLine = std::string(),
        .ip = std::nullopt,
        .responseHeaders = std::nullopt,
        .documentId = std::nullopt,
        .parentDocumentId = std::nullopt,
        .documentLifecycle = std::string("active"),
        .frameType = std::string("outermost_frame"),
        .initiator = std::nullopt,
        .incognito = std::nullopt,
        .cookieStoreId = std::nullopt,
        .originUrl = std::nullopt,
        .documentUrl = std::nullopt,
        .urlClassification = rfl::Generic(rfl::Generic::Object()),
        .thirdParty = false,
        .requestSize = 0,
        .responseSize = 0,
    };
    for_each_allowed([&](const std::string& extension_id) {
        onCompleted.notify_extension_if(extension_id, matches, v2::from_storage(completed));
    });
}

std::string
WebRequestV2Impl::script_source_for_extension(WebExtension*)
{
    // Chrome's names; each value is the extraInfoSpec string.
    return R"v2webrequest(
(function(){
    const implementations = window.__webextensions_v2_implementations__ =
        window.__webextensions_v2_implementations__ || {};
    const options = {
        OnBeforeRequestOptions: ["BLOCKING", "REQUEST_BODY", "EXTRA_HEADERS"],
        OnBeforeSendHeadersOptions: ["REQUEST_HEADERS", "BLOCKING", "EXTRA_HEADERS"],
        OnSendHeadersOptions: ["REQUEST_HEADERS", "EXTRA_HEADERS"],
        OnHeadersReceivedOptions: ["BLOCKING", "RESPONSE_HEADERS", "EXTRA_HEADERS"],
        OnAuthRequiredOptions: ["RESPONSE_HEADERS", "BLOCKING", "ASYNC_BLOCKING", "EXTRA_HEADERS"],
        OnResponseStartedOptions: ["RESPONSE_HEADERS", "EXTRA_HEADERS"],
        OnBeforeRedirectOptions: ["RESPONSE_HEADERS", "EXTRA_HEADERS"],
        OnCompletedOptions: ["RESPONSE_HEADERS", "EXTRA_HEADERS"],
        OnErrorOccurredOptions: ["EXTRA_HEADERS"]
    };
    for(const [name, keys] of Object.entries(options)) {
        implementations["WebRequest." + name] = () => {
            const result = {};
            for(const key of keys) {
                result[key] = key.toLowerCase().replace(/_([a-z])/g, (m, c) => c.toUpperCase());
            }
            return result;
        };
    }
    implementations["WebRequest.MAX_HANDLER_BEHAVIOR_CHANGED_CALLS_PER_10_MINUTES"] = () => 20;
})();
)v2webrequest";
}

std::vector<WebRequestBlockingFilter>
WebRequestV2Impl::blocking_filters()
{
    auto* runtime = static_cast<WebExtensionsRuntimeImpl*>(this);
    std::vector<WebRequestBlockingFilter> filters;
    for(const auto& weak_extension : runtime->get_extensions().value_or(WebExtensionList())) {
        auto extension = weak_extension.lock();
        if(!extension) continue;
        onBeforeRequest.for_each_extension_registration(extension->extension_id().value,
            [&](orion::bridge::WebViewBridge&, int, const auto& registration) {
                if(!registration_blocking(registration.arguments_json)) return;
                auto arguments = rfl::json::read<rfl::Generic>(registration.arguments_json);
                if(!arguments) return;
                auto object = arguments->to_object();
                if(!object) return;
                auto filter = object->get("filter");
                if(!filter) return;
                auto filter_object = filter->to_object();
                if(!filter_object) return;
                WebRequestBlockingFilter entry;
                entry.urls = string_list(*filter_object, "urls").value_or(std::vector<std::string>());
                entry.types = string_list(*filter_object, "types").value_or(std::vector<std::string>());
                filters.push_back(std::move(entry));
            });
    }
    return filters;
}

void
WebRequestV2Impl::note_fresh_install(const std::string& extension_id)
{
    m_fresh_installed_at[extension_id] = std::chrono::steady_clock::now();
}

bool
WebRequestV2Impl::blocking_pending(const std::string& url, bool launch_window)
{
    auto* runtime = static_cast<WebExtensionsRuntimeImpl*>(this);
    const auto extensions = runtime->get_extensions();
    if(!extensions) return launch_window;
    const auto now = std::chrono::steady_clock::now();
    const UrlParts parts = split_url(url);
    for(const auto& weak_extension : *extensions) {
        auto extension = weak_extension.lock();
        if(!extension) continue;
        const auto permissions = extension->permissions();
        if(std::find(permissions.begin(), permissions.end(), "webRequestBlocking") == permissions.end()) continue;
        if(!extension->background_page_uri() && !extension->background_service_worker_uri()
            && extension->background_script_uris().empty()) continue;
        const auto& patterns = host_patterns(extension);
        if(!std::any_of(patterns.begin(), patterns.end(), [&](const std::string& p){ return pattern_matches(p, parts); })) continue;
        // Installed just now: hold, whether or not it has a listener yet. A
        // first run of uBlock Origin answers "pass" for 3-4 s while it loads
        // its filters and gives no signal. Ends 5 s after the install.
        const auto installed = m_fresh_installed_at.find(extension->extension_id().value);
        if(installed != m_fresh_installed_at.end()) {
            if(now < installed->second + FRESH_INSTALL_HOLD) return true;
            m_fresh_installed_at.erase(installed);
        }
        if(!launch_window) continue;
        bool registered = false;
        onBeforeRequest.for_each_extension_registration(extension->extension_id().value,
            [&](orion::bridge::WebViewBridge&, int, const auto& registration) {
                if(registration_blocking(registration.arguments_json) && registration_sees_web(registration.arguments_json)) {
                    registered = true;
                }
            });
        if(!registered) return true;
    }
    return false;
}

void
WebRequestV2Impl::handlerBehaviorChanged(v2::Promise<void> promise)
{
    // The host keeps no decision cache; the web process drops its own when
    // the next page loads. shortcut: no push to open pages.
    promise.resolve();
}

void
WebRequestV2Impl::__blockingResponse(v2::Promise<void> promise, const std::string& token, const std::string& response)
{
    promise.resolve();
    uint64_t id = 0;
    try { id = std::stoull(token); } catch(...) { return; }
    auto it = m_pending_tokens.find(id);
    if(it == m_pending_tokens.end() || it->second.extension_id != promise.extension_id()) return;
    auto pending = it->second.decision;
    m_pending_tokens.erase(it);
    if(pending->finished) return;
    merge_response(pending->decision, response);
    if(--pending->remaining == 0 || pending->decision.cancel) {
        pending->finished = true;
        pending->done(pending->decision);
    }
}

} // namespace WebExtensions
