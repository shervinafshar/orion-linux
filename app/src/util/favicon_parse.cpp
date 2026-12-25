#include "favicon_parse.h"

#include <gdk-pixbuf/gdk-pixbuf.h>

#include <algorithm>
#include <cctype>
#include <cstring>

#include <common/src/defer.h>

namespace orion::gtk {

// Reads the image size from its header only. False when the image is too large; true when it is
// small enough or no loader knows the format (GTK's own decoders then get their chance).
bool
favicon_dimensions_ok(const uint8_t* data, size_t size)
{
    struct Dimensions { int width = -1; int height = -1; } dims;
    GdkPixbufLoader* loader = gdk_pixbuf_loader_new();
    defer([loader]{ g_object_unref(loader); });
    g_signal_connect(loader, "size-prepared", G_CALLBACK(+[](GdkPixbufLoader* l, int w, int h, gpointer user_data) {
        auto* d = static_cast<Dimensions*>(user_data);
        d->width = w;
        d->height = h;
        gdk_pixbuf_loader_set_size(l, 0, 0); // stop: no pixel buffer gets allocated
    }), &dims);

    constexpr size_t chunk = 4096;
    for (size_t offset = 0; offset < size && dims.width < 0; offset += chunk) {
        if (!gdk_pixbuf_loader_write(loader, data + offset, std::min(chunk, size - offset), nullptr)) break;
    }
    // glycin-backed loaders (Ubuntu 26.04) only emit size-prepared on close, so close before
    // reading the result. Closing in a defer would run after the return value is computed.
    gdk_pixbuf_loader_close(loader, nullptr);
    return dims.width < 0 || (dims.width <= k_max_icon_side && dims.height <= k_max_icon_side);
}

std::string
ascii_lower(std::string s)
{
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

std::string
extract_attr(const std::string& tag, const std::string& lower_tag, const char* attr_name)
{
    size_t pos = 0;
    size_t name_len = std::strlen(attr_name);
    while ((pos = lower_tag.find(attr_name, pos)) != std::string::npos) {
        bool left_ok = (pos == 0) || std::isspace(static_cast<unsigned char>(lower_tag[pos - 1])) ||
            lower_tag[pos - 1] == '"' || lower_tag[pos - 1] == '\'';
        size_t i = pos + name_len;
        while (i < lower_tag.size() && std::isspace(static_cast<unsigned char>(lower_tag[i]))) i++;
        if (left_ok && i < lower_tag.size() && lower_tag[i] == '=') {
            i++;
            while (i < lower_tag.size() && std::isspace(static_cast<unsigned char>(lower_tag[i]))) i++;
            if (i >= tag.size()) return "";
            char quote = tag[i];
            if (quote == '"' || quote == '\'') {
                size_t end = tag.find(quote, i + 1);
                if (end != std::string::npos) {
                    return tag.substr(i + 1, end - (i + 1));
                }
                return "";
            }
            size_t end = i;
            while (end < tag.size() && !std::isspace(static_cast<unsigned char>(tag[end])) && tag[end] != '>') {
                end++;
            }
            return tag.substr(i, end - i);
        }
        pos += name_len;
    }
    return "";
}

std::string
resolve_relative_url(GUri* base_uri, const std::string& fallback_base, const std::string& href)
{
    if (href.empty()) return "";
    if (g_ascii_strncasecmp(href.c_str(), "http://", 7) == 0 ||
        g_ascii_strncasecmp(href.c_str(), "https://", 8) == 0 ||
        g_ascii_strncasecmp(href.c_str(), "data:", 5) == 0) {
        return href;
    }
    GUri* owned_base = nullptr;
    if (!base_uri) {
        owned_base = g_uri_parse(fallback_base.c_str(), G_URI_FLAGS_NONE, nullptr);
        base_uri = owned_base;
    }
    defer([owned_base]{ if (owned_base) g_uri_unref(owned_base); });
    if (!base_uri) return "";

    GUri* resolved = g_uri_parse_relative(base_uri, href.c_str(), G_URI_FLAGS_NONE, nullptr);
    if (!resolved) return "";
    defer([resolved]{ g_uri_unref(resolved); });

    char* str = g_uri_to_string(resolved);
    std::string out = str ? str : "";
    g_free(str);
    return out;
}

// Extracts icon URLs from HTML <head>, ordered best-first
std::vector<std::string>
extract_html_icon_urls(const char* html_data, size_t html_len, GUri* base_uri, const std::string& fallback_base)
{
    size_t scan_len = std::min<size_t>(html_len, 131072);
    std::string html(html_data, scan_len);
    std::string lower = ascii_lower(html);

    size_t head_end = lower.find("</head>");
    if (head_end != std::string::npos) {
        scan_len = head_end;
    }

    struct ScoredUrl {
        int priority;
        std::string url;
    };
    std::vector<ScoredUrl> found;

    size_t pos = 0;
    while (pos < scan_len && (pos = lower.find("<link", pos)) != std::string::npos) {
        if (pos + 5 < lower.size() && !std::isspace(static_cast<unsigned char>(lower[pos + 5])) && lower[pos + 5] != '/') {
            pos += 5;
            continue;
        }
        size_t close = lower.find('>', pos + 5);
        if (close == std::string::npos || close > scan_len + 1024) break;

        std::string tag = html.substr(pos, close - pos + 1);
        std::string lower_tag = lower.substr(pos, close - pos + 1);
        pos = close + 1;

        std::string rel = ascii_lower(extract_attr(tag, lower_tag, "rel"));
        if (rel.find("icon") == std::string::npos) continue;
        // Skip Safari monochrome mask-icon unless nothing else exists
        int priority = 2;
        if (rel.find("mask-icon") != std::string::npos) {
            priority = 0;
        } else if (rel == "icon" || rel == "shortcut icon") {
            priority = 3;
        } else if (rel.find("apple-touch-icon") != std::string::npos) {
            priority = 2;
        }

        std::string href = extract_attr(tag, lower_tag, "href");
        std::string resolved = resolve_relative_url(base_uri, fallback_base, href);
        if (!resolved.empty()) {
            found.push_back({priority, std::move(resolved)});
        }
    }

    std::stable_sort(found.begin(), found.end(),
        [](const ScoredUrl& a, const ScoredUrl& b) { return a.priority > b.priority; });

    std::vector<std::string> urls;
    for (auto& item : found) {
        if (std::find(urls.begin(), urls.end(), item.url) == urls.end()) {
            urls.push_back(std::move(item.url));
        }
    }
    return urls;
}

} // namespace orion::gtk
