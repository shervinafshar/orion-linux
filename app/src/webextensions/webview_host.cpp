#include "webextensions/webview_host.h"
#include "window/main_window/main_window.h"
#include "window/orion_webview_tabview_widgets/orion_webview_tab_content.h"

#include <common/src/coalesce.h>
#include <common/src/memory.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <functional>
#include <gio/gunixfdlist.h>
#include <glib-unix.h>
#include <jsc/jsc.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <webkit/webkit.h>
#endif

namespace orion {

#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT

namespace {

struct ScriptMessageHandlerData {
    bridge::WebViewHost::WebViewMessageHandler message_handler;
    void* context;
    void(*destroy_context)(void*);
};

static void
message_handler_callback(WebKitUserContentManager* self, JSCValue* value, ScriptMessageHandlerData* data)
{
    char* str = ::jsc_value_to_string(value);
    std::string message_json = str ? str : "";
    g_free(str);
    data->message_handler(message_json, data->context);
}

class GtkWebViewHost final : public bridge::WebViewHost {
public:
    GtkWebViewHost(
        bridge::WebViewBridge& bridge,
        OpaqueWebView* webview)
        : m_attachment(bridge.attach(*this))
        , m_bridge(bridge.weak_from_this())
        , m_web_view(webview)
    {
        // webRequest: requests reported by Orion's web process extension,
        // and the main document's completion.
        m_request_handler = g_signal_connect(webview, "user-message-received", G_CALLBACK(on_user_message_received), this);
        m_load_handler = g_signal_connect(webview, "load-changed", G_CALLBACK(on_load_changed), this);
        hosts().push_back(this);
    }

    std::weak_ptr<bridge::WebViewBridge> bridge() const
    {
        return m_bridge;
    }

    ~GtkWebViewHost() override
    {
        auto& all = hosts();
        all.erase(std::remove(all.begin(), all.end(), this), all.end());
        // The host is freed with the web view's data, when its signals no
        // longer fire; disconnect only if the view is still alive.
        if(G_IS_OBJECT(m_web_view)) {
            if(m_request_handler) g_signal_handler_disconnect(m_web_view, m_request_handler);
            if(m_load_handler) g_signal_handler_disconnect(m_web_view, m_load_handler);
        }
        for(const auto& [manager, signal_handler] : m_signal_handlers) {
            g_signal_handler_disconnect(manager, signal_handler);
            g_object_unref(manager);
        }
    }

    void
    web_view_call(
        const std::string& body, const std::string& argument0_json,
        const std::string& script_world
    ) override
    {
        OpaqueWebView* webview = m_web_view;
        GVariantDict arguments_dict;
        g_variant_dict_init(&arguments_dict, NULL);
        g_variant_dict_insert_value(&arguments_dict, "arg0", g_variant_new_string(argument0_json.c_str()));
        GVariant* arguments = g_variant_dict_end(&arguments_dict);
        webkit_web_view_call_async_javascript_function(
            (WebKitWebView*)webview,
            body.c_str(),
            -1,
            arguments,
            script_world.empty() ? NULL : script_world.c_str(),
            NULL,
            NULL,
            NULL,
            NULL
        );
        g_variant_unref(arguments);
    }

