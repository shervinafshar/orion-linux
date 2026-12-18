#pragma once

#include <core/core_api.h>
#include <core/webextensions/request_event.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <map>
#include <string>
#include <vector>

#include <string>

namespace WebExtensions {

class WebExtension;

// webRequest. The host reports each request a tab's pages send
// (WebViewBridge::web_view_request): onBeforeRequest and onBeforeSendHeaders
// fire for every request, onCompleted for the main document. An extension
// only sees URLs its host permissions cover.
//
// Only onBeforeRequest can block: a listener registered with "blocking"
// (and the webRequestBlocking permission) may return {cancel: true} or
// {redirectUrl}. Those listeners are called through on_request's `done`
// callback, which the web process waits for (with a timeout); they are not
// called for requests reported without `done`. Other events and
// onBeforeSendHeaders / onHeadersReceived blocking are not supported.
class WebRequestV2Impl : public v2::WebRequest {
public:
    // The webRequest.On*Options and MAX_HANDLER_BEHAVIOR_CHANGED_CALLS_PER_10_MINUTES
    // constants. Extensions read them to feature-detect (Privacy Badger).
    static std::string script_source_for_extension(WebExtension* extension);

    // `done` once with their decision (immediately if there are none).
    void on_request(int64_t tab_id, const WebRequestEvent& event, std::function<void(WebRequestDecision)> done = {});
    std::vector<WebRequestBlockingFilter> blocking_filters();
    // An extension with the webRequestBlocking permission and a background
    // that can see url has no blocking onBeforeRequest listener yet, or the
    // extension list is not loaded: its listener may still be coming.
    // launch_window: the first seconds after launch, when a missing listener
    // counts as "still coming". Outside it only the fresh-install hold applies.
    bool blocking_pending(const std::string& url, bool launch_window);
    // An extension with webRequestBlocking was installed (or first run) just
    // now: tab requests it can see wait up to FRESH_INSTALL_HOLD for it.
    void note_fresh_install(const std::string& extension_id);
    static constexpr std::chrono::milliseconds FRESH_INSTALL_HOLD{5000};

    void handlerBehaviorChanged(v2::Promise<void> promise) override;
    void __blockingResponse(v2::Promise<void> promise, const std::string& token, const std::string& response) override;

private:
    // Host permission patterns of an extension, read once from its manifest.
    const std::vector<std::string>& host_patterns(const std::shared_ptr<WebExtension>& extension);

    std::map<std::string, std::vector<std::string>> m_host_patterns; // by extension id
    std::map<std::string, std::chrono::steady_clock::time_point> m_fresh_installed_at; // by extension id
    std::map<int64_t, std::string> m_main_request_ids;              // tab -> requestId of its document
    uint64_t m_next_request_id = 1;

    struct PendingDecision {
        size_t remaining = 0;
        bool finished = false;
        WebRequestDecision decision;
        std::function<void(WebRequestDecision)> done;
    };
    struct PendingToken {
        std::shared_ptr<PendingDecision> decision;
        std::string extension_id;
    };
    std::map<uint64_t, PendingToken> m_pending_tokens; // reply token -> request waiting for it
    uint64_t m_next_token = 1;
};

} // namespace WebExtensions
