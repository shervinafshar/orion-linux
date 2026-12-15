#pragma once

#include <core/core_api.h>
#include <core/webextensions/request_event.h>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include <string>

namespace WebExtensions {

class WebExtension;

// webRequest, observe-only. The host reports each request a tab's pages
// send (WebViewBridge::web_view_request): onBeforeRequest and
// onBeforeSendHeaders fire for every request, onCompleted for the main
// document. Listeners cannot block or change requests ("blocking" in
// extraInfoSpec is ignored). An extension only sees URLs its host
// permissions cover.
class WebRequestV2Impl : public v2::WebRequest {
public:
    // The webRequest.On*Options and MAX_HANDLER_BEHAVIOR_CHANGED_CALLS_PER_10_MINUTES
    // constants. Extensions read them to feature-detect (Privacy Badger).
    static std::string script_source_for_extension(WebExtension* extension);

    void on_request(int64_t tab_id, const WebRequestEvent& event);

private:
    // Host permission patterns of an extension, read once from its manifest.
    const std::vector<std::string>& host_patterns(const std::shared_ptr<WebExtension>& extension);

    std::map<std::string, std::vector<std::string>> m_host_patterns; // by extension id
    std::map<int64_t, std::string> m_main_request_ids;              // tab -> requestId of its document
    uint64_t m_next_request_id = 1;
};

} // namespace WebExtensions