    void
    web_view_add_script(
        const std::vector<std::string>& matches,
        const std::vector<std::string>& exclude_matches, const std::string& script,
        const std::string& script_world, WebViewScriptInjectionTime injection_time,
        WebViewScriptFrames injected_frames
    ) override
    {
        OpaqueWebView* webview = m_web_view;
        if(matches.empty()) {
            // Empty matches restricts use to no access; use an explicit wildcard to inject everywhere.
            return;
        }
        WebKitUserContentManager* user_content_manager =
            webkit_web_view_get_user_content_manager(WEBKIT_WEB_VIEW(webview));
        std::vector<const char*> matches_ptrs;
        for(const auto& match : matches) {
            matches_ptrs.push_back(match.c_str());
        }
        matches_ptrs.push_back(nullptr);
        std::vector<const char*> exclude_matches_ptrs;
        for(const auto& exclude_match : exclude_matches) {
            exclude_matches_ptrs.push_back(exclude_match.c_str());
        }
        exclude_matches_ptrs.push_back(nullptr);
        const auto* exclude_matches_data = exclude_matches.empty()
            ? nullptr
            : exclude_matches_ptrs.data();
        const auto webkit_frames = injected_frames == WebViewScriptFrames::all_frames
            ? WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES
            : WEBKIT_USER_CONTENT_INJECT_TOP_FRAME;
        const auto webkit_injection_time = injection_time == WebViewScriptInjectionTime::document_start
            ? WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START
            : WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END;
        UNIQUE_PTR(WebKitUserScript, webkit_user_script_unref) webextensions_bridge_script(
            script_world.empty()
                ? webkit_user_script_new(
                    script.c_str(), webkit_frames, webkit_injection_time,
                    matches_ptrs.data(), exclude_matches_data)
                : webkit_user_script_new_for_world(
                    script.c_str(), webkit_frames, webkit_injection_time,
                    script_world.c_str(), matches_ptrs.data(), exclude_matches_data));
        webkit_user_content_manager_add_script(user_content_manager, webextensions_bridge_script.get());
    }

    bool
    web_view_register_script_message_handler(
        const std::string& message_handler_name,
        WebViewMessageHandler message_handler,
        void* context,
        void(*destroy_context)(void*),
        const std::string& script_world
    ) override
    {
        OpaqueWebView* webview = m_web_view;
        WebKitUserContentManager* user_content_manager = webkit_web_view_get_user_content_manager(WEBKIT_WEB_VIEW(webview));
        if(!webkit_user_content_manager_register_script_message_handler(
            user_content_manager, message_handler_name.c_str(),
            script_world.empty() ? nullptr : script_world.c_str())) {
            if(destroy_context) destroy_context(context);
            return false;
        }
        auto destroy_data = [](gpointer ptr, GClosure *closure) {
            auto* data = static_cast<ScriptMessageHandlerData*>(ptr);
            if(data->destroy_context) data->destroy_context(data->context);
            delete data;
        };
        ScriptMessageHandlerData* data = new ScriptMessageHandlerData {
            .message_handler = message_handler,
            .context = context,
            .destroy_context = destroy_context,
        };
        const gulong signal_handler = g_signal_connect_data(
            user_content_manager,
            ("script-message-received::" + message_handler_name).c_str(),
            G_CALLBACK(message_handler_callback), data, destroy_data,
            static_cast<GConnectFlags>(0));
        m_signal_handlers.emplace_back(
            WEBKIT_USER_CONTENT_MANAGER(g_object_ref(user_content_manager)),
            signal_handler);
        return true;
    }

    std::string
    web_view_security_origin_get_host() override
    {
        OpaqueWebView* webview = m_web_view;
        const char* uri = webkit_web_view_get_uri(WEBKIT_WEB_VIEW(webview));
        UNIQUE_PTR(WebKitSecurityOrigin, webkit_security_origin_unref) security_origin(webkit_security_origin_new_for_uri(uri));
        std::string security_origin_host = coalesce(webkit_security_origin_get_host(security_origin.get()), "");
        return security_origin_host;
    }

    std::string
    web_view_uri() override
    {
        OpaqueWebView* webview = m_web_view;
        const char* uri = webkit_web_view_get_uri(WEBKIT_WEB_VIEW(webview));
        return uri ? uri : "";
    }

    std::optional<int64_t>
    web_view_tab_id() override
    {
        OpaqueWebView* webview = m_web_view;
        GtkWidget* tab_content = gtk_widget_get_ancestor(
            GTK_WIDGET(webview), ORION_WEBVIEW_TAB_CONTENT_TYPE);
        if(!tab_content) {
            return std::nullopt;
        }
        return orion_webview_tab_content_get_id(
            ORION_WEBVIEW_TAB_CONTENT(tab_content)).value;
    }

    std::optional<int64_t>
    web_view_window_id() override
    {
        OpaqueWebView* webview = m_web_view;
        MainWindow* window = orion::gtk::get_root_main_window(GTK_WIDGET(webview));
        if(!window) {
            return std::nullopt;
        }
        return main_window_get_window_id(window).value;
    }

