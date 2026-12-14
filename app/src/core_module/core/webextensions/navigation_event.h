#pragma once

#include <string>

namespace WebExtensions {

// Main-frame navigation progress of a tab's web view, reported by the host
// (WebViewBridge::web_view_navigation) and turned into webNavigation events.
// Hosts only see the main frame, so frameId is always 0.
enum class WebNavigationEventType {
    before_navigate,
    committed,
    dom_content_loaded,
    completed,
    error_occurred,
    reference_fragment_updated,
    history_state_updated,
};

struct WebNavigationEvent {
    WebNavigationEventType type = WebNavigationEventType::before_navigate;
    std::string url;
    std::string error;                     // error_occurred
    std::string transition_type = "link";  // committed and same-document events
    bool forward_back = false;             // transition qualifier
};

} // namespace WebExtensions
