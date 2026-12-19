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
// visible to the host, so events always carry frameId 0 and parentFrameId -1.
//
// Child frames are known only from the content scripts that run in them
// (see frame_sender_shim in runtime.cpp), which report each document when it
// starts and when it goes away. getFrame and getAllFrames answer from that
// list, so a frame no extension content script runs in is not listed.
class WebNavigationV2Impl : public v2::WebNavigationV2 {
public:
    void getFrame(
        v2::Promise<v2::WebNavigationFrameDetails> promise,
        const v2::WebNavigationGetFrameDetails& details) override;
    void getAllFrames(
        v2::Promise<std::vector<v2::WebNavigationFrameDetails>> promise,
        const v2::WebNavigationGetAllFramesDetails& details) override;

    void on_navigation(int64_t tab_id, const WebNavigationEvent& event);

    // A child frame document started in the tab. parent_frame_id is 0 when
    // the parent is the top frame.
    void add_child_frame(int64_t tab_id, int frame_id, int parent_frame_id, std::string url);
    void remove_child_frame(int64_t tab_id, int frame_id);
    // Drops everything known about a tab that was closed.
    void forget_tab(int64_t tab_id);

private:
    struct FrameState {
        std::string url;
        bool error_occurred = false;
    };
    struct ChildFrame {
        int parent_frame_id = 0;
        std::string url;
    };
    static constexpr size_t kMaxChildFramesPerTab = 500;
    std::map<int64_t, FrameState> m_frames; // tab id -> main frame
    std::map<int64_t, std::map<int, ChildFrame>> m_child_frames; // tab id -> frame id -> frame

    template<typename Details>
    void notify_matching(v2::Listener<Details>& listener, const std::string& url, const Details& details);
};

} // namespace WebExtensions
