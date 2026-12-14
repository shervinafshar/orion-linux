#include "util/extension_store.h"

#include <common/src/uri.h>

#include <algorithm>
#include <cctype>
#include <vector>

namespace orion {

namespace {

// Same Chrome version as the curated list (extension_list.json); the store
// serves the newest package that supports it.
constexpr const char* chrome_product_version = "146.0.0.0";

std::vector<std::string>
path_segments(const std::string& path)
{
    std::vector<std::string> segments;
    size_t start = 0;
    while(start < path.size()) {
        size_t end = path.find('/', start);
        if(end == std::string::npos) end = path.size();
        if(end > start) segments.push_back(path.substr(start, end - start));
        start = end + 1;
    }
    return segments;
}

bool
is_chrome_extension_id(const std::string& value)
{
    return value.size() == 32 && std::all_of(value.begin(), value.end(), [](char c) { return c >= 'a' && c <= 'p'; });
}

bool
is_addon_slug(const std::string& value)
{
    return !value.empty() && value.size() <= 200 && std::all_of(value.begin(), value.end(), [](unsigned char c) {
        return std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '@' || c == '%';
    });
}

std::string
lower(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return std::tolower(c); });
    return value;
}

// Cuts the store's suffix from a page title.
std::string
name_from_title(std::string title)
{
    for(const char* separator : {" - Chrome Web Store", " \u2013 Get this Extension for", " - Get this Extension for",
             " \u2013 Firefox", " - Firefox"}) {
        if(auto at = title.find(separator); at != std::string::npos) {
            title.erase(at);
            break;
        }
    }
    while(!title.empty() && std::isspace(static_cast<unsigned char>(title.back()))) title.pop_back();
    return title;
}

} // namespace

std::optional<StoreExtensionPage>
store_extension_page_for_uri(const std::string& uri_text)
{
    const Uri uri = Uri::parse_strict(uri_text.c_str());
    if(lower(uri.scheme()) != "https") return std::nullopt;
    const std::string host = lower(uri.authority());
    const auto segments = path_segments(uri.path());

    // https://chromewebstore.google.com/detail/<slug>/<id>  (or /detail/<id>)
    // https://chrome.google.com/webstore/detail/<slug>/<id>
    size_t detail = std::string::npos;
    if(host == "chromewebstore.google.com" && !segments.empty() && segments[0] == "detail") {
        detail = 0;
    } else if(host == "chrome.google.com" && segments.size() > 1 && segments[0] == "webstore" && segments[1] == "detail") {
        detail = 1;
    }
    if(detail != std::string::npos) {
        for(size_t i = detail + 1; i < segments.size(); ++i) {
            if(is_chrome_extension_id(segments[i])) {
                return StoreExtensionPage{.type = ExtensionType::chrome, .id = segments[i]};
            }
        }
        return std::nullopt;
    }

    // https://addons.mozilla.org/<locale>/firefox/addon/<slug>/
    if(host == "addons.mozilla.org") {
        for(size_t i = 0; i + 1 < segments.size(); ++i) {
            if(segments[i] == "addon" && i > 0 && segments[i - 1] == "firefox" && is_addon_slug(segments[i + 1])) {
                return StoreExtensionPage{.type = ExtensionType::firefox, .id = segments[i + 1]};
            }
        }
    }
    return std::nullopt;
}

WebExtensions::ExtensionInfo
store_extension_info(const StoreExtensionPage& page, const std::string& page_title)
{
    WebExtensions::ExtensionInfo info{};
    std::string name = name_from_title(page_title);
    if(name.empty()) name = page.id;
    info.name = name;
    info.displayName = name;
    if(page.type == ExtensionType::chrome) {
        info.webExtType = "chrome";
        info.webExtID = page.id;
        info.installURL = std::string("https://clients2.google.com/service/update2/crx?response=redirect"
            "&acceptformat=crx2,crx3&x=id%3D") + page.id + "%26uc&prodversion=" + chrome_product_version;
    } else {
        info.webExtType = "firefox";
        info.installURL = "https://addons.mozilla.org/firefox/downloads/latest/" + page.id + "/latest.xpi";
    }
    return info;
}

} // namespace orion
