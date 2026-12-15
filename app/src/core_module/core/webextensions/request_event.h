#pragma once

#include <functional>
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
    std::string document_url;            // page the request came from; empty for main_frame
    std::vector<std::pair<std::string, std::string>> request_headers;
    int status_code = 0;                 // completed
};

// What blocking onBeforeRequest listeners decided for one request.
struct WebRequestDecision {
    bool cancel = false;
    std::string redirect_url; // empty: no redirect
};

// The url patterns and resource types of one blocking listener. The web
// process uses them to skip the round trip for requests no listener wants.
struct WebRequestBlockingFilter {
    std::vector<std::string> urls;
    std::vector<std::string> types; // empty: all types
};

} // namespace WebExtensions
