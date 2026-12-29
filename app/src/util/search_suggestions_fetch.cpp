#include "search_suggestions_fetch.h"

#include <libsoup/soup.h>

#include "util/search_suggestions.h"

namespace orion {

namespace {

// Responses larger than this are ignored. Suggestion lists are a few hundred bytes.
constexpr gsize kMaxResponseBytes = 64 * 1024;
constexpr guint kTimeoutSeconds = 3;

SoupSession*
suggestions_session()
{
    static SoupSession* session = nullptr;
    if (!session) {
        session = soup_session_new();
        soup_session_set_timeout(session, kTimeoutSeconds);
        soup_session_set_idle_timeout(session, kTimeoutSeconds);
        soup_session_set_user_agent(session, "Mozilla/5.0 (X11; Linux) Orion/0.6");
    }
    return session;
}

struct Request {
    std::string query;
    GCancellable* cancellable; // owned
    std::function<void(std::vector<std::string>)> done;
    SoupMessage* msg; // owned
};

void
on_response(GObject* source, GAsyncResult* result, gpointer user_data)
{
    Request* req = static_cast<Request*>(user_data);
    GError* error = nullptr;
    GBytes* bytes = soup_session_send_and_read_finish(SOUP_SESSION(source), result, &error);
    const bool cancelled = g_cancellable_is_cancelled(req->cancellable);

    if (!cancelled) {
        std::vector<std::string> suggestions;
        if (bytes && soup_message_get_status(req->msg) == SOUP_STATUS_OK) {
            gsize size = 0;
            const char* data = static_cast<const char*>(g_bytes_get_data(bytes, &size));
            if (data && size <= kMaxResponseBytes) {
                suggestions = parse_search_suggestions(std::string(data, size), req->query);
            }
        }
        req->done(std::move(suggestions));
    }

    if (bytes) g_bytes_unref(bytes);
    g_clear_error(&error);
    g_object_unref(req->msg);
    g_object_unref(req->cancellable);
    delete req;
}

} // namespace

GCancellable*
fetch_search_suggestions(
    const std::string& url_template,
    const std::string& query,
    std::function<void(std::vector<std::string>)> done)
{
    std::string url = build_search_suggestions_url(url_template, query);
    if (url.empty()) return nullptr;

    SoupMessage* msg = soup_message_new("GET", url.c_str());
    if (!msg) return nullptr;

    // Send nothing but the request line and Host: no referrer, and the session has no cookie jar.
    SoupMessageHeaders* headers = soup_message_get_request_headers(msg);
    soup_message_headers_replace(headers, "Accept", "application/json");

    GCancellable* cancellable = g_cancellable_new();
    auto* req = new Request{query, g_object_ref(cancellable), std::move(done), msg};
    soup_session_send_and_read_async(
        suggestions_session(), msg, G_PRIORITY_DEFAULT, cancellable, on_response, req);
    return cancellable;
}

} // namespace orion
