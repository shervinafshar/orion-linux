// Orion's WebKit web process extension.
//
// WebKit loads this library into each web process. It reports every
// request a page sends (main document, subframes, scripts, images, XHR...)
// to the browser process, where webRequest.onBeforeRequest and
// onBeforeSendHeaders are raised for extensions. It only observes: requests
// are never changed or blocked here.
//
// Message to the view: name ORION_WEBREQUEST_MESSAGE, parameters
// (url, method, type, main_frame, headers) as "(sssba{ss})".

#include <webkit/webkit-web-process-extension.h>
#include <string>
#include <cstring>

#define ORION_WEBREQUEST_MESSAGE "orion-webrequest-send-request"
#define ORION_CONSOLE_ERROR_MESSAGE "orion-console-error"

namespace {

bool
ends_with(const std::string& s, const char* suffix)
{
    size_t n = strlen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

// webRequest.ResourceType, guessed: the web process API does not say what
// kind of load a request is. Main frame is exact; the rest uses the Accept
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

    GVariant* params = g_variant_new("(sssba{ss})", uri, method ? method : "GET",
        guess_type(url, accept, main_frame).c_str(), main_frame, &header_builder);
    webkit_web_page_send_message_to_view(page, webkit_user_message_new(ORION_WEBREQUEST_MESSAGE, params),
        NULL, NULL, NULL);
    return FALSE; // let the request go on unchanged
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
}

} // namespace

extern "C" G_MODULE_EXPORT void
webkit_web_process_extension_initialize(WebKitWebProcessExtension* extension)
{
    g_signal_connect(extension, "page-created", G_CALLBACK(on_page_created), NULL);
}
