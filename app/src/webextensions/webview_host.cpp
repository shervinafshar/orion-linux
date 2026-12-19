#include "webextensions/webview_host.h"
#include "window/main_window/main_window.h"
#include "window/orion_webview_tabview_widgets/orion_webview_tab_content.h"

#include <common/src/coalesce.h>
#include <common/src/memory.h>

#include <cctype>
#include <deque>
#include <map>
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

// Blocking webRequest: requests in the first HOLD_WINDOW after launch wait
// for an extension's blocking listener that is still starting. The web
// process waits longer than this (orion_web_process_extension.cpp).
const gint64 g_process_start_us = g_get_monotonic_time();
constexpr gint64 HOLD_WINDOW_US = 6 * G_USEC_PER_SEC;
constexpr guint HOLD_POLL_MS = 20;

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

class GtkWebViewHost;
static gboolean frame_poll_callback(
    WebKitUserContentManager*, JSCValue* value, WebKitScriptMessageReply* reply, gpointer user_data);

class GtkWebViewHost final : public bridge::WebViewHost {
public:
    GtkWebViewHost(
        bridge::WebViewBridge& bridge,
        OpaqueWebView* webview)
        : m_attachment(bridge.attach(*this))
        , m_bridge(bridge.weak_from_this())
        , m_web_view(webview)
    {
        // Main-frame navigation progress for webNavigation.
        m_navigation_handlers[0] = g_signal_connect(webview, "load-changed", G_CALLBACK(on_load_changed), this);
        m_navigation_handlers[1] = g_signal_connect(webview, "load-failed", G_CALLBACK(on_load_failed), this);
        m_navigation_handlers[2] = g_signal_connect(webview, "notify::uri", G_CALLBACK(on_uri_changed), this);
        m_navigation_handlers[3] = g_signal_connect(webview, "decide-policy", G_CALLBACK(on_decide_policy), this);
        // webRequest: requests reported by Orion's web process extension,
        // and the main document's completion.
        m_request_handlers[0] = g_signal_connect(webview, "user-message-received", G_CALLBACK(on_user_message_received), this);
        m_request_handlers[1] = g_signal_connect(webview, "load-changed", G_CALLBACK(on_request_load_changed), this);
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
        for(const gulong handler : m_request_handlers) {
            if(handler && g_signal_handler_is_connected(m_web_view, handler)) {
                g_signal_handler_disconnect(m_web_view, handler);
            }
        }
        for(const gulong handler : m_navigation_handlers) {
            // The host is freed with the web view's data, after dispose has
            // already dropped its handlers.
            if(handler && g_signal_handler_is_connected(m_web_view, handler)) {
                g_signal_handler_disconnect(m_web_view, handler);
            }
        }
        for(const auto& [manager, signal_handler] : m_signal_handlers) {
            g_signal_handler_disconnect(manager, signal_handler);
            g_object_unref(manager);
        }
        for(WebKitUserScript* script : m_added_scripts) {
            webkit_user_script_unref(script);
        }
        frame_polls_clear();
    }

    // Frame channel (see WebViewHost::web_view_register_frame_channel).
    // shortcut: queues are capped, not pruned when a frame goes away; a frame
    // that never polls again keeps at most kFrameQueueMax items until the
    // handlers are removed.
    static constexpr size_t kFrameQueueMax = 1000;
    struct FramePollData {
        GtkWebViewHost* host;
        std::string prefix;
    };
    std::map<std::string, std::deque<std::string>> m_frame_queues;
    std::map<std::string, WebKitScriptMessageReply*> m_frame_polls;

    static bool
    frame_id_valid(const std::string& id)
    {
        if(id.empty() || id.size() > 64) return false;
        for(unsigned char c : id) {
            if(!std::isalnum(c)) return false;
        }
        return true;
    }

    static void
    frame_reply(WebKitScriptMessageReply* reply, const std::string& text)
    {
        JSCContext* context = jsc_context_new();
        JSCValue* value = jsc_value_new_string(context, text.c_str());
        webkit_script_message_reply_return_value(reply, value);
        g_object_unref(value);
        g_object_unref(context);
        webkit_script_message_reply_unref(reply);
    }

