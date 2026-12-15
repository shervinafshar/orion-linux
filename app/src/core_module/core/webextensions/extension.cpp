#include <common/src/log.h>
#include <common/src/uri.h>
#include <common/src/coalesce.h>
#include <core/webextensions/extension.h>
#include <core/webextensions/repository.h>
#include <core/webextensions/locale.h>
#include <core/webextensions/granted_permissions.h>
#include <core/webextensions/registered_content_scripts.h>

#include <algorithm>
#include <cctype>

using namespace orion;

namespace WebExtensions {

class WebExtensionImpl : public WebExtension {
public:
    WebExtensionImpl(
        orion::ExtensionId extension_id,
        std::shared_ptr<WebExtensionResources> resources,
        bool debug_mode);

    orion::ExtensionId extension_id() const override;
    const WebExtensionResources& resources() const override;

    std::optional<std::string> manifest_uri() const override;
    std::optional<std::string> document_uri(WebExtensionDocumentKind kind) const override;
    std::optional<std::string> default_popup_uri() const override;
    std::optional<std::string> default_sidebar_uri() const override;
    std::optional<std::string> background_page_uri() const override;
    std::optional<std::string> background_service_worker_uri() const override;
    bool uses_background_service_worker() const override;
    std::vector<std::string> background_script_uris() const override;
    std::vector<WebExtensionContentScript> content_scripts() const override;
    std::vector<std::string> permissions() const override;
    std::vector<std::string> api_permissions() const override;
    std::vector<std::string> optional_permissions() const override;
    std::vector<std::string> optional_host_permissions() const override;
    bool can_access_url(const std::string& url) const override;
    std::vector<WebExtensionContentScript> manifest_content_scripts() const;
    std::vector<std::string> host_patterns() const;

    std::optional<std::string> default_title() const override;
    std::optional<WebExtensionResourceData> default_icon_data() const override;