    std::optional<int64_t>
    web_view_active_tab_id() override
    {
        OpaqueWebView* webview = m_web_view;
        MainWindow* window = orion::gtk::get_root_main_window(GTK_WIDGET(webview));
        if(!window) {
            return std::nullopt;
        }
        return main_window_get_current_tab_id(window).value;
    }

private:
    static gboolean
    on_user_message_received(WebKitWebView* view, WebKitUserMessage* message, GtkWebViewHost* self)
    {
        if(g_strcmp0(webkit_user_message_get_name(message), "orion-webrequest-send-request") != 0) return FALSE;
        GVariant* params = webkit_user_message_get_parameters(message);
        if(!params || !g_variant_is_of_type(params, G_VARIANT_TYPE("(sssba{ss})"))) return TRUE;
        auto bridge = self->m_bridge.lock();
        if(!bridge) return TRUE;
        // Requests that need an answer come through the decide channel below.
        bridge->web_view_request(self->with_document(request_event(params)));
        return TRUE;
    }

public:
    // A webRequest event from the web process's "(sssba{ss})" parameters.
    static WebExtensions::WebRequestEvent
    request_event(GVariant* params)
    {
        const char* url = NULL;
        const char* method = NULL;
        const char* type = NULL;
        gboolean main_frame = FALSE;
        GVariantIter* headers = NULL;
        g_variant_get(params, "(&s&s&sba{ss})", &url, &method, &type, &main_frame, &headers);
        WebExtensions::WebRequestEvent event;
        event.type = WebExtensions::WebRequestEventType::before_request;
        event.url = url;
        event.method = method;
        event.resource_type = type;
        event.main_frame = main_frame;
        const char* name = NULL;
        const char* value = NULL;
        while(g_variant_iter_next(headers, "{&s&s}", &name, &value)) {
            event.request_headers.emplace_back(name, value);
        }
        g_variant_iter_free(headers);
        return event;
    }

    // shortcut: frames are not tracked, so the document of a subresource
    // request is taken to be the tab's current page.
    WebExtensions::WebRequestEvent
    with_document(WebExtensions::WebRequestEvent event) const
    {
        if(!event.main_frame) {
            if(const char* page_uri = webkit_web_view_get_uri(WEBKIT_WEB_VIEW(m_web_view))) event.document_url = page_uri;
        }
        return event;
    }

    // Runs the blocking listeners for one request and passes the answer,
    // "(bsa(asas))" (cancel, redirect url, current filters), to reply.
    void
    decide(WebExtensions::WebRequestEvent event, std::function<void(GVariant*)> reply)
    {
        auto bridge = m_bridge.lock();
        if(!bridge) {
            reply(g_variant_new("(bsa(asas))", FALSE, "", NULL));
            return;
        }
        event = with_document(std::move(event));
        WebKitWebView* view = WEBKIT_WEB_VIEW(m_web_view);
        g_object_ref(view);
        const bool is_main_frame = event.main_frame;
        const std::string request_url = event.url;
        std::weak_ptr<bridge::WebViewBridge> weak_bridge = bridge;
        bridge->web_view_request_blocking(event,
            [reply, view, is_main_frame, request_url, weak_bridge](WebExtensions::WebRequestDecision decision) {
                GVariantBuilder filters;
                g_variant_builder_init(&filters, G_VARIANT_TYPE("a(asas)"));
                if(auto bridge = weak_bridge.lock()) {
                    for(const auto& filter : bridge->web_request_blocking_filters()) {
                        GVariantBuilder urls, types;
                        g_variant_builder_init(&urls, G_VARIANT_TYPE("as"));
                        g_variant_builder_init(&types, G_VARIANT_TYPE("as"));
                        for(const auto& u : filter.urls) g_variant_builder_add(&urls, "s", u.c_str());
                        for(const auto& t : filter.types) g_variant_builder_add(&types, "s", t.c_str());
                        g_variant_builder_add(&filters, "(asas)", &urls, &types);
                    }
                }
                if(is_main_frame && !decision.cancel && !decision.redirect_url.empty()
                    && decision.redirect_url != request_url) {
                    // A redirect set inside the request leaves the old URL in the
                    // address bar. Cancel this load and navigate to the target instead.
                    struct Redirect { WebKitWebView* view; std::string url; };
                    auto* redirect = new Redirect{view, decision.redirect_url};
                    g_idle_add([](gpointer data) -> gboolean {
                        auto* r = static_cast<Redirect*>(data);
                        webkit_web_view_load_uri(r->view, r->url.c_str());
                        g_object_unref(r->view);
                        delete r;
                        return G_SOURCE_REMOVE;
                    }, redirect);
                    decision.cancel = true;
                    decision.redirect_url.clear();
                } else {
                    g_object_unref(view);
                }
                reply(g_variant_new("(bsa(asas))", decision.cancel, decision.redirect_url.c_str(), &filters));
            });
    }