    void
    frame_enqueue(const std::string& key, const std::string& body, const std::string& argument0_json)
    {
        std::string item = "{\"b\":";
        auto quote = [](const std::string& text) {
            char* json = nullptr;
            JSCContext* context = jsc_context_new();
            JSCValue* value = jsc_value_new_string(context, text.c_str());
            json = jsc_value_to_json(value, 0);
            std::string result = json ? json : "\"\"";
            g_free(json);
            g_object_unref(value);
            g_object_unref(context);
            return result;
        };
        item += quote(body) + ",\"a\":" + quote(argument0_json) + "}";
        auto poll = m_frame_polls.find(key);
        if(poll != m_frame_polls.end()) {
            WebKitScriptMessageReply* reply = poll->second;
            m_frame_polls.erase(poll);
            frame_reply(reply, item);
            return;
        }
        auto& queue = m_frame_queues[key];
        if(queue.size() >= kFrameQueueMax) queue.pop_front();
        queue.push_back(std::move(item));
    }

    gboolean
    frame_poll(const std::string& prefix, JSCValue* value, WebKitScriptMessageReply* reply)
    {
        char* text = jsc_value_to_string(value);
        std::string message = text ? text : "";
        g_free(text);
        // {"frame":"<alphanumeric id>"}; the id is only a queue key.
        const std::string marker = "\"frame\":\"";
        const auto start = message.find(marker);
        const auto end = start == std::string::npos
            ? std::string::npos : message.find('"', start + marker.size());
        const std::string id = end == std::string::npos
            ? std::string() : message.substr(start + marker.size(), end - start - marker.size());
        if(!frame_id_valid(id)) {
            frame_reply(webkit_script_message_reply_ref(reply), "");
            return TRUE;
        }
        const std::string key = prefix + id;
        auto stale = m_frame_polls.find(key);
        if(stale != m_frame_polls.end()) {
            frame_reply(stale->second, "");
            m_frame_polls.erase(stale);
        }
        auto queue = m_frame_queues.find(key);
        if(queue != m_frame_queues.end() && !queue->second.empty()) {
            std::string item = std::move(queue->second.front());
            queue->second.pop_front();
            frame_reply(webkit_script_message_reply_ref(reply), item);
            return TRUE;
        }
        m_frame_polls[key] = webkit_script_message_reply_ref(reply);
        return TRUE;
    }

    void
    frame_polls_clear()
    {
        for(auto& [key, reply] : m_frame_polls) {
            webkit_script_message_reply_unref(reply);
        }
        m_frame_polls.clear();
        m_frame_queues.clear();
    }

    bool
    web_view_register_frame_channel(
        const std::string& poll_handler_name, const std::string& world_prefix,
        const std::string& script_world) override
    {
        WebKitUserContentManager* user_content_manager =
            webkit_web_view_get_user_content_manager(WEBKIT_WEB_VIEW(m_web_view));
        if(!webkit_user_content_manager_register_script_message_handler_with_reply(
            user_content_manager, poll_handler_name.c_str(),
            script_world.empty() ? nullptr : script_world.c_str())) {
            return false;
        }
        auto* data = new FramePollData{this, world_prefix};
        const gulong signal_handler = g_signal_connect_data(
            user_content_manager,
            ("script-message-with-reply-received::" + poll_handler_name).c_str(),
            G_CALLBACK(frame_poll_callback), data,
            [](gpointer ptr, GClosure*) { delete static_cast<FramePollData*>(ptr); },
            static_cast<GConnectFlags>(0));
        m_signal_handlers.emplace_back(
            WEBKIT_USER_CONTENT_MANAGER(g_object_ref(user_content_manager)),
            signal_handler);
        m_registered_handlers.push_back({ poll_handler_name, script_world });
        return true;
    }

    void
    web_view_call(
        const std::string& body, const std::string& argument0_json,
        const std::string& script_world
    ) override
    {
        OpaqueWebView* webview = m_web_view;
        if(script_world.compare(0, 12, "orion-frame:") == 0) {
            frame_enqueue(script_world, body, argument0_json);
            return;
        }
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
        m_added_scripts.push_back(webkit_user_script_ref(webextensions_bridge_script.get()));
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
        m_registered_handlers.push_back({ message_handler_name, script_world });
        return true;
    }

