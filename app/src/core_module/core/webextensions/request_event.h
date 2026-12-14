#pragma once

#include <string>
#include <utility>
#include <vector>

namespace WebExtensions {

// A network request seen by the host, turned into webRequest events.
// Observe-only: the request has already been sent on its way.
enum class WebRequestEventType {
    // Any request a page sends (web process "send-request").
    before_request,
    // The main document finished loading (only the main frame is visible).
    completed,
};

struct WebRequestEvent {
    WebRequestEventType type = WebRequestEventType::before_request;
    std::string url;
    std::string method = "GET";
    std::string resource_type = "other"; // webRequest.ResourceType
    bool main_frame = false;
    std::vector<std::pair<std::string, std::string>> request_headers;
    int status_code = 0;                 // completed
};

} // namespace WebExtensions