    // The host whose web view shows the given WebKitWebPage id.
    static GtkWebViewHost*
    find_by_page_id(guint64 page_id)
    {
        for(auto* host : hosts()) {
            if(G_IS_OBJECT(host->m_web_view) && webkit_web_view_get_page_id(WEBKIT_WEB_VIEW(host->m_web_view)) == page_id) {
                return host;
            }
        }
        return nullptr;
    }

    static std::vector<GtkWebViewHost*>&
    hosts()
    {
        static std::vector<GtkWebViewHost*> all;
        return all;
    }

private:

    static void
    on_load_changed(WebKitWebView* view, WebKitLoadEvent load_event, GtkWebViewHost* self)
    {
        if(load_event != WEBKIT_LOAD_FINISHED) return;
        auto bridge = self->m_bridge.lock();
        if(!bridge) return;
        WebKitWebResource* resource = webkit_web_view_get_main_resource(view);
        WebKitURIResponse* response = resource ? webkit_web_resource_get_response(resource) : NULL;
        const char* uri = webkit_web_view_get_uri(view);
        if(!uri) return;
        WebExtensions::WebRequestEvent event;
        event.type = WebExtensions::WebRequestEventType::completed;
        event.url = uri;
        event.main_frame = true;
        event.resource_type = "main_frame";
        event.status_code = response ? (int)webkit_uri_response_get_status_code(response) : 0;
        bridge->web_view_request(event);
    }