    void
    web_view_run_javascript(
        const std::string& source, bool as_function_body,
        const std::string& script_world, WebViewJavaScriptReply reply) override
    {
        // The reply outlives this host if the tab closes first; GTask keeps
        // the web view alive until the callback runs.
        auto* data = new WebViewJavaScriptReply(std::move(reply));
        const char* world = script_world.empty() ? nullptr : script_world.c_str();
        auto finish = [](GObject* object, GAsyncResult* result, gpointer user_data, bool function_body) {
            std::unique_ptr<WebViewJavaScriptReply> reply(static_cast<WebViewJavaScriptReply*>(user_data));
            GError* error = nullptr;
            JSCValue* value = function_body
                ? webkit_web_view_call_async_javascript_function_finish(WEBKIT_WEB_VIEW(object), result, &error)
                : webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(object), result, &error);
            if(!value) {
                const std::string message = error && error->message ? error->message : "Script failed";
                if(error) g_error_free(error);
                (*reply)(false, message);
                return;
            }
            std::string json;
            if(!jsc_value_is_undefined(value)) {
                char* text = jsc_value_to_json(value, 0);
                if(text) {
                    json = text;
                    g_free(text);
                }
            }
            g_object_unref(value);
            (*reply)(true, json);
        };
        if(as_function_body) {
            webkit_web_view_call_async_javascript_function(
                WEBKIT_WEB_VIEW(m_web_view), source.c_str(), -1, nullptr, world, nullptr, nullptr,
                [](GObject* object, GAsyncResult* result, gpointer user_data) {
                    decltype(finish)()(object, result, user_data, true);
                },
                data);
        } else {
            webkit_web_view_evaluate_javascript(
                WEBKIT_WEB_VIEW(m_web_view), source.c_str(), -1, world, nullptr, nullptr,
                [](GObject* object, GAsyncResult* result, gpointer user_data) {
                    decltype(finish)()(object, result, user_data, false);
                },
                data);
        }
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

    void
    web_view_select_created_tab(int64_t window_id, int64_t tab_id) override
    {
        GApplication* app = g_application_get_default();
        if(!app) return;
        for(GList* l = gtk_application_get_windows(GTK_APPLICATION(app)); l; l = l->next) {
            if(!MAIN_IS_WINDOW(l->data)) continue;
            MainWindow* win = MAIN_WINDOW(l->data);
            if(main_window_get_window_id(win).value != window_id) continue;
            main_window_autoselect_next_created_tab_with_id(win, orion::TabId(tab_id));
            gtk_window_present(GTK_WINDOW(win));
            return;
        }
    }

private:
    void
    report(WebExtensions::WebNavigationEvent event)
    {
        if(auto bridge = m_bridge.lock()) bridge->web_view_navigation(event);
    }

    static std::string
    current_uri(WebKitWebView* web_view)
    {
        const char* uri = webkit_web_view_get_uri(web_view);
        return uri ? uri : "";
    }

    static void
    on_load_changed(WebKitWebView* web_view, WebKitLoadEvent load_event, gpointer user_data)
    {
        auto* self = static_cast<GtkWebViewHost*>(user_data);
        using Type = WebExtensions::WebNavigationEventType;
        switch(load_event) {
            case WEBKIT_LOAD_STARTED: {
                const std::string uri = current_uri(web_view);
                self->m_loading = true;
                self->m_failed = false;
                // The tab's error page is loaded as alternate HTML for the
                // failing URI right after load-failed. Extensions must not
                // see it as a navigation (Chrome does not report it either).
                self->m_in_error_page = !self->m_error_page_uri.empty() && uri == self->m_error_page_uri;
                self->m_error_page_uri.clear();
                if(self->m_in_error_page) break;
                self->report({.type = Type::before_navigate, .url = uri,
                    .error = {}, .transition_type = "link", .forward_back = false});
                break;
            }
            case WEBKIT_LOAD_REDIRECTED:
                break;
            case WEBKIT_LOAD_COMMITTED: {
                if(self->m_in_error_page) {
                    self->m_last_uri = current_uri(web_view);
                    break;
                }
                const std::string uri = current_uri(web_view);
                self->m_last_uri = uri;
                self->report({.type = Type::committed, .url = uri, .error = {},
                    .transition_type = self->m_transition_type, .forward_back = self->m_forward_back});
                break;
            }
            case WEBKIT_LOAD_FINISHED: {
                self->m_loading = false;
                if(self->m_failed || self->m_in_error_page) {
                    self->m_in_error_page = false;
                    break;
                }
                // WebKitGTK has no DOMContentLoaded signal in the UI process,
                // so it is reported together with the load end.
                const std::string uri = current_uri(web_view);
                self->report({.type = Type::dom_content_loaded, .url = uri, .error = {},
                    .transition_type = "link", .forward_back = false});
                self->report({.type = Type::completed, .url = uri, .error = {},
                    .transition_type = "link", .forward_back = false});
                break;
            }
        }
    }