    std::optional<std::string> default_locale() const override;

protected:
    ManifestBrowserAction action() const;
    ManifestSidebarAction sidebar_action() const;
    ManifestSidePanel side_panel() const;
    ManifestBackground background() const;

private:
    orion::ExtensionId m_extension_id;
    std::shared_ptr<WebExtensionResources> m_resources;
    bool m_debug_mode = false;
};

static std::optional<std::string>
make_uri(const WebExtension& extension, const std::optional<std::string>& path)
{
    if(!path || path->empty()) {
        return std::nullopt;
    }
    std::string prefix = extension.resources().scheme() + "://" + extension.extension_id().value;
    if(path.value()[0] != '/') {
        prefix += "/";
    }
    return prefix + path.value();
}

WebExtensionImpl::WebExtensionImpl(
    orion::ExtensionId extension_id,
    std::shared_ptr<WebExtensionResources> resources,
    bool debug_mode)
{
    m_extension_id = extension_id;
    m_resources = resources;
    m_debug_mode = debug_mode;
}

orion::ExtensionId
WebExtensionImpl::extension_id() const
{
    return m_extension_id;
}

const WebExtensionResources&
WebExtensionImpl::resources() const
{
    return *m_resources.get();
}

std::optional<std::string>
WebExtensionImpl::manifest_uri() const
{
    return make_uri(*this, "manifest.json");
}

ManifestBrowserAction
WebExtensionImpl::action() const
{
    switch(m_resources->manifest().manifest_version.value_or(2)) {
        case 2: return m_resources->manifest().browser_action.value_or(ManifestBrowserAction());
        case 3: return m_resources->manifest().action.value_or(ManifestBrowserAction());
        default: return ManifestBrowserAction();
    }
}

ManifestSidebarAction
WebExtensionImpl::sidebar_action() const
{
    return m_resources->manifest().sidebar_action.value_or(ManifestSidebarAction());
}

ManifestSidePanel
WebExtensionImpl::side_panel() const
{
    return m_resources->manifest().side_panel.value_or(ManifestSidePanel());
}

ManifestBackground
WebExtensionImpl::background() const
{
    return m_resources->manifest().background.value_or(ManifestBackground());
}

std::optional<std::string>
WebExtensionImpl::document_uri(WebExtensionDocumentKind kind) const
{
    switch(kind) {
        case WebExtensionDocumentKind::popup:
            return default_popup_uri();
        case WebExtensionDocumentKind::sidebar:
            return default_sidebar_uri();
        case WebExtensionDocumentKind::background_page:
            return background_page_uri();
        case WebExtensionDocumentKind::background_service_worker:
            return background_service_worker_uri();
        case WebExtensionDocumentKind::options: {
            // options_ui.page (current) or options_page (older manifests)
            const auto& manifest = m_resources->manifest();
            const std::optional<std::string> ui_page = manifest.options_ui
                ? manifest.options_ui->page : std::nullopt;
            return make_uri(*this, coalesce(ui_page, manifest.options_page));
        }
    }
    return std::nullopt;
}

std::optional<std::string>
WebExtensionImpl::default_popup_uri() const
{
    return make_uri(*this, action().default_popup);
}

std::optional<std::string>
WebExtensionImpl::default_sidebar_uri() const
{
    return make_uri(*this, coalesce(sidebar_action().default_panel, side_panel().default_path));
}

std::optional<std::string>
WebExtensionImpl::background_page_uri() const
{
    return make_uri(*this, m_resources->background_page_path());
}

std::optional<std::string>
WebExtensionImpl::background_service_worker_uri() const
{
    return make_uri(*this, background().service_worker);
}

bool
WebExtensionImpl::uses_background_service_worker() const
{
    return m_resources->background_page_is_service_worker();
}

std::vector<std::string>
WebExtensionImpl::background_script_uris() const
{
    std::vector<std::string> result;
    for(const auto& script : background().scripts.value_or(std::vector<std::string>())) {
        auto uri = make_uri(*this, script);
        if(uri) {
            result.push_back(*uri);
        }
    }
    return result;
}

namespace {
bool match_pattern_covers(const std::string& outer, const std::string& inner);
} // namespace

std::vector<WebExtensionContentScript>
WebExtensionImpl::content_scripts() const
{
    // Manifest scripts, then those added with scripting.registerContentScripts.
    // A registered script only runs where the extension has host access;
    // registering a pattern never grants access by itself.
    std::vector<WebExtensionContentScript> result = manifest_content_scripts();
    const auto hosts = host_patterns();
    for(const auto& script : RegisteredContentScripts::instance().get(m_extension_id.value)) {
        std::vector<std::string> matches;
        for(const auto& match : script.matches) {
            if(std::any_of(hosts.begin(), hosts.end(),
                   [&match](const std::string& host) { return match_pattern_covers(host, match); })) {
                matches.push_back(match);
            }
        }
        if(matches.empty()) continue;
        result.push_back(WebExtensionContentScript {
            .extension_id = m_extension_id,
            .matches = std::move(matches),
            .exclude_matches = script.exclude_matches,
            .js = script.js,
            .css = script.css,
            .run_at = script.run_at,
            .world = script.world,
            .all_frames = script.all_frames,
        });
    }
    return result;
}

std::vector<WebExtensionContentScript>
WebExtensionImpl::manifest_content_scripts() const
{
    std::vector<WebExtensionContentScript> result;
    for(const auto& script : m_resources->manifest().content_scripts.value_or(std::vector<ManifestContentScript>())) {
        result.push_back(WebExtensionContentScript {
            .extension_id = m_extension_id,
            .matches = script.matches.value_or(std::vector<std::string>()),
            .exclude_matches = script.exclude_matches.value_or(std::vector<std::string>()),
            .js = script.js.value_or(std::vector<std::string>()),
            .css = script.css.value_or(std::vector<std::string>()),
            .run_at = script.run_at,
            .world = script.world,
            .all_frames = script.all_frames.value_or(false),
        });
    }
    return result;
}

std::vector<std::string>
WebExtensionImpl::permissions() const
{
    auto permissions = m_resources->manifest().permissions.value_or(std::vector<std::string>());

    // The debug capability is declared like a normal permission, but it is
    // granted only when Orion itself runs in debug mode.
    if (!m_debug_mode) {
        std::erase(permissions, "debug");
    }
    // Optional permissions the user granted (only those still declared).
    const auto optional = optional_permissions();
    for (const auto& granted : GrantedPermissions::instance().get(m_extension_id.value).permissions) {
        if (std::find(optional.begin(), optional.end(), granted) != optional.end()
            && std::find(permissions.begin(), permissions.end(), granted) == permissions.end()) {
            permissions.push_back(granted);
        }
    }
    return permissions;
}

std::vector<std::string>
WebExtensionImpl::optional_permissions() const
{
    return m_resources->manifest().optional_permissions.value_or(std::vector<std::string>());
}

std::vector<std::string>
WebExtensionImpl::optional_host_permissions() const
{
    return m_resources->manifest().optional_host_permissions.value_or(std::vector<std::string>());
}

std::vector<std::string>
WebExtensionImpl::api_permissions() const
{
    auto all = permissions();
    for (const auto& optional : optional_permissions()) {
        if (std::find(all.begin(), all.end(), optional) == all.end()) all.push_back(optional);
    }
    return all;
}

namespace {

// '*' matches any run of characters.
bool
glob_matches(const std::string& pattern, const std::string& text)
{
    size_t p = 0, t = 0, star = std::string::npos, mark = 0;
    while(t < text.size()) {
        if(p < pattern.size() && pattern[p] == '*') {
            star = p++;
            mark = t;
        } else if(p < pattern.size() && pattern[p] == text[t]) {
            ++p;
            ++t;
        } else if(star != std::string::npos) {
            p = star + 1;
            t = ++mark;
        } else {
            return false;
        }
    }
    while(p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

std::string
lower(std::string s)
{
    for(auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// A WebExtension match pattern: <all_urls> or <scheme>://<host><path>.
bool
match_pattern_matches(const std::string& pattern, const orion::Uri& uri)
{
    const std::string scheme = lower(uri.scheme());
    const bool web_scheme = scheme == "http" || scheme == "https" || scheme == "ws" || scheme == "wss";
    if(pattern == "<all_urls>") {
        return web_scheme || scheme == "file" || scheme == "ftp";
    }
    const size_t separator = pattern.find("://");
    if(separator == std::string::npos) return false;
    const std::string pattern_scheme = lower(pattern.substr(0, separator));
    if(pattern_scheme == "*" ? !web_scheme : pattern_scheme != scheme) return false;

    const size_t path_start = pattern.find('/', separator + 3);
    const std::string pattern_host = lower(pattern.substr(separator + 3,
        path_start == std::string::npos ? std::string::npos : path_start - separator - 3));
    const std::string pattern_path = path_start == std::string::npos ? "/*" : pattern.substr(path_start);

    // Host without user info and port.
    std::string host = lower(uri.authority());
    if(const size_t at = host.rfind('@'); at != std::string::npos) host.erase(0, at + 1);
    if(!host.empty() && host.front() == '[') {
        if(const size_t end = host.find(']'); end != std::string::npos) host.erase(end + 1);
    } else if(const size_t colon = host.find(':'); colon != std::string::npos) {
        host.erase(colon);
    }
    if(pattern_host != "*") {
        if(pattern_host.rfind("*.", 0) == 0) {
            const std::string base = pattern_host.substr(2);
            const bool same = host == base;
            const bool sub = host.size() > base.size() + 1
                && host.compare(host.size() - base.size(), base.size(), base) == 0
                && host[host.size() - base.size() - 1] == '.';
            if(!same && !sub) return false;
        } else if(pattern_host != host) {
            return false;
        }
    }
    std::string path = uri.path().empty() ? "/" : uri.path();
    if(!uri.query().empty()) path += "?" + uri.query();
    return glob_matches(pattern_path, path);
}

// Whether host pattern `outer` covers every URL that match pattern `inner`
// can match (used for registered content scripts).
bool
match_pattern_covers(const std::string& outer, const std::string& inner)
{
    if(outer == inner || outer == "<all_urls>") return true;
    if(inner == "<all_urls>") return false;
    auto split = [](const std::string& pattern, std::string* scheme, std::string* host, std::string* path) {
        const size_t sep = pattern.find("://");
        if(sep == std::string::npos) return false;
        *scheme = lower(pattern.substr(0, sep));
        const size_t path_start = pattern.find('/', sep + 3);
        *host = lower(pattern.substr(sep + 3, path_start == std::string::npos ? std::string::npos : path_start - sep - 3));
        *path = path_start == std::string::npos ? "/*" : pattern.substr(path_start);
        return true;
    };
    std::string os, oh, op, is, ih, ip;
    if(!split(outer, &os, &oh, &op) || !split(inner, &is, &ih, &ip)) return false;
    const bool scheme_ok = os == is || (os == "*" && (is == "http" || is == "https" || is == "*"));
    if(!scheme_ok) return false;
    bool host_ok = oh == "*" || oh == ih;
    if(!host_ok && oh.rfind("*.", 0) == 0) {
        const std::string base = oh.substr(2);
        std::string h = ih.rfind("*.", 0) == 0 ? ih.substr(2) : ih;
        host_ok = h == base || (h.size() > base.size() && h.compare(h.size() - base.size(), base.size(), base) == 0
            && h[h.size() - base.size() - 1] == '.');
    }
    if(!host_ok) return false;
    return op == "/*" || op == ip;
}

} // namespace

std::vector<std::string>
WebExtensionImpl::host_patterns() const
{
    std::vector<std::string> patterns = m_resources->manifest().host_permissions.value_or(std::vector<std::string>());
    // Manifest V2 lists host patterns among the permissions.
    for(const auto& permission : m_resources->manifest().permissions.value_or(std::vector<std::string>())) {
        if(permission == "<all_urls>" || permission.find("://") != std::string::npos) patterns.push_back(permission);
    }
    // Manifest content script matches also grant access to those hosts, as
    // in Chrome (registered scripts do not).
    for(const auto& script : manifest_content_scripts()) {
        patterns.insert(patterns.end(), script.matches.begin(), script.matches.end());
    }
    // Hosts the user granted through permissions.request.
    for(const auto& origin : GrantedPermissions::instance().get(m_extension_id.value).origins) {
        patterns.push_back(origin);
    }
    return patterns;
}

bool
WebExtensionImpl::can_access_url(const std::string& url) const
{
    const orion::Uri uri = orion::Uri::parse(url.c_str());
    const auto patterns = host_patterns();
    return std::any_of(patterns.begin(), patterns.end(),
        [&uri](const std::string& pattern) { return match_pattern_matches(pattern, uri); });
}

std::optional<std::string>
WebExtensionImpl::default_title() const
{
    auto title = coalesce(action().default_title, m_resources->manifest().name);
    if(title) title = localize_manifest_string(*this, *title);
    return title;
}

std::optional<WebExtensionResourceData>
WebExtensionImpl::default_icon_data() const
{
    auto default_icon = coalesce(action().default_icon, m_resources->manifest().icons);
    if(default_icon && !default_icon->is_null()) {
        auto& variant = default_icon->variant();
        if (auto* value = std::get_if<std::string>(&variant)) {
            return m_resources->data_for_path(*value);
        }
        if (auto* value = std::get_if<rfl::Object<rfl::Generic>>(&variant)) {
            rfl::Generic last_icon = value->crbegin()->second;
            if(auto* value = std::get_if<std::string>(&last_icon.variant())) {
                return m_resources->data_for_path(*value);
            }
        }
    }
    return std::nullopt;
}

std::optional<std::string>
WebExtensionImpl::default_locale() const
{
    return m_resources->manifest().default_locale;
}

std::shared_ptr<WebExtension>
WebExtension::create(
    orion::ExtensionId extension_id,
    std::shared_ptr<WebExtensionResources> resources,
    bool debug_mode)
{
    return std::make_shared<WebExtensionImpl>(extension_id, resources, debug_mode);
}

} // namespace WebExtensions