    bridge::HostAttachment m_attachment;
    std::weak_ptr<bridge::WebViewBridge> m_bridge;
    OpaqueWebView* m_web_view;
    gulong m_request_handler = 0;
    gulong m_load_handler = 0;
    std::vector<std::pair<WebKitUserContentManager*, gulong>> m_signal_handlers;
};

// ---- webRequest decide channel ---------------------------------------
//
// Each web process gets one end of a socket pair. It writes a decide
// request and blocks on the socket for the answer, without running its
// main loop: a nested main loop there re-enters WebKit's HTML parser
// (seen on theguardian.com: the parser never resumed after a decided
// preload). This end is read on the UI main loop.
// Frames, host byte order (both ends are on this machine):
//   request: u32 size, u64 id, u64 page id, serialized "(sssba{ss})"
//   reply:   u32 size, u64 id, serialized "(bsa(asas))"
// size counts the bytes after it.

struct DecideChannel {
    int fd;
    std::string in;
};

void
channel_write(int fd, guint64 id, GVariant* reply)
{
    g_variant_ref_sink(reply);
    const gsize body = g_variant_get_size(reply);
    std::string frame(4 + 8 + body, '\0');
    const guint32 size = (guint32)(8 + body);
    memcpy(&frame[0], &size, 4);
    memcpy(&frame[4], &id, 8);
    g_variant_store(reply, &frame[12]);
    g_variant_unref(reply);
    size_t done = 0;
    while(done < frame.size()) {
        ssize_t n = send(fd, frame.data() + done, frame.size() - done, MSG_NOSIGNAL);
        if(n > 0) { done += (size_t)n; continue; }
        if(n < 0 && (errno == EINTR)) continue;
        if(n < 0 && errno == EAGAIN) {
            struct pollfd p = {fd, POLLOUT, 0};
            if(poll(&p, 1, 1000) > 0) continue;
        }
        return; // the web process is gone or stuck; it times out on its side
    }
}

void
channel_handle(int fd, const char* data, size_t size)
{
    if(size < 16) return;
    guint64 id = 0, page_id = 0;
    memcpy(&id, data, 8);
    memcpy(&page_id, data + 8, 8);
    GBytes* bytes = g_bytes_new(data + 16, size - 16);
    GVariant* params = g_variant_ref_sink(g_variant_new_from_bytes(G_VARIANT_TYPE("(sssba{ss})"), bytes, FALSE));
    g_bytes_unref(bytes);
    GtkWebViewHost* host = g_variant_is_normal_form(params) ? GtkWebViewHost::find_by_page_id(page_id) : nullptr;
    if(!host) {
        channel_write(fd, id, g_variant_new("(bsa(asas))", FALSE, "", NULL));
    } else {
        // shortcut: the fd may be closed and reused before a late answer; the
        // id check on the web process side drops a stray reply.
        host->decide(GtkWebViewHost::request_event(params), [fd, id](GVariant* reply) { channel_write(fd, id, reply); });
    }
    g_variant_unref(params);
}

gboolean
on_channel_readable(gint fd, GIOCondition condition, gpointer data)
{
    auto* channel = static_cast<DecideChannel*>(data);
    char buffer[16384];
    for(;;) {
        ssize_t n = recv(fd, buffer, sizeof(buffer), MSG_DONTWAIT);
        if(n > 0) { channel->in.append(buffer, (size_t)n); continue; }
        if(n < 0 && errno == EINTR) continue;
        if(n < 0 && errno == EAGAIN) break;
        close(fd); // n == 0 (web process exited) or an error
        delete channel;
        return G_SOURCE_REMOVE;
    }
    while(channel->in.size() >= 4) {
        guint32 size = 0;
        memcpy(&size, channel->in.data(), 4);
        if(channel->in.size() < 4 + (size_t)size) break;
        channel_handle(fd, channel->in.data() + 4, size);
        channel->in.erase(0, 4 + (size_t)size);
    }
    return G_SOURCE_CONTINUE;
}

// A web process asks for its channel once, at startup.
gboolean
on_context_message(WebKitWebContext*, WebKitUserMessage* message, gpointer)
{
    if(g_strcmp0(webkit_user_message_get_name(message), "orion-webrequest-channel") != 0) return FALSE;
    int fds[2];
    if(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) != 0) return TRUE; // no reply: the web process fails open
    GUnixFDList* list = g_unix_fd_list_new();
    g_unix_fd_list_append(list, fds[1], NULL);
    close(fds[1]);
    webkit_user_message_send_reply(message,
        webkit_user_message_new_with_fd_list("orion-webrequest-channel", g_variant_new_int32(0), list));
    g_object_unref(list);
    g_unix_fd_add(fds[0], (GIOCondition)(G_IO_IN | G_IO_HUP | G_IO_ERR), on_channel_readable, new DecideChannel{fds[0], std::string()});
    return TRUE;
}

} // namespace

void
attach_webrequest_channel(void* web_context)
{
    g_signal_connect(WEBKIT_WEB_CONTEXT(web_context), "user-message-received", G_CALLBACK(on_context_message), NULL);
}

std::unique_ptr<bridge::WebViewHost>
create_app_web_view_host(
    bridge::WebViewBridge& web_view_bridge, OpaqueWebView* web_view)
{
    return std::make_unique<GtkWebViewHost>(web_view_bridge, web_view);
}

std::weak_ptr<bridge::WebViewBridge>
app_web_view_bridge(OpaqueWebView* web_view)
{
    auto* host = static_cast<GtkWebViewHost*>(g_object_get_data(
        G_OBJECT(web_view), "orion-web-view-host"));
    return host ? host->bridge() : std::weak_ptr<bridge::WebViewBridge>();
}

#else

void
attach_webrequest_channel(void*)
{
}

std::unique_ptr<bridge::WebViewHost>
create_app_web_view_host(bridge::WebViewBridge&, OpaqueWebView*)
{
    return nullptr;
}

std::weak_ptr<bridge::WebViewBridge>
app_web_view_bridge(OpaqueWebView*)
{
    return {};
}

#endif

} // namespace orion
