// Orion's WebKit web process extension.
//
// WebKit loads this library into each web process. It reports every
// request a page sends (main document, subframes, scripts, images, XHR...)
// to the browser process, where webRequest.onBeforeRequest and
// onBeforeSendHeaders are raised for extensions.
//
// Message to the view: name ORION_WEBREQUEST_MESSAGE, parameters
// (url, method, type, main_frame, headers) as "(sssba{ss})".
//
// Blocking: the browser process knows which extensions listen with
// "blocking" and their url/type filters. A request that matches one of
// those filters is sent on the decide channel (same parameters, see
// below) and this process blocks (at most DECIDE_TIMEOUT_MS) for the reply
// "(bsa(asas))": cancel, redirect url, and the current filters
// (urls, types). The request is then cancelled, redirected or let through.
// While the filters are unknown or stale (state_stale) every request is
// sent for a decision. A timeout lets the request through.
// Decisions are cached per page by url and type until the page's uri changes.

#include <webkit/webkit-web-process-extension.h>
#include <gio/gunixfdlist.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#define ORION_WEBREQUEST_MESSAGE "orion-webrequest-send-request"
#define ORION_CONSOLE_ERROR_MESSAGE "orion-console-error"
#define ORION_WEBREQUEST_CHANNEL_MESSAGE "orion-webrequest-channel"
#define DECIDE_TIMEOUT_MS 1000
// An extension that answers "still working" (a pending Promise, as uBlock
// Origin does while it loads its filters) gets this hard cap per request.
#define PENDING_DECIDE_TIMEOUT_MS 10000
// In the first STARTUP_WINDOW_MS of the process the browser may hold a
// request until an extension's blocking listener exists (it holds for at
// most 6 s after launch), so wait longer than that.
#define STARTUP_WINDOW_MS 9000
#define STARTUP_DECIDE_TIMEOUT_MS 8000
#define REFRESH_EMPTY_US 500000     // no listener yet: ask again soon
#define REFRESH_US 5000000          // listeners may have changed

