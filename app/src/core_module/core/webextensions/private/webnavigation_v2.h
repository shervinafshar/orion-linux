#pragma once

#include <cstdint>
#include <map>
#include <string>

#include <core/core_api.h>
#include <core/webextensions/navigation_event.h>

namespace WebExtensions {

// webNavigation: the host reports each tab's main-frame navigation
// (WebViewBridge::web_view_navigation) and this turns it into events for the
// extensions whose listener URL filters match. Only the main frame is
// visible to the host, so frameId is 0 and parentFrameId -1.
class WebNavigationV2Impl : public v2::WebNavigationV2 {
public:
    void getFrame(
        v2::Promise<v2::WebNavigationFrameDetails> promise,
        const v2::WebNavigationGetFrameDetails& details) override;
    void getAllFrames(
        v2::Promise<std::vector<v2::WebNavigationFrameDetails>> promise,
        const v2::WebNavigationGetAllFramesDetails& details) override;

    void on_navigation(int64_t tab_id, const WebNavigationEvent& event);

private:
    struct FrameState {
        std::string url;
        bool error_occurred = false;
    };
    std::map<int64_t, FrameState> m_frames; // tab id -> main frame

    template<typename Details>
    void notify_matching(v2::Listener<Details>& listener, const std::string& url, const Details& details);
};

} // namespace WebExtensions