    static gboolean
    on_load_failed(WebKitWebView*, WebKitLoadEvent, const char* failing_uri, GError* error, gpointer user_data)
    {
        auto* self = static_cast<GtkWebViewHost*>(user_data);
        self->m_failed = true;
        const bool aborted = g_error_matches(error, WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_CANCELLED)
            || g_error_matches(error, WEBKIT_POLICY_ERROR, WEBKIT_POLICY_ERROR_FRAME_LOAD_INTERRUPTED_BY_POLICY_CHANGE);
        // Aborted loads get no error page (see orion_webkit_webview_load_failed).
        if(!aborted && failing_uri) self->m_error_page_uri = failing_uri;
        self->report({.type = WebExtensions::WebNavigationEventType::error_occurred,
            .url = failing_uri ? failing_uri : "",
            .error = aborted ? "net::ERR_ABORTED" : "net::ERR_FAILED",
            .transition_type = "link", .forward_back = false});
        return FALSE; // let the tab show its error page
    }

    // Remembers how the next main-frame navigation was started, for the
    // transitionType of onCommitted. Never decides the policy itself.
    static gboolean
    on_decide_policy(WebKitWebView*, WebKitPolicyDecision* decision, WebKitPolicyDecisionType type, gpointer user_data)
    {
        if(type != WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION) return FALSE;
        auto* self = static_cast<GtkWebViewHost*>(user_data);
        WebKitNavigationAction* action = webkit_navigation_policy_decision_get_navigation_action(
            WEBKIT_NAVIGATION_POLICY_DECISION(decision));
        self->m_forward_back = false;
        switch(webkit_navigation_action_get_navigation_type(action)) {
            case WEBKIT_NAVIGATION_TYPE_LINK_CLICKED:
                self->m_transition_type = "link";
                break;
            case WEBKIT_NAVIGATION_TYPE_FORM_SUBMITTED:
            case WEBKIT_NAVIGATION_TYPE_FORM_RESUBMITTED:
                self->m_transition_type = "form_submit";
                break;
            case WEBKIT_NAVIGATION_TYPE_BACK_FORWARD:
                self->m_transition_type = "link";
                self->m_forward_back = true;
                break;
            case WEBKIT_NAVIGATION_TYPE_RELOAD:
                self->m_transition_type = "reload";
                break;
            case WEBKIT_NAVIGATION_TYPE_OTHER:
            default:
                // Script navigations or loads started by the browser (address
                // bar, bookmarks); a user gesture means a page script did it.
                self->m_transition_type = webkit_navigation_action_is_user_gesture(action) ? "link" : "typed";
                break;
        }
        return FALSE;
    }