namespace {

bool
ends_with(const std::string& s, const char* suffix)
{
    size_t n = strlen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

// webRequest.ResourceType, guessed: used when the request has no
// Sec-Fetch-Dest header. Main frame is exact; the rest uses the Accept
// header and the file extension.
std::string
guess_type(const std::string& url, const char* accept, bool main_frame)
{
    if (main_frame) return "main_frame";
    std::string path = url.substr(0, url.find_first_of("?#"));
    for (auto& c : path) c = (char)g_ascii_tolower(c);
    std::string acc = accept ? accept : "";
    if (acc.rfind("text/css", 0) == 0 || ends_with(path, ".css")) return "stylesheet";
    if (acc.rfind("image/", 0) == 0 || ends_with(path, ".png") || ends_with(path, ".jpg") || ends_with(path, ".jpeg")
        || ends_with(path, ".gif") || ends_with(path, ".webp") || ends_with(path, ".svg") || ends_with(path, ".ico")
        || ends_with(path, ".avif")) return "image";
    if (ends_with(path, ".js") || ends_with(path, ".mjs")) return "script";
    if (ends_with(path, ".woff") || ends_with(path, ".woff2") || ends_with(path, ".ttf") || ends_with(path, ".otf")) return "font";
    if (ends_with(path, ".mp4") || ends_with(path, ".webm") || ends_with(path, ".mp3") || ends_with(path, ".ogg")
        || ends_with(path, ".m3u8")) return "media";
    if (acc.rfind("text/html", 0) == 0) return "sub_frame";
    return "other";
}

// webRequest.ResourceType from the Sec-Fetch-Dest header, when WebKit sets it.
const char*
type_from_fetch_dest(const char* dest, const std::string& url)
{
    if (!dest) return NULL;
    std::string d = dest;
    if (d == "iframe" || d == "frame") return "sub_frame";
    if (d == "script" || d == "worker" || d == "sharedworker" || d == "serviceworker") return "script";
    if (d == "style") return "stylesheet";
    if (d == "image") return "image";
    if (d == "font") return "font";
    if (d == "audio" || d == "video" || d == "track") return "media";
    if (d == "object" || d == "embed") return "object";
    if (d == "manifest") return "other";
    if (d == "report") return "csp_report";
    if (d == "empty") return (url.rfind("ws", 0) == 0) ? "websocket" : "xmlhttprequest";
    return NULL;
}

// ---- blocking -------------------------------------------------------

struct Filter {
    std::vector<std::string> urls;
    std::vector<std::string> types;
};

struct Decision {
    bool cancel = false;
    std::string redirect;
};

struct PageState {
    bool known = false;
    gint64 asked_at = 0;                   // monotonic microseconds of the last reply
    std::vector<Filter> filters;
    std::map<std::string, Decision> cache; // type + "\n" + url
    int timeouts = 0;                      // in a row
    gint64 disabled_until = 0;             // monotonic microseconds
};

bool
debug_enabled()
{
    static const bool enabled = getenv("ORION_WR_DEBUG") != NULL;
    return enabled;
}

PageState*
page_state(WebKitWebPage* page)
{
    auto* state = static_cast<PageState*>(g_object_get_data(G_OBJECT(page), "orion-wr-state"));
    if (!state) {
        state = new PageState();
        g_object_set_data_full(G_OBJECT(page), "orion-wr-state", state,
            [](gpointer p) { delete static_cast<PageState*>(p); });
    }
    return state;
}

// '*' glob (match patterns use no other wildcard).
bool
glob_match(const std::string& pattern, const std::string& text)
{
    size_t p = 0, t = 0, star = std::string::npos, mark = 0;
    while (t < text.size()) {
        if (p < pattern.size() && pattern[p] == text[t]) { ++p; ++t; }
        else if (p < pattern.size() && pattern[p] == '*') { star = p++; mark = t; }
        else if (star != std::string::npos) { p = star + 1; t = ++mark; }
        else return false;
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

// A WebExtension match pattern (<all_urls> or scheme://host/path) against a url.
bool
pattern_matches(const std::string& pattern, const std::string& url_in)
{
    const std::string url = url_in.substr(0, url_in.find('#'));
    const size_t colon = url.find("://");
    if (colon == std::string::npos) return false;
    std::string scheme = url.substr(0, colon);
    const size_t path_start = url.find_first_of("/?", colon + 3);
    std::string authority = url.substr(colon + 3, path_start == std::string::npos ? std::string::npos : path_start - colon - 3);
    if (size_t at = authority.rfind('@'); at != std::string::npos) authority.erase(0, at + 1);
    if (size_t port = authority.rfind(':'); port != std::string::npos && authority.find(']') == std::string::npos) authority.erase(port);
    std::string path = path_start == std::string::npos ? "/" : url.substr(path_start);
    if (path.front() == '?') path = "/" + path;
    for (auto& c : scheme) c = (char)g_ascii_tolower(c);
    for (auto& c : authority) c = (char)g_ascii_tolower(c);

    const bool web = scheme == "http" || scheme == "https" || scheme == "ws" || scheme == "wss";
    if (pattern == "<all_urls>") return web;
    const size_t sep = pattern.find("://");
    if (sep == std::string::npos) return false;
    const std::string pscheme = pattern.substr(0, sep);
    const size_t pp = pattern.find('/', sep + 3);
    const std::string phost = pattern.substr(sep + 3, pp == std::string::npos ? std::string::npos : pp - sep - 3);
    const std::string ppath = pp == std::string::npos ? "/*" : pattern.substr(pp);
    if (pscheme == "*" ? !web : pscheme != scheme) return false;
    if (phost != "*") {
        if (phost.rfind("*.", 0) == 0) {
            const std::string base = phost.substr(2);
            const bool is_sub = authority.size() > base.size()
                && authority.compare(authority.size() - base.size() - 1, base.size() + 1, "." + base) == 0;
            if (authority != base && !is_sub) return false;
        } else if (phost != authority) {
            return false;
        }
    }
    return glob_match(ppath, path);
}

bool
filters_want(const PageState& state, const std::string& url, const std::string& type)
{
    for (const auto& f : state.filters) {
        if (!f.types.empty() && std::find(f.types.begin(), f.types.end(), type) == f.types.end()) continue;
        for (const auto& u : f.urls) if (pattern_matches(u, url)) return true;
    }
    return false;
}

const gint64 process_start_us = g_get_monotonic_time(); // when this library was loaded

// The page's filters are unknown, or old enough that a listener may have
// been added or removed since (extensions register listeners after startup).
bool
state_stale(const PageState& state)
{
    if (!state.known) return true;
    const gint64 age = g_get_monotonic_time() - state.asked_at;
    return age > (state.filters.empty() ? REFRESH_EMPTY_US : REFRESH_US);
}

// ---- decide channel -------------------------------------------------
//
// At startup the process asks the browser for one end of a socket pair
// (message ORION_WEBREQUEST_CHANNEL_MESSAGE, fd in the reply). A decide
// request is written there and the answer read back with a blocking
// poll, so the main loop does not run while send-request waits. (An
// earlier version spun the main loop for the reply; that re-entered
// WebKit's HTML parser and heavy pages stopped loading.)
// Frames, host byte order:
//   request: u32 size, u64 id, u64 page id, serialized "(sssba{ss})"
//   reply:   u32 size, u64 id, serialized "(bsa(asas))"

int channel_fd = -1;
bool channel_ready = false; // the browser answered (with or without an fd)
guint64 next_request_id = 1;

void
on_channel_reply(GObject* source, GAsyncResult* result, gpointer)
{
    WebKitUserMessage* reply = webkit_web_process_extension_send_message_to_context_finish(
        WEBKIT_WEB_PROCESS_EXTENSION(source), result, NULL);
    if (reply) {
        GUnixFDList* list = webkit_user_message_get_fd_list(reply);
        if (list && g_unix_fd_list_get_length(list) > 0) channel_fd = g_unix_fd_list_get(list, 0, NULL);
        g_object_unref(reply);
    }
    if (debug_enabled()) g_printerr("orion-wr: channel fd=%d\n", channel_fd);
    channel_ready = true;
}

// Reads exactly size bytes before deadline (monotonic microseconds).
bool
read_exact(int fd, char* data, size_t size, gint64 deadline)
{
    size_t done = 0;
    while (done < size) {
        const gint64 left = deadline - g_get_monotonic_time();
        if (left <= 0) return false;
        struct pollfd p = {fd, POLLIN, 0};
        const int ready = poll(&p, 1, (int)((left + 999) / 1000));
        if (ready < 0 && errno == EINTR) continue;
        if (ready <= 0) return false;
        const ssize_t n = read(fd, data + done, size - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        done += (size_t)n;
    }
    return true;
}

bool
write_all(int fd, const char* data, size_t size)
{
    size_t done = 0;
    while (done < size) {
        const ssize_t n = send(fd, data + done, size - done, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        done += (size_t)n;
    }
    return true;
}

// Fills decision and filters from a "(bsa(asas))" reply.
void
parse_reply(GVariant* params, Decision* decision, std::vector<Filter>* filters_out)
{
    gboolean cancel = FALSE;
    const char* redirect = NULL;
    GVariantIter* filters = NULL;
    g_variant_get(params, "(b&sa(asas))", &cancel, &redirect, &filters);
    decision->cancel = cancel;
    decision->redirect = redirect ? redirect : "";
    GVariant* entry = NULL;
    while ((entry = g_variant_iter_next_value(filters))) {
        Filter filter;
        GVariant* urls = g_variant_get_child_value(entry, 0);
        GVariant* types = g_variant_get_child_value(entry, 1);
        const gchar** u = g_variant_get_strv(urls, NULL);
        const gchar** t = g_variant_get_strv(types, NULL);
        for (const gchar** i = u; i && *i; ++i) filter.urls.push_back(*i);
        for (const gchar** i = t; i && *i; ++i) filter.types.push_back(*i);
        g_free(u);
        g_free(t);
        g_variant_unref(urls);
        g_variant_unref(types);
        g_variant_unref(entry);
        filters_out->push_back(std::move(filter));
    }
    g_variant_iter_free(filters);
}

// Sends one decide request on the channel and blocks for its answer.
// Returns false when there was no answer in time (or no channel).
bool
ask_browser(WebKitWebPage* page, GVariant* params, PageState* state, Decision* out)
{
    g_variant_ref_sink(params);
    const gint64 start = g_get_monotonic_time();
    const bool starting = start < process_start_us + STARTUP_WINDOW_MS * 1000;
    gint64 deadline = start + (starting ? STARTUP_DECIDE_TIMEOUT_MS : DECIDE_TIMEOUT_MS) * 1000;
    // Only in the first moments of a new process: the channel reply comes
    // through the main loop. Nothing is parsed yet, so the nested loop is safe.
    while (!channel_ready && g_get_monotonic_time() < deadline) g_main_context_iteration(NULL, FALSE);

    bool ok = false;
    bool timed_out = false;
    if (channel_fd >= 0) {
        const guint64 id = next_request_id++;
        const guint64 page_id = webkit_web_page_get_id(page);
        const gsize body = g_variant_get_size(params);
        std::string frame(4 + 16 + body, '\0');
        const guint32 size = (guint32)(16 + body);
        memcpy(&frame[0], &size, 4);
        memcpy(&frame[4], &id, 8);
        memcpy(&frame[12], &page_id, 8);
        g_variant_store(params, &frame[20]);
        if (write_all(channel_fd, frame.data(), frame.size())) {
            timed_out = true;
            for (;;) {
                guint32 reply_size = 0;
                guint64 reply_id = 0;
                if (!read_exact(channel_fd, reinterpret_cast<char*>(&reply_size), 4, deadline) || reply_size < 8) break;
                if (reply_size == 8) {
                    // "Still working": the listener returned a pending Promise.
                    guint64 notice_id = 0;
                    if (!read_exact(channel_fd, reinterpret_cast<char*>(&notice_id), 8, deadline + G_USEC_PER_SEC)) break;
                    if (notice_id == id) deadline = std::max(deadline, start + PENDING_DECIDE_TIMEOUT_MS * 1000);
                    continue;
                }
                std::string reply(reply_size, '\0');
                if (!read_exact(channel_fd, &reply[0], reply_size, deadline + G_USEC_PER_SEC)) {
                    // Out of step with the frames: stop using the channel (fail open).
                    close(channel_fd);
                    channel_fd = -1;
                    break;
                }
                memcpy(&reply_id, reply.data(), 8);
                if (reply_id != id) continue; // the late answer to a request that timed out
                timed_out = false;
                GBytes* bytes = g_bytes_new(reply.data() + 8, reply.size() - 8);
                GVariant* answer = g_variant_ref_sink(
                    g_variant_new_from_bytes(G_VARIANT_TYPE("(bsa(asas))"), bytes, FALSE));
                g_bytes_unref(bytes);
                if (g_variant_is_normal_form(answer)) {
                    std::vector<Filter> filters;
                    parse_reply(answer, out, &filters);
                    state->filters = std::move(filters);
                    if (debug_enabled()) g_printerr("orion-wr: %zu filters in reply\n", state->filters.size());
                    ok = true;
                }
                g_variant_unref(answer);
                break;
            }
        }
    }
    g_variant_unref(params);
    if (debug_enabled()) {
        g_printerr("orion-wr: waited %d ms ok=%d\n", (int)((g_get_monotonic_time() - start) / 1000), ok);
    }
    if (ok) {
        state->known = true;
        state->asked_at = g_get_monotonic_time();
        state->timeouts = 0;
    } else if (timed_out) {
        // A hung background page must not stall every request: stop asking for a while.
        if (++state->timeouts >= 3) state->disabled_until = g_get_monotonic_time() + 30 * G_USEC_PER_SEC;
        if (debug_enabled()) g_printerr("orion-wr: decide timed out\n");
    }
    return ok;
}

gboolean
on_send_request(WebKitWebPage* page, WebKitURIRequest* request, WebKitURIResponse* redirected_response, gpointer)
{
    const char* uri = webkit_uri_request_get_uri(request);
    if (!uri) return FALSE;
    std::string url = uri;
    // Only web traffic; data:, blob: and internal schemes are not network requests.
    if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0 && url.rfind("ws://", 0) != 0
        && url.rfind("wss://", 0) != 0) return FALSE;

    const char* page_uri = webkit_web_page_get_uri(page);
    bool main_frame = page_uri && url == page_uri;

    SoupMessageHeaders* headers = webkit_uri_request_get_http_headers(request);
    const char* accept = headers ? soup_message_headers_get_one(headers, "Accept") : NULL;
    const char* method = webkit_uri_request_get_http_method(request);
    const char* fetch_dest = headers ? soup_message_headers_get_one(headers, "Sec-Fetch-Dest") : NULL;
    if (debug_enabled()) {
        g_printerr("orion-wr: %s dest=%s accept=%s page=%s\n", uri, fetch_dest ? fetch_dest : "-",
            accept ? accept : "-", page_uri ? page_uri : "-");
    }
    if (fetch_dest && strcmp(fetch_dest, "document") == 0) main_frame = true;
    std::string type = guess_type(url, accept, main_frame);
    if (!main_frame) {
        if (const char* better = type_from_fetch_dest(fetch_dest, url)) type = better;
    }

    GVariantBuilder header_builder;
    g_variant_builder_init(&header_builder, G_VARIANT_TYPE("a{ss}"));
    if (headers) {
        SoupMessageHeadersIter iter;
        soup_message_headers_iter_init(&iter, headers);
        const char* name = NULL;
        const char* value = NULL;
        while (soup_message_headers_iter_next(&iter, &name, &value)) {
            g_variant_builder_add(&header_builder, "{ss}", name, value);
        }
    }

    GVariant* params = g_variant_new("(sssba{ss})", uri, method ? method : "GET", type.c_str(), main_frame,
        &header_builder);

    PageState* state = page_state(page);
    const bool wants_decision = g_get_monotonic_time() >= state->disabled_until
        && (state_stale(*state) || filters_want(*state, url, type));
    if (!wants_decision) {
        webkit_web_page_send_message_to_view(page, webkit_user_message_new(ORION_WEBREQUEST_MESSAGE, params),
            NULL, NULL, NULL);
        return FALSE;
    }

    const std::string key = type + "\n" + url;
    if (auto hit = state->cache.find(key); hit != state->cache.end()) {
        // Same answer as before; the browser still gets the plain event for observers.
        const Decision cached = hit->second;
        webkit_web_page_send_message_to_view(page, webkit_user_message_new(ORION_WEBREQUEST_MESSAGE, params),
            NULL, NULL, NULL);
        if (cached.cancel) return TRUE;
        if (!cached.redirect.empty()) webkit_uri_request_set_uri(request, cached.redirect.c_str());
        return FALSE;
    }

    Decision decision;
    if (!ask_browser(page, params, state, &decision)) return FALSE; // fail open
    if (debug_enabled()) {
        g_printerr("orion-wr: decision %s cancel=%d redirect=%s\n", uri, decision.cancel, decision.redirect.c_str());
    }
    state->cache[key] = decision;
    if (decision.cancel) return TRUE;
    if (!decision.redirect.empty()) webkit_uri_request_set_uri(request, decision.redirect.c_str());
    return FALSE;
}

// A new document: ask the browser for the filters again and forget decisions.
void
on_page_uri_changed(GObject* page, GParamSpec*, gpointer)
{
    PageState* state = page_state(WEBKIT_WEB_PAGE(page));
    state->known = false;
    state->cache.clear();
}

// Console errors indicator: report each console error of the page as
// ORION_CONSOLE_ERROR_MESSAGE, parameters (text, source, line) as "(ssu)".
void
on_console_message_sent(WebKitWebPage* page, WebKitConsoleMessage* message, gpointer)
{
    if (webkit_console_message_get_level(message) != WEBKIT_CONSOLE_MESSAGE_LEVEL_ERROR) return;
    const char* text = webkit_console_message_get_text(message);
    const char* source = webkit_console_message_get_source_id(message);
    // WebKit's own favicon request failing (404) is not the page's error.
    if (source && g_str_has_suffix(source, "/favicon.ico")) return;
    GVariant* params = g_variant_new("(ssu)", text ? text : "", source ? source : "",
        webkit_console_message_get_line(message));
    webkit_web_page_send_message_to_view(page, webkit_user_message_new(ORION_CONSOLE_ERROR_MESSAGE, params),
        NULL, NULL, NULL);
}

void
on_page_created(WebKitWebProcessExtension*, WebKitWebPage* page, gpointer)
{
    g_signal_connect(page, "send-request", G_CALLBACK(on_send_request), NULL);
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    g_signal_connect(page, "console-message-sent", G_CALLBACK(on_console_message_sent), NULL);
    G_GNUC_END_IGNORE_DEPRECATIONS
    g_signal_connect(page, "notify::uri", G_CALLBACK(on_page_uri_changed), NULL);
}

} // namespace

extern "C" G_MODULE_EXPORT void
webkit_web_process_extension_initialize(WebKitWebProcessExtension* extension)
{
    g_signal_connect(extension, "page-created", G_CALLBACK(on_page_created), NULL);
    webkit_web_process_extension_send_message_to_context(extension,
        webkit_user_message_new(ORION_WEBREQUEST_CHANNEL_MESSAGE, NULL), NULL, on_channel_reply, NULL);
}
