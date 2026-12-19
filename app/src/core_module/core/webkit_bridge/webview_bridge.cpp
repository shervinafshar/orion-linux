#include <core/webkit_bridge/API/bridge.h>
#include <core/webextensions/runtime.h>

#include <cassert>

namespace orion::bridge {

WebViewBridge::WebViewBridge(ProfileWorld& parent)
    : m_parent(parent.weak_from_this())
{
}

WebViewBridge::~WebViewBridge()
{
    m_parent.reset();
    m_host = nullptr;
}

HostAttachment
WebViewBridge::attach(WebViewHost& host)
{
    assert(!m_host || m_host == &host);
    m_host = &host;
    std::weak_ptr<WebViewBridge> weak_bridge = weak_from_this();
    return HostAttachment([weak_bridge, host = &host] {
        if(auto bridge = weak_bridge.lock()) bridge->detach(*host);
    });
}

void
WebViewBridge::detach(WebViewHost& host)
{
    if(m_host != &host) return;
    m_host = nullptr;
    if(auto parent = m_parent.lock()) {
        parent->remove_web_view_bridge(*this);
    }
}

void
WebViewBridge::web_view_call(
    const std::string& body, const std::string& argument0_json,
    const std::string& script_world) const
{
    if(m_host) {
        m_host->web_view_call(body, argument0_json, script_world);
    }
}

void
WebViewBridge::web_view_add_script(
    const std::vector<std::string>& matches,
    const std::vector<std::string>& exclude_matches,
    const std::string& script, const std::string& script_world,
    WebViewScriptInjectionTime injection_time,
    WebViewScriptFrames frames) const
{
    if(m_host) {
        m_host->web_view_add_script(
            matches, exclude_matches, script, script_world,
            injection_time, frames);
    }
}

void
WebViewBridge::web_view_remove_extension_content() const
{
    if(m_host) {
        m_host->web_view_remove_extension_content();
    }
}

bool
WebViewBridge::web_view_register_frame_channel(
    const std::string& poll_handler_name, const std::string& world_prefix,
    const std::string& script_world) const
{
    return m_host && m_host->web_view_register_frame_channel(poll_handler_name, world_prefix, script_world);
}

bool
WebViewBridge::web_view_register_script_message_handler(
    const std::string& name, WebViewHost::WebViewMessageHandler handler,
    void* context, void(*destroy_context)(void*),
    const std::string& script_world) const
{
    if(m_host) {
        return m_host->web_view_register_script_message_handler(
            name, handler, context, destroy_context, script_world);
    }
    if(destroy_context) destroy_context(context);
    return false;
}

void
WebViewBridge::web_view_run_javascript(
    const std::string& source, bool as_function_body,
    const std::string& script_world, WebViewHost::WebViewJavaScriptReply reply) const
{
    if(!m_host) {
        reply(false, "The tab was closed.");
        return;
    }
    m_host->web_view_run_javascript(source, as_function_body, script_world, std::move(reply));
}

std::string
WebViewBridge::web_view_security_origin_get_host() const
{
    return m_host ? m_host->web_view_security_origin_get_host() : std::string();
}

std::string
WebViewBridge::web_view_uri() const
{
    return m_host ? m_host->web_view_uri() : std::string();
}

std::optional<int64_t>
WebViewBridge::web_view_tab_id() const
{
    return m_host ? m_host->web_view_tab_id() : std::nullopt;
}

std::optional<int64_t>
WebViewBridge::web_view_window_id() const
{
    return m_host ? m_host->web_view_window_id() : std::nullopt;
}

std::optional<int64_t>
WebViewBridge::web_view_active_tab_id() const
{
    return m_host ? m_host->web_view_active_tab_id() : std::nullopt;
}

void
WebViewBridge::web_view_navigation(const WebExtensions::WebNavigationEvent& event) const
{
    // Extension pages (background, popup) are not tabs and raise no events.
    const std::optional<int64_t> tab_id = web_view_tab_id();
    if(!tab_id) return;
    auto parent = m_parent.lock();
    if(!parent) return;
    if(auto* runtime = parent->runtime()) {
        runtime->web_view_navigation(*tab_id, event);
    }
}

void
WebViewBridge::web_view_request(const WebExtensions::WebRequestEvent& event) const
{
    // Extension pages (background, popup) are not tabs: Chrome reports their
    // requests with tabId -1. They are skipped here.
    const std::optional<int64_t> tab_id = web_view_tab_id();
    if(!tab_id) return;
    auto parent = m_parent.lock();
    if(!parent) return;
    if(auto* runtime = parent->runtime()) {
        runtime->web_view_request(*tab_id, event);
    }
}

void
WebViewBridge::web_view_select_created_tab(int64_t window_id, int64_t tab_id) const
{
    if (m_host) m_host->web_view_select_created_tab(window_id, tab_id);
}

void
WebViewBridge::web_view_request_blocking(
    const WebExtensions::WebRequestEvent& event, std::function<void(WebExtensions::WebRequestDecision)> done) const
{
    const std::optional<int64_t> tab_id = web_view_tab_id();
    auto parent = m_parent.lock();
    auto* runtime = parent ? parent->runtime() : nullptr;
    if(!tab_id || !runtime) {
        done({});
        return;
    }
    runtime->web_view_request_blocking(*tab_id, event, std::move(done));
}

std::vector<WebExtensions::WebRequestBlockingFilter>
WebViewBridge::web_request_blocking_filters() const
{
    auto parent = m_parent.lock();
    auto* runtime = parent ? parent->runtime() : nullptr;
    return runtime ? runtime->web_request_blocking_filters() : std::vector<WebExtensions::WebRequestBlockingFilter>();
}

bool
WebViewBridge::web_request_blocking_pending(const std::string& url, bool launch_window) const
{
    // Only tabs are held: an extension's own pages must not wait for the
    // extension (its start-up may need them).
    if(!web_view_tab_id()) return false;
    auto parent = m_parent.lock();
    auto* runtime = parent ? parent->runtime() : nullptr;
    return runtime && runtime->web_request_blocking_pending(url, launch_window);
}

} // namespace orion::bridge