    // A URI change outside a load is a same-document navigation: a fragment
    // change or history.pushState/replaceState.
    static void
    on_uri_changed(WebKitWebView* web_view, GParamSpec*, gpointer user_data)
    {
        auto* self = static_cast<GtkWebViewHost*>(user_data);
        const std::string uri = current_uri(web_view);
        if(self->m_loading || webkit_web_view_is_loading(web_view) || uri.empty() || uri == self->m_last_uri) {
            return;
        }
        auto without_fragment = [](const std::string& s) { return s.substr(0, s.find('#')); };
        const bool fragment_only = !self->m_last_uri.empty()
            && without_fragment(uri) == without_fragment(self->m_last_uri);
        self->m_last_uri = uri;
        self->report({.type = fragment_only
                ? WebExtensions::WebNavigationEventType::reference_fragment_updated
                : WebExtensions::WebNavigationEventType::history_state_updated,
            .url = uri, .error = {}, .transition_type = "link", .forward_back = false});
    }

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
        // In the first seconds after launch an extension's blocking listener
        // may not exist yet. Hold the request until it does (or the window
        // ends) so early requests are filtered too, as in Firefox. Also hold
        // for up to 5 s after an extension with webRequestBlocking was
        // installed (the core ends that hold itself). The web process waits
        // for held requests: it is told "still working" after 150 ms.
        if(bridge->web_request_blocking_pending(event.url, in_launch_window())) {
            struct Held {
                std::weak_ptr<bridge::WebViewBridge> bridge;
                WebKitWebView* view;
                WebExtensions::WebRequestEvent event;
                std::function<void(GVariant*)> reply;
            };
            auto* held = new Held{bridge, view, std::move(event), std::move(reply)};
            g_timeout_add(HOLD_POLL_MS, [](gpointer data) -> gboolean {
                auto* h = static_cast<Held*>(data);
                auto bridge = h->bridge.lock();
                if(bridge && bridge->web_request_blocking_pending(h->event.url, in_launch_window())) {
                    return G_SOURCE_CONTINUE;
                }
                if(bridge) {
                    decide_now(bridge, h->view, std::move(h->event), std::move(h->reply));
                } else {
                    h->reply(g_variant_new("(bsa(asas))", FALSE, "", NULL));
                    g_object_unref(h->view);
                }
                delete h;
                return G_SOURCE_REMOVE;
            }, held);
            return;
        }
        decide_now(bridge, view, std::move(event), std::move(reply));
    }

    static bool
    in_launch_window()
    {
        return g_get_monotonic_time() < process_start() + HOLD_WINDOW_US;
    }

    // When this library was loaded, at launch (monotonic microseconds).
    static gint64
    process_start()
    {
        return g_process_start_us;
    }

    // Takes over the reference on view.
    static void
    decide_now(std::shared_ptr<bridge::WebViewBridge> bridge, WebKitWebView* view,
        WebExtensions::WebRequestEvent event, std::function<void(GVariant*)> reply)
    {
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
    on_request_load_changed(WebKitWebView* view, WebKitLoadEvent load_event, GtkWebViewHost* self)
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
    gulong m_request_handlers[2] = {0, 0};
    std::vector<std::pair<WebKitUserContentManager*, gulong>> m_signal_handlers;
    gulong m_navigation_handlers[4] = {0, 0, 0, 0};
    bool m_loading = false;
    bool m_failed = false;
    bool m_in_error_page = false;
    std::string m_error_page_uri;
    std::string m_transition_type = "link";
    bool m_forward_back = false;
    std::string m_last_uri;

    struct RegisteredHandler {
        std::string name;
        std::string world;
    };
    // Everything this host added for the extension runtime, so it can be
    // removed again when the set of extensions changes.
    std::vector<WebKitUserScript*> m_added_scripts;
    std::vector<RegisteredHandler> m_registered_handlers;

public:
    void
    web_view_remove_extension_content() override
    {
        WebKitUserContentManager* user_content_manager =
            webkit_web_view_get_user_content_manager(WEBKIT_WEB_VIEW(m_web_view));
        for(WebKitUserScript* script : m_added_scripts) {
            webkit_user_content_manager_remove_script(user_content_manager, script);
            webkit_user_script_unref(script);
        }
        m_added_scripts.clear();

        for(const auto& [manager, signal_handler] : m_signal_handlers) {
            g_signal_handler_disconnect(manager, signal_handler);
            g_object_unref(manager);
        }
        m_signal_handlers.clear();
        for(const auto& handler : m_registered_handlers) {
            webkit_user_content_manager_unregister_script_message_handler(
                user_content_manager, handler.name.c_str(),
                handler.world.empty() ? nullptr : handler.world.c_str());
        }
        m_registered_handlers.clear();
        frame_polls_clear();
    }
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
//   or, with no body, "still working": the web process then waits longer
// size counts the bytes after it.

#define PENDING_NOTICE_MS 150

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
        // A reply that is not immediate means the extension returned a pending
        // Promise (Firefox-style suspension). Tell the web process after
        // PENDING_NOTICE_MS so it waits longer than its short default.
        auto answered = std::make_shared<bool>(false);
        host->decide(GtkWebViewHost::request_event(params), [fd, id, answered](GVariant* reply) {
            *answered = true;
            channel_write(fd, id, reply);
        });
        if(!*answered) {
            struct Notice { int fd; guint64 id; std::shared_ptr<bool> answered; };
            g_timeout_add(PENDING_NOTICE_MS, [](gpointer data) -> gboolean {
                auto* n = static_cast<Notice*>(data);
                if(!*n->answered) {
                    // Frame with no body: "still working".
                    char frame[12];
                    const guint32 size = 8;
                    memcpy(frame, &size, 4);
                    memcpy(frame + 4, &n->id, 8);
                    send(n->fd, frame, sizeof(frame), MSG_NOSIGNAL | MSG_DONTWAIT);
                }
                delete n;
                return G_SOURCE_REMOVE;
            }, new Notice{fd, id, answered});
        }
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

static gboolean
frame_poll_callback(
    WebKitUserContentManager*, JSCValue* value, WebKitScriptMessageReply* reply, gpointer user_data)
{
    auto* data = static_cast<GtkWebViewHost::FramePollData*>(user_data);
    return data->host->frame_poll(data->prefix, value, reply);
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
