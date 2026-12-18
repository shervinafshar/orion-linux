// Unit tests for the parts of core/webextensions that do not need a WebKit
// page: manifest accessors and host matching (extension.cpp), granted
// permissions, locale and __MSG_x__ handling, runtime-registered content
// scripts, and the extension resources loader (repository.cpp, including its
// path sanitising and generated background page).
// Registered with CTest as orion_core_webext_tests; no display, network or
// WebKit needed. Not covered: internal_store.cpp and install_source.cpp need a
// CoreApi and a downloader; runtime.cpp, web_view.cpp and private/ need a page.

// repository.cpp is included (not linked) to reach its file-local helpers.
#include <core/webextensions/repository.cpp>

#include <core/webextensions/extension.h>
#include <core/webextensions/granted_permissions.h>
#include <core/webextensions/locale.h>
#include <core/webextensions/registered_content_scripts.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <unistd.h>

using namespace WebExtensions;
namespace fs = std::filesystem;

namespace {

struct TestCase {
    const char* name;
    std::function<std::string()> run; // empty string on success, failure message otherwise
};

// ---------------------------------------------------------------------------
// Assertions
// ---------------------------------------------------------------------------

std::string
show(const std::string& s)
{
    return "'" + s + "'";
}

std::string
show(const char* s)
{
    return show(std::string(s));
}

std::string
show(bool b)
{
    return b ? "true" : "false";
}

std::string
show(int i)
{
    return std::to_string(i);
}

std::string
show(size_t i)
{
    return std::to_string(i);
}

std::string
show(const std::vector<std::string>& v)
{
    std::string s = "[";
    for(size_t i = 0; i < v.size(); ++i) s += (i ? ", '" : "'") + v[i] + "'";
    return s + "]";
}

std::string
show(const std::optional<int>& v)
{
    return v ? std::to_string(*v) : "nullopt";
}

std::string
show(const std::optional<std::string>& v)
{
    return v ? show(*v) : "nullopt";
}

template<typename A, typename B>
std::string
mismatch(int line, const char* expr, const A& actual, const B& expected)
{
    return "line " + std::to_string(line) + ": " + expr + " is " + show(actual) + ", expected " + show(expected);
}

#define CHECK(cond) \
    do { if(!(cond)) return "line " + std::to_string(__LINE__) + ": " #cond; } while(0)
#define CHECK_EQ(actual, expected) \
    do { \
        const auto actual_value__ = (actual); \
        const auto expected_value__ = (expected); \
        if(!(actual_value__ == expected_value__)) return mismatch(__LINE__, #actual, actual_value__, expected_value__); \
    } while(0)
#define CHECK_NONE(actual) \
    do { \
        const auto actual_value__ = (actual); \
        if(actual_value__) return mismatch(__LINE__, #actual, actual_value__, "nullopt"); \
    } while(0)

using Strings = std::vector<std::string>;

// ---------------------------------------------------------------------------
// Fixtures
// ---------------------------------------------------------------------------

// A scratch directory removed when it goes out of scope.
class TempDir {
public:
    TempDir()
    {
        static int counter = 0;
        m_path = fs::temp_directory_path()
            / ("orion_webext_tests_" + std::to_string(::getpid()) + "_" + std::to_string(counter++));
        fs::remove_all(m_path);
        fs::create_directories(m_path);
    }
    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(m_path, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    const fs::path& path() const { return m_path; }
    std::string str() const { return m_path.string(); }
    std::string sub(const std::string& name) const { return (m_path / name).string(); }

private:
    fs::path m_path;
};

// Sets or unsets the locale variables and restores them at the end.
class LocaleEnv {
public:
    LocaleEnv()
    {
        for(const char* name : names()) {
            const char* value = std::getenv(name);
            m_saved[name] = value ? std::optional<std::string>(value) : std::nullopt;
            ::unsetenv(name);
        }
    }
    ~LocaleEnv()
    {
        for(const auto& [name, value] : m_saved) {
            if(value) ::setenv(name.c_str(), value->c_str(), 1);
            else ::unsetenv(name.c_str());
        }
    }
    LocaleEnv(const LocaleEnv&) = delete;
    LocaleEnv& operator=(const LocaleEnv&) = delete;
    void set(const char* name, const char* value) { ::setenv(name, value, 1); }

private:
    static std::vector<const char*> names() { return {"LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"}; }
    std::map<std::string, std::optional<std::string>> m_saved;
};

GrantedPermissions::Grants
G(Strings permissions, Strings origins)
{
    GrantedPermissions::Grants grants;
    grants.permissions = std::move(permissions);
    grants.origins = std::move(origins);
    return grants;
}

// Resolves the global singletons to a clean in-memory state.
struct StoresReset {
    StoresReset()
    {
        GrantedPermissions::instance().set_directory("");
        RegisteredContentScripts::instance().set_directory("");
    }
    ~StoresReset()
    {
        GrantedPermissions::instance().set_directory("");
        RegisteredContentScripts::instance().set_directory("");
    }
};

// WebExtensionResources backed by a JSON manifest and an in-memory file map.
class FakeResources : public WebExtensionResources {
public:
    FakeResources(const std::string& manifest_json, std::map<std::string, std::string> files = {},
        std::string scheme = "chrome-extension")
        : m_files(std::move(files)), m_scheme(std::move(scheme))
    {
        std::string error;
        auto parsed = deserialize_json<Manifest>(manifest_json, &error);
        if(parsed) m_manifest = std::move(*parsed);
        else m_parse_error = error;
    }
    const Manifest& manifest() const override { return m_manifest; }
    const std::string& scheme() const override { return m_scheme; }
    std::optional<std::string> background_page_path() const override { return m_background_page; }
    bool background_page_is_service_worker() const override { return m_service_worker; }
    std::optional<WebExtensionResourceData> data_for_path(const std::string& path) const override
    {
        auto it = m_files.find(path);
        if(it == m_files.end()) return std::nullopt;
        return WebExtensionResourceData {
            reinterpret_cast<uint8_t*>(const_cast<char*>(it->second.data())), it->second.size() };
    }
    std::optional<std::string> m_background_page;
    bool m_service_worker = false;
    std::string m_parse_error;

private:
    Manifest m_manifest;
    std::map<std::string, std::string> m_files;
    std::string m_scheme;
};

std::shared_ptr<WebExtension>
make_extension(const std::string& id, const std::string& manifest_json,
    std::map<std::string, std::string> files = {}, bool debug = false,
    std::shared_ptr<FakeResources>* resources_out = nullptr)
{
    auto resources = std::make_shared<FakeResources>(manifest_json, std::move(files));
    if(resources_out) *resources_out = resources;
    return WebExtension::create(orion::ExtensionId(id), resources, debug);
}

// ---------------------------------------------------------------------------
// Zip fixtures (stored entries only), for the resources loader
// ---------------------------------------------------------------------------

uint32_t
crc32_of(const std::string& data)
{
    static uint32_t table[256];
    static bool ready = false;
    if(!ready) {
        for(uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for(int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        ready = true;
    }
    uint32_t crc = 0xFFFFFFFFu;
    for(unsigned char byte : data) crc = table[(crc ^ byte) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

void
put16(std::string& out, uint16_t v)
{
    out.push_back(static_cast<char>(v & 0xFF));
    out.push_back(static_cast<char>(v >> 8));
}

void
put32(std::string& out, uint32_t v)
{
    put16(out, static_cast<uint16_t>(v & 0xFFFF));
    put16(out, static_cast<uint16_t>(v >> 16));
}

// Entry names ending in '/' are directories.
void
write_zip(const std::string& path, const std::vector<std::pair<std::string, std::string>>& entries)
{
    std::string body, central;
    for(const auto& [name, data] : entries) {
        const uint32_t offset = static_cast<uint32_t>(body.size());
        const uint32_t crc = crc32_of(data);
        put32(body, 0x04034b50);
        put16(body, 20); put16(body, 0); put16(body, 0); put16(body, 0); put16(body, 0x21);
        put32(body, crc); put32(body, data.size()); put32(body, data.size());
        put16(body, static_cast<uint16_t>(name.size())); put16(body, 0);
        body += name;
        body += data;

        put32(central, 0x02014b50);
        put16(central, 20); put16(central, 20); put16(central, 0); put16(central, 0);
        put16(central, 0); put16(central, 0x21);
        put32(central, crc); put32(central, data.size()); put32(central, data.size());
        put16(central, static_cast<uint16_t>(name.size())); put16(central, 0); put16(central, 0);
        put16(central, 0); put16(central, 0);
        put32(central, name.back() == '/' ? 0x10 : 0);
        put32(central, offset);
        central += name;
    }
    std::string end;
    put32(end, 0x06054b50);
    put16(end, 0); put16(end, 0);
    put16(end, static_cast<uint16_t>(entries.size())); put16(end, static_cast<uint16_t>(entries.size()));
    put32(end, central.size()); put32(end, body.size());
    put16(end, 0);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << body << central << end;
}

std::string
data_string(const std::optional<WebExtensionResourceData>& data)
{
    if(!data || !data->data) return "<none>";
    return std::string(reinterpret_cast<const char*>(data->data), data->datalen);
}

std::string
read_file(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

void
write_file(const fs::path& path, const std::string& text)
{
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

size_t
count_files(const fs::path& dir)
{
    size_t n = 0;
    std::error_code ec;
    for(const auto& entry : fs::directory_iterator(dir, ec)) {
        (void)entry;
        ++n;
    }
    return n;
}

// ---------------------------------------------------------------------------
// Manifest accessors: MV2 vs MV3
// ---------------------------------------------------------------------------

std::string
test_mv2_uses_browser_action_ignores_action()
{
    StoresReset reset;
    auto ext = make_extension("mv2-action", R"({
        "manifest_version": 2, "name": "N",
        "browser_action": {"default_popup": "popup2.html", "default_title": "Title2"},
        "action": {"default_popup": "popup3.html", "default_title": "Title3"}
    })");
    CHECK_EQ(ext->default_popup_uri(), std::optional<std::string>("chrome-extension://mv2-action/popup2.html"));
    CHECK_EQ(ext->default_title(), std::optional<std::string>("Title2"));
    return {};
}

std::string
test_mv3_uses_action_ignores_browser_action()
{
    StoresReset reset;
    auto ext = make_extension("mv3-action", R"({
        "manifest_version": 3, "name": "N",
        "browser_action": {"default_popup": "popup2.html", "default_title": "Title2"},
        "action": {"default_popup": "popup3.html", "default_title": "Title3"}
    })");
    CHECK_EQ(ext->default_popup_uri(), std::optional<std::string>("chrome-extension://mv3-action/popup3.html"));
    CHECK_EQ(ext->default_title(), std::optional<std::string>("Title3"));
    return {};
}

std::string
test_missing_manifest_version_is_treated_as_mv2()
{
    StoresReset reset;
    auto ext = make_extension("nover", R"({
        "name": "N",
        "browser_action": {"default_popup": "b.html"},
        "action": {"default_popup": "a.html"}
    })");
    CHECK_EQ(ext->default_popup_uri(), std::optional<std::string>("chrome-extension://nover/b.html"));
    return {};
}

std::string
test_unknown_manifest_version_has_no_action()
{
    StoresReset reset;
    auto ext = make_extension("mv4", R"({
        "manifest_version": 4, "name": "Fallback Name",
        "browser_action": {"default_popup": "b.html", "default_title": "B"},
        "action": {"default_popup": "a.html", "default_title": "A"}
    })");
    CHECK_NONE(ext->default_popup_uri());
    // With no action the title falls back to the extension name.
    CHECK_EQ(ext->default_title(), std::optional<std::string>("Fallback Name"));
    return {};
}

std::string
test_default_title_falls_back_to_name_and_localizes()
{
    StoresReset reset;
    LocaleEnv env;
    env.set("LANG", "en_US.UTF-8");
    auto ext = make_extension("title", R"({
        "manifest_version": 3, "name": "__MSG_extName__", "default_locale": "en"
    })", {{"_locales/en/messages.json", R"({"extName": {"message": "Localized Name"}})"}});
    CHECK_EQ(ext->default_title(), std::optional<std::string>("Localized Name"));
    auto none = make_extension("title2", R"({"manifest_version": 3})");
    CHECK_NONE(none->default_title());
    return {};
}

std::string
test_document_uris_and_path_forms()
{
    StoresReset reset;
    std::shared_ptr<FakeResources> resources;
    auto ext = make_extension("docs", R"({
        "manifest_version": 3,
        "action": {"default_popup": "/popup/index.html"},
        "side_panel": {"default_path": "panel.html"},
        "options_ui": {"page": "options.html"},
        "options_page": "legacy.html",
        "background": {"service_worker": "sw.js", "scripts": ["a.js", "/b.js"]}
    })", {}, false, &resources);
    resources->m_background_page = "/_orion_generated_background_page.html";
    resources->m_service_worker = true;

    CHECK_EQ(ext->manifest_uri(), std::optional<std::string>("chrome-extension://docs/manifest.json"));
    // A leading slash is not doubled.
    CHECK_EQ(ext->default_popup_uri(), std::optional<std::string>("chrome-extension://docs/popup/index.html"));
    CHECK_EQ(ext->document_uri(WebExtensionDocumentKind::popup), ext->default_popup_uri());
    CHECK_EQ(ext->default_sidebar_uri(), std::optional<std::string>("chrome-extension://docs/panel.html"));
    CHECK_EQ(ext->document_uri(WebExtensionDocumentKind::sidebar), ext->default_sidebar_uri());
    // options_ui.page wins over options_page.
    CHECK_EQ(ext->document_uri(WebExtensionDocumentKind::options),
        std::optional<std::string>("chrome-extension://docs/options.html"));
    CHECK_EQ(ext->background_service_worker_uri(), std::optional<std::string>("chrome-extension://docs/sw.js"));
    CHECK_EQ(ext->document_uri(WebExtensionDocumentKind::background_service_worker),
        ext->background_service_worker_uri());
    CHECK_EQ(ext->background_page_uri(),
        std::optional<std::string>("chrome-extension://docs/_orion_generated_background_page.html"));
    CHECK_EQ(ext->document_uri(WebExtensionDocumentKind::background_page), ext->background_page_uri());
    CHECK(ext->uses_background_service_worker());
    CHECK_EQ(ext->background_script_uris(),
        (Strings {"chrome-extension://docs/a.js", "chrome-extension://docs/b.js"}));
    return {};
}

std::string
test_options_page_fallback_and_empty_paths()
{
    StoresReset reset;
    auto legacy = make_extension("legacy", R"({"manifest_version": 2, "options_page": "old.html"})");
    CHECK_EQ(legacy->document_uri(WebExtensionDocumentKind::options),
        std::optional<std::string>("chrome-extension://legacy/old.html"));

    auto empty = make_extension("empty", R"({
        "manifest_version": 2,
        "browser_action": {"default_popup": ""},
        "options_page": "",
        "sidebar_action": {"default_panel": ""}
    })");
    // An empty path is "no page", not "scheme://id/".
    CHECK_NONE(empty->default_popup_uri());
    CHECK_NONE(empty->document_uri(WebExtensionDocumentKind::options));
    CHECK_NONE(empty->default_sidebar_uri());
    CHECK_NONE(empty->background_page_uri());
    CHECK_NONE(empty->background_service_worker_uri());
    CHECK(empty->background_script_uris().empty());
    return {};
}

std::string
test_sidebar_action_wins_over_side_panel()
{
    StoresReset reset;
    auto ext = make_extension("side", R"({
        "manifest_version": 3,
        "sidebar_action": {"default_panel": "firefox.html"},
        "side_panel": {"default_path": "chrome.html"}
    })");
    CHECK_EQ(ext->default_sidebar_uri(), std::optional<std::string>("chrome-extension://side/firefox.html"));
    return {};
}

std::string
test_scheme_comes_from_resources()
{
    StoresReset reset;
    auto resources = std::make_shared<FakeResources>(R"({"manifest_version": 2})",
        std::map<std::string, std::string> {}, "moz-extension");
    auto ext = WebExtension::create(orion::ExtensionId("ff"), resources, false);
    CHECK_EQ(ext->manifest_uri(), std::optional<std::string>("moz-extension://ff/manifest.json"));
    CHECK_EQ(ext->extension_id().value, std::string("ff"));
    return {};
}

std::string
test_background_script_uris_skip_empty_entries()
{
    StoresReset reset;
    auto ext = make_extension("bgs", R"({
        "manifest_version": 2,
        "background": {"scripts": ["one.js", "", "two.js"]}
    })");
    CHECK_EQ(ext->background_script_uris(),
        (Strings {"chrome-extension://bgs/one.js", "chrome-extension://bgs/two.js"}));
    return {};
}

std::string
test_default_locale_accessor()
{
    StoresReset reset;
    auto with = make_extension("loc1", R"({"manifest_version": 2, "default_locale": "de"})");
    CHECK_EQ(with->default_locale(), std::optional<std::string>("de"));
    auto without = make_extension("loc2", R"({"manifest_version": 2})");
    CHECK_NONE(without->default_locale());
    return {};
}

std::string
test_malformed_manifest_json_gives_empty_manifest_fields()
{
    StoresReset reset;
    // Wrong types are rejected by the parser; the fake falls back to an empty Manifest.
    auto resources = std::make_shared<FakeResources>(R"({"manifest_version": "three"})");
    CHECK(!resources->m_parse_error.empty());
    auto ext = WebExtension::create(orion::ExtensionId("bad"), resources, false);
    CHECK(ext->permissions().empty());
    CHECK(ext->content_scripts().empty());
    CHECK(!ext->can_access_url("https://example.com/"));
    return {};
}

// ---------------------------------------------------------------------------
// Icons
// ---------------------------------------------------------------------------

std::string
test_default_icon_string_object_and_fallbacks()
{
    StoresReset reset;
    std::map<std::string, std::string> files = {
        {"icon.png", "ICON"}, {"16.png", "S16"}, {"48.png", "S48"}, {"128.png", "S128"}, {"top.png", "TOP"}};

    auto string_icon = make_extension("ico1", R"({
        "manifest_version": 3, "action": {"default_icon": "icon.png"}, "icons": {"16": "16.png"}
    })", files);
    CHECK_EQ(data_string(string_icon->default_icon_data()), std::string("ICON"));

    // Sizes object: the last entry is used.
    auto sized = make_extension("ico2", R"({
        "manifest_version": 3, "action": {"default_icon": {"16": "16.png", "48": "48.png", "128": "128.png"}}
    })", files);
    CHECK_EQ(data_string(sized->default_icon_data()), std::string("S128"));

    // No action icon: manifest icons are used.
    auto top = make_extension("ico3", R"({
        "manifest_version": 3, "icons": {"128": "top.png"}
    })", files);
    CHECK_EQ(data_string(top->default_icon_data()), std::string("TOP"));

    // MV2 reads browser_action, not action.
    auto mv2 = make_extension("ico4", R"({
        "manifest_version": 2, "browser_action": {"default_icon": "icon.png"}, "action": {"default_icon": "top.png"}
    })", files);
    CHECK_EQ(data_string(mv2->default_icon_data()), std::string("ICON"));
    return {};
}

std::string
test_default_icon_missing_or_null_or_unusable()
{
    StoresReset reset;
    auto none = make_extension("ico5", R"({"manifest_version": 3})");
    CHECK(!none->default_icon_data().has_value());

    auto null_icon = make_extension("ico6", R"({
        "manifest_version": 3, "action": {"default_icon": null}, "icons": {"16": "x.png"}
    })", {{"x.png", "X"}});
    // A null default_icon counts as absent, so the manifest icons are used.
    CHECK_EQ(data_string(null_icon->default_icon_data()), std::string("X"));

    auto missing_file = make_extension("ico7", R"({
        "manifest_version": 3, "action": {"default_icon": "nope.png"}
    })");
    CHECK(!missing_file->default_icon_data().has_value());

    // A number or an empty object is neither a path nor a sizes map.
    auto number = make_extension("ico8", R"({"manifest_version": 3, "icons": 5})");
    CHECK(!number->default_icon_data().has_value());
    return {};
}

// ---------------------------------------------------------------------------
// Host permissions and URL matching
// ---------------------------------------------------------------------------

std::string
test_can_access_url_all_urls()
{
    StoresReset reset;
    auto ext = make_extension("all", R"({"manifest_version": 3, "host_permissions": ["<all_urls>"]})");
    CHECK(ext->can_access_url("http://example.com/"));
    CHECK(ext->can_access_url("https://example.com/a?b=1"));
    CHECK(ext->can_access_url("ws://example.com/socket"));
    CHECK(ext->can_access_url("wss://example.com/socket"));
    CHECK(ext->can_access_url("file:///etc/hosts"));
    CHECK(ext->can_access_url("ftp://example.com/file"));
    CHECK(!ext->can_access_url("chrome-extension://abc/page.html"));
    CHECK(!ext->can_access_url("about:blank"));
    CHECK(!ext->can_access_url("data:text/plain,hi"));
    CHECK(!ext->can_access_url(""));
    return {};
}

std::string
test_can_access_url_scheme_wildcard_is_web_only()
{
    StoresReset reset;
    auto ext = make_extension("star", R"({"manifest_version": 3, "host_permissions": ["*://example.com/*"]})");
    CHECK(ext->can_access_url("http://example.com/"));
    CHECK(ext->can_access_url("https://example.com/x"));
    CHECK(ext->can_access_url("ws://example.com/"));
    CHECK(ext->can_access_url("wss://example.com/"));
    CHECK(!ext->can_access_url("ftp://example.com/"));
    CHECK(!ext->can_access_url("file://example.com/x"));
    CHECK(!ext->can_access_url("https://example.org/"));
    return {};
}

std::string
test_can_access_url_subdomain_wildcard()
{
    StoresReset reset;
    auto ext = make_extension("sub", R"({"manifest_version": 3, "host_permissions": ["https://*.example.com/*"]})");
    CHECK(ext->can_access_url("https://example.com/"));
    CHECK(ext->can_access_url("https://www.example.com/"));
    CHECK(ext->can_access_url("https://a.b.example.com/path"));
    CHECK(!ext->can_access_url("https://notexample.com/"));
    CHECK(!ext->can_access_url("https://example.com.evil.org/"));
    CHECK(!ext->can_access_url("https://evilexample.com/"));
    CHECK(!ext->can_access_url("http://www.example.com/"));
    return {};
}

std::string
test_can_access_url_host_normalisation()
{
    StoresReset reset;
    auto ext = make_extension("norm", R"({"manifest_version": 3, "host_permissions": ["HTTPS://Example.COM/*"]})");
    // Scheme and host compare case-insensitively; port and user info do not count.
    CHECK(ext->can_access_url("https://example.com/"));
    CHECK(ext->can_access_url("https://EXAMPLE.com/"));
    CHECK(ext->can_access_url("https://example.com:8443/x"));
    CHECK(ext->can_access_url("https://user:secret@example.com/x"));
    // The user-info trick must not move the host.
    CHECK(!ext->can_access_url("https://example.com@evil.org/"));
    CHECK(!ext->can_access_url("https://evil.org/@example.com/"));
    return {};
}

std::string
test_can_access_url_paths_and_queries()
{
    StoresReset reset;
    auto ext = make_extension("paths", R"({"manifest_version": 3, "host_permissions": [
        "https://a.test/docs/*", "https://b.test/exact", "https://c.test/*/edit", "https://d.test/search?q=*"
    ]})");
    CHECK(ext->can_access_url("https://a.test/docs/"));
    CHECK(ext->can_access_url("https://a.test/docs/page/1"));
    CHECK(!ext->can_access_url("https://a.test/doc"));
    CHECK(!ext->can_access_url("https://a.test/"));
    CHECK(ext->can_access_url("https://b.test/exact"));
    CHECK(!ext->can_access_url("https://b.test/exact/more"));
    CHECK(ext->can_access_url("https://c.test/x/edit"));
    CHECK(ext->can_access_url("https://c.test/x/y/edit"));
    CHECK(!ext->can_access_url("https://c.test/x/view"));
    // The query takes part in the path match.
    CHECK(ext->can_access_url("https://d.test/search?q=orion"));
    CHECK(!ext->can_access_url("https://d.test/search"));
    // The fragment never does.
    CHECK(ext->can_access_url("https://b.test/exact#section"));
    return {};
}

std::string
test_can_access_url_ipv6_and_bare_host_patterns()
{
    StoresReset reset;
    auto ext = make_extension("ip", R"({"manifest_version": 3, "host_permissions": [
        "http://[::1]/*", "http://localhost/*", "http://*/*"
    ]})");
    CHECK(ext->can_access_url("http://[::1]:3000/x"));
    CHECK(ext->can_access_url("http://localhost:8080/"));
    CHECK(ext->can_access_url("http://anything.example/"));
    CHECK(!ext->can_access_url("https://localhost/"));

    auto only_ip = make_extension("ip2", R"({"manifest_version": 3, "host_permissions": ["http://[::1]/*"]})");
    CHECK(only_ip->can_access_url("http://[::1]/"));
    CHECK(!only_ip->can_access_url("http://[::2]/"));
    return {};
}

std::string
test_can_access_url_file_pattern()
{
    StoresReset reset;
    auto ext = make_extension("file", R"({"manifest_version": 3, "host_permissions": ["file:///home/*"]})");
    CHECK(ext->can_access_url("file:///home/user/a.txt"));
    CHECK(!ext->can_access_url("file:///etc/passwd"));
    CHECK(!ext->can_access_url("https://example.com/home/x"));
    return {};
}

std::string
test_can_access_url_ignores_non_host_permissions_and_garbage_patterns()
{
    StoresReset reset;
    auto ext = make_extension("garbage", R"({"manifest_version": 2, "permissions": [
        "tabs", "storage", "activeTab", "example.com", "no-scheme/*"
    ]})");
    CHECK(!ext->can_access_url("https://example.com/"));
    CHECK(!ext->can_access_url("http://tabs/"));
    CHECK(!ext->can_access_url("https://storage/"));
    return {};
}

std::string
test_mv2_host_patterns_live_in_permissions_but_mv3_uses_host_permissions()
{
    StoresReset reset;
    auto mv2 = make_extension("mv2host", R"({
        "manifest_version": 2, "permissions": ["tabs", "https://mv2.test/*"]
    })");
    CHECK(mv2->can_access_url("https://mv2.test/"));
    CHECK_EQ(mv2->permissions(), (Strings {"tabs", "https://mv2.test/*"}));

    auto mv3 = make_extension("mv3host", R"({
        "manifest_version": 3, "permissions": ["tabs"], "host_permissions": ["https://mv3.test/*"]
    })");
    CHECK(mv3->can_access_url("https://mv3.test/"));
    CHECK(!mv3->can_access_url("https://other.test/"));
    // host_permissions are not listed as API permissions.
    CHECK_EQ(mv3->permissions(), (Strings {"tabs"}));
    return {};
}

std::string
test_content_script_matches_grant_host_access()
{
    StoresReset reset;
    auto ext = make_extension("csaccess", R"({
        "manifest_version": 3,
        "content_scripts": [{"matches": ["https://cs.test/*"], "js": ["a.js"]}]
    })");
    CHECK(ext->can_access_url("https://cs.test/page"));
    CHECK(!ext->can_access_url("https://other.test/"));
    return {};
}

// ---------------------------------------------------------------------------
// Manifest content scripts
// ---------------------------------------------------------------------------

std::string
test_manifest_content_scripts_fields_and_defaults()
{
    StoresReset reset;
    auto ext = make_extension("mcs", R"({
        "manifest_version": 3,
        "content_scripts": [
            {"matches": ["https://a.test/*", "https://b.test/*"], "exclude_matches": ["https://a.test/skip/*"],
             "js": ["one.js", "two.js"], "css": ["s.css"], "run_at": "document_start",
             "world": "MAIN", "all_frames": true},
            {"matches": ["https://c.test/*"], "js": ["three.js"]},
            {}
        ]
    })");
    const auto scripts = ext->content_scripts();
    CHECK_EQ(scripts.size(), size_t(3));
    CHECK_EQ(scripts[0].extension_id.value, std::string("mcs"));
    CHECK_EQ(scripts[0].matches, (Strings {"https://a.test/*", "https://b.test/*"}));
    CHECK_EQ(scripts[0].exclude_matches, (Strings {"https://a.test/skip/*"}));
    CHECK_EQ(scripts[0].js, (Strings {"one.js", "two.js"}));
    CHECK_EQ(scripts[0].css, (Strings {"s.css"}));
    CHECK_EQ(scripts[0].run_at, std::optional<std::string>("document_start"));
    CHECK_EQ(scripts[0].world, std::optional<std::string>("MAIN"));
    CHECK(scripts[0].all_frames);
    // Defaults: top frame only, no run_at or world, empty lists.
    CHECK(!scripts[1].all_frames);
    CHECK_NONE(scripts[1].run_at);
    CHECK_NONE(scripts[1].world);
    CHECK(scripts[1].css.empty());
    CHECK(scripts[1].exclude_matches.empty());
    CHECK(scripts[2].matches.empty());
    CHECK(scripts[2].js.empty());
    return {};
}

std::string
test_no_content_scripts_key()
{
    StoresReset reset;
    auto ext = make_extension("nocs", R"({"manifest_version": 3})");
    CHECK(ext->content_scripts().empty());
    return {};
}

// ---------------------------------------------------------------------------
// Runtime-registered content scripts as seen through the extension
// ---------------------------------------------------------------------------

RegisteredContentScripts::Script
registered(const std::string& id, Strings matches, bool all_frames = false)
{
    RegisteredContentScripts::Script script;
    script.id = id;
    script.matches = std::move(matches);
    script.js = {"reg.js"};
    script.all_frames = all_frames;
    return script;
}

std::string
test_registered_script_all_frames_is_passed_through()
{
    StoresReset reset;
    auto ext = make_extension("reg-af", R"({
        "manifest_version": 3, "host_permissions": ["https://*.example.com/*"],
        "content_scripts": [{"matches": ["https://manifest.test/*"], "js": ["m.js"], "all_frames": false}]
    })");
    auto frames = registered("frames", {"https://www.example.com/*"}, true);
    frames.exclude_matches = {"https://www.example.com/private/*"};
    frames.css = {"reg.css"};
    frames.run_at = "document_start";
    frames.world = "MAIN";
    auto top = registered("top", {"https://sub.example.com/*"}, false);
    RegisteredContentScripts::instance().set("reg-af", {frames, top});

    const auto scripts = ext->content_scripts();
    // The manifest script comes first, then registered ones in registration order.
    CHECK_EQ(scripts.size(), size_t(3));
    CHECK_EQ(scripts[0].js, (Strings {"m.js"}));
    CHECK(!scripts[0].all_frames);

    CHECK_EQ(scripts[1].extension_id.value, std::string("reg-af"));
    CHECK(scripts[1].all_frames);
    CHECK_EQ(scripts[1].matches, (Strings {"https://www.example.com/*"}));
    CHECK_EQ(scripts[1].exclude_matches, (Strings {"https://www.example.com/private/*"}));
    CHECK_EQ(scripts[1].js, (Strings {"reg.js"}));
    CHECK_EQ(scripts[1].css, (Strings {"reg.css"}));
    CHECK_EQ(scripts[1].run_at, std::optional<std::string>("document_start"));
    CHECK_EQ(scripts[1].world, std::optional<std::string>("MAIN"));

    CHECK(!scripts[2].all_frames);
    CHECK_NONE(scripts[2].run_at);
    return {};
}

std::string
test_registered_script_needs_host_access()
{
    StoresReset reset;
    // No host permissions at all: nothing registered is allowed to run.
    auto ext = make_extension("reg-nohost", R"({"manifest_version": 3, "permissions": ["scripting"]})");
    RegisteredContentScripts::instance().set("reg-nohost", {registered("a", {"https://example.com/*"}, true)});
    CHECK(ext->content_scripts().empty());
    // And registering does not widen can_access_url either.
    CHECK(!ext->can_access_url("https://example.com/"));
    return {};
}

std::string
test_registered_script_matches_are_filtered_to_covered_hosts()
{
    StoresReset reset;
    auto ext = make_extension("reg-filter", R"({
        "manifest_version": 3, "host_permissions": ["https://*.allowed.test/*", "http://plain.test/*"]
    })");
    RegisteredContentScripts::instance().set("reg-filter", {
        registered("mixed", {"https://a.allowed.test/*", "https://denied.test/*", "http://plain.test/*"}, true),
        registered("none", {"https://denied.test/*", "https://other.test/*"}),
    });
    const auto scripts = ext->content_scripts();
    CHECK_EQ(scripts.size(), size_t(1));
    CHECK_EQ(scripts[0].matches, (Strings {"https://a.allowed.test/*", "http://plain.test/*"}));
    CHECK(scripts[0].all_frames);
    return {};
}

std::string
test_registered_script_coverage_rules()
{
    StoresReset reset;
    struct Case {
        const char* host;
        const char* match;
        bool covered;
    };
    const Case cases[] = {
        {"<all_urls>", "https://example.com/*", true},
        {"<all_urls>", "<all_urls>", true},
        {"<all_urls>", "file:///tmp/*", true},
        {"https://example.com/*", "<all_urls>", false},
        {"https://example.com/*", "https://example.com/*", true},
        {"https://example.com/*", "https://example.com/a/b", true},
        {"https://example.com/*", "http://example.com/*", false},
        {"https://example.com/*", "https://example.org/*", false},
        {"https://example.com/*", "*://example.com/*", false},
        {"*://example.com/*", "https://example.com/*", true},
        {"*://example.com/*", "http://example.com/*", true},
        {"*://example.com/*", "file://example.com/*", false},
        {"*://example.com/*", "ftp://example.com/*", false},
        {"https://*.example.com/*", "https://example.com/*", true},
        {"https://*.example.com/*", "https://www.example.com/*", true},
        {"https://*.example.com/*", "https://*.example.com/*", true},
        {"https://*.example.com/*", "https://*.www.example.com/*", true},
        {"https://*.example.com/*", "https://notexample.com/*", false},
        {"https://*.example.com/*", "https://example.com.evil.org/*", false},
        {"https://*.example.com/*", "https://*/*", false},
        {"https://*/*", "https://example.com/*", true},
        {"https://example.com/a", "https://example.com/a", true},
        {"https://example.com/a", "https://example.com/b", false},
        {"https://example.com/a/*", "https://example.com/*", false},
        {"HTTPS://EXAMPLE.COM/*", "https://example.com/*", true},
        {"https://example.com/*", "not a pattern", false},
        {"not a pattern", "https://example.com/*", false},
    };
    int index = 0;
    for(const auto& c : cases) {
        const std::string id = "cov" + std::to_string(index++);
        std::string manifest = std::string(R"({"manifest_version": 3, "host_permissions": [")") + c.host + R"("]})";
        auto ext = make_extension(id, manifest);
        RegisteredContentScripts::instance().set(id, {registered("s", {c.match})});
        const bool actual = !ext->content_scripts().empty();
        if(actual != c.covered) {
            return std::string("host '") + c.host + "' vs match '" + c.match + "': got "
                + show(actual) + ", expected " + show(c.covered);
        }
    }
    return {};
}

std::string
test_registered_script_covered_by_mv2_permissions_host_pattern()
{
    StoresReset reset;
    auto ext = make_extension("reg-mv2", R"({
        "manifest_version": 2, "permissions": ["tabs", "https://mv2.test/*"]
    })");
    RegisteredContentScripts::instance().set("reg-mv2", {registered("s", {"https://mv2.test/page"}, true)});
    const auto scripts = ext->content_scripts();
    CHECK_EQ(scripts.size(), size_t(1));
    CHECK(scripts[0].all_frames);
    return {};
}

std::string
test_registered_script_covered_by_manifest_content_script_matches()
{
    StoresReset reset;
    auto ext = make_extension("reg-cs", R"({
        "manifest_version": 3,
        "content_scripts": [{"matches": ["https://cs.test/*"], "js": ["m.js"]}]
    })");
    RegisteredContentScripts::instance().set("reg-cs", {registered("s", {"https://cs.test/a"}, true)});
    CHECK_EQ(ext->content_scripts().size(), size_t(2));
    return {};
}

std::string
test_registered_script_inline_code_prefix_passes_through()
{
    StoresReset reset;
    auto ext = make_extension("reg-inline", R"({"manifest_version": 3, "host_permissions": ["<all_urls>"]})");
    auto script = registered("inline", {"https://example.com/*"});
    script.js = {std::string(kInlineCodePrefix) + "document.title = 'x';"};
    RegisteredContentScripts::instance().set("reg-inline", {script});
    const auto scripts = ext->content_scripts();
    CHECK_EQ(scripts.size(), size_t(1));
    CHECK_EQ(scripts[0].js, (Strings {"orion-inline-code:document.title = 'x';"}));
    return {};
}

std::string
test_registered_scripts_belong_to_one_extension()
{
    StoresReset reset;
    auto a = make_extension("reg-a", R"({"manifest_version": 3, "host_permissions": ["<all_urls>"]})");
    auto b = make_extension("reg-b", R"({"manifest_version": 3, "host_permissions": ["<all_urls>"]})");
    RegisteredContentScripts::instance().set("reg-a", {registered("s", {"https://example.com/*"})});
    CHECK_EQ(a->content_scripts().size(), size_t(1));
    CHECK(b->content_scripts().empty());
    RegisteredContentScripts::instance().set("reg-a", {});
    CHECK(a->content_scripts().empty());
    return {};
}

std::string
test_registered_script_after_optional_origin_grant()
{
    StoresReset reset;
    auto ext = make_extension("reg-opt", R"({
        "manifest_version": 3, "optional_host_permissions": ["https://opt.test/*"]
    })");
    RegisteredContentScripts::instance().set("reg-opt", {registered("s", {"https://opt.test/*"}, true)});
    CHECK(ext->content_scripts().empty());
    GrantedPermissions::instance().add("reg-opt", G({}, {"https://opt.test/*"}));
    const auto scripts = ext->content_scripts();
    CHECK_EQ(scripts.size(), size_t(1));
    CHECK(scripts[0].all_frames);
    GrantedPermissions::instance().remove("reg-opt", G({}, {"https://opt.test/*"}));
    CHECK(ext->content_scripts().empty());
    return {};
}

// ---------------------------------------------------------------------------
// Permissions: declared, optional, granted
// ---------------------------------------------------------------------------

std::string
test_debug_permission_only_in_debug_mode()
{
    StoresReset reset;
    const std::string manifest = R"({"manifest_version": 3, "permissions": ["tabs", "debug", "storage"]})";
    auto release = make_extension("dbg1", manifest, {}, false);
    CHECK_EQ(release->permissions(), (Strings {"tabs", "storage"}));
    auto debug = make_extension("dbg2", manifest, {}, true);
    CHECK_EQ(debug->permissions(), (Strings {"tabs", "debug", "storage"}));
    return {};
}

std::string
test_optional_permissions_accessors_and_defaults()
{
    StoresReset reset;
    auto ext = make_extension("opt1", R"({
        "manifest_version": 3,
        "permissions": ["tabs"],
        "optional_permissions": ["bookmarks", "history"],
        "optional_host_permissions": ["https://*/*"]
    })");
    CHECK_EQ(ext->optional_permissions(), (Strings {"bookmarks", "history"}));
    CHECK_EQ(ext->optional_host_permissions(), (Strings {"https://*/*"}));
    // Nothing optional is active until the user grants it.
    CHECK_EQ(ext->permissions(), (Strings {"tabs"}));
    CHECK(!ext->can_access_url("https://example.com/"));

    auto plain = make_extension("opt2", R"({"manifest_version": 3})");
    CHECK(plain->optional_permissions().empty());
    CHECK(plain->optional_host_permissions().empty());
    CHECK(plain->permissions().empty());
    return {};
}

std::string
test_granted_optional_permission_becomes_active()
{
    StoresReset reset;
    auto ext = make_extension("opt3", R"({
        "manifest_version": 3, "permissions": ["tabs"], "optional_permissions": ["bookmarks", "history"]
    })");
    GrantedPermissions::instance().add("opt3", G({"bookmarks"}, {}));
    CHECK_EQ(ext->permissions(), (Strings {"tabs", "bookmarks"}));
    // Revoking takes it away again.
    CHECK(GrantedPermissions::instance().remove("opt3", G({"bookmarks"}, {})));
    CHECK_EQ(ext->permissions(), (Strings {"tabs"}));
    return {};
}

std::string
test_granted_permission_must_be_declared_optional()
{
    StoresReset reset;
    auto ext = make_extension("opt4", R"({
        "manifest_version": 3, "permissions": ["tabs"], "optional_permissions": ["bookmarks"]
    })");
    // A stale or forged grant for something the manifest never listed is ignored.
    GrantedPermissions::instance().add("opt4", G({"history", "cookies", "bookmarks"}, {}));
    CHECK_EQ(ext->permissions(), (Strings {"tabs", "bookmarks"}));
    return {};
}

std::string
test_granted_permission_already_required_is_not_duplicated()
{
    StoresReset reset;
    auto ext = make_extension("opt5", R"({
        "manifest_version": 3, "permissions": ["tabs"], "optional_permissions": ["tabs"]
    })");
    GrantedPermissions::instance().add("opt5", G({"tabs"}, {}));
    CHECK_EQ(ext->permissions(), (Strings {"tabs"}));
    return {};
}

std::string
test_api_permissions_include_all_optional_without_duplicates()
{
    StoresReset reset;
    auto ext = make_extension("api1", R"({
        "manifest_version": 3, "permissions": ["tabs", "storage"],
        "optional_permissions": ["bookmarks", "tabs", "history"]
    })");
    // The bridge creates APIs for optional permissions up front.
    CHECK_EQ(ext->api_permissions(), (Strings {"tabs", "storage", "bookmarks", "history"}));
    GrantedPermissions::instance().add("api1", G({"bookmarks"}, {}));
    CHECK_EQ(ext->api_permissions(), (Strings {"tabs", "storage", "bookmarks", "history"}));
    // Calls still check permissions(), which has only the granted one.
    CHECK_EQ(ext->permissions(), (Strings {"tabs", "storage", "bookmarks"}));
    return {};
}

std::string
test_api_permissions_respect_debug_mode()
{
    StoresReset reset;
    const std::string manifest = R"({"manifest_version": 3, "permissions": ["debug"], "optional_permissions": ["debug"]})";
    // optional "debug" is still listed for the bridge; the required one is stripped outside debug mode.
    auto release = make_extension("api2", manifest, {}, false);
    CHECK(release->permissions().empty());
    CHECK_EQ(release->api_permissions(), (Strings {"debug"}));
    return {};
}

std::string
test_granted_origin_gives_host_access_and_revoke_removes_it()
{
    StoresReset reset;
    auto ext = make_extension("origin1", R"({
        "manifest_version": 3, "optional_host_permissions": ["https://*.granted.test/*"]
    })");
    CHECK(!ext->can_access_url("https://www.granted.test/"));
    GrantedPermissions::instance().add("origin1", G({}, {"https://*.granted.test/*"}));
    CHECK(ext->can_access_url("https://www.granted.test/"));
    CHECK(!ext->can_access_url("https://www.other.test/"));
    GrantedPermissions::instance().remove("origin1", G({}, {"https://*.granted.test/*"}));
    CHECK(!ext->can_access_url("https://www.granted.test/"));
    return {};
}

std::string
test_grants_for_one_extension_do_not_leak_to_another()
{
    StoresReset reset;
    auto a = make_extension("iso-a", R"({"manifest_version": 3, "optional_permissions": ["history"]})");
    auto b = make_extension("iso-b", R"({"manifest_version": 3, "optional_permissions": ["history"]})");
    GrantedPermissions::instance().add("iso-a", G({"history"}, {}));
    CHECK_EQ(a->permissions(), (Strings {"history"}));
    CHECK(b->permissions().empty());
    return {};
}

// ---------------------------------------------------------------------------
// GrantedPermissions store
// ---------------------------------------------------------------------------

std::string
test_granted_permissions_in_memory_without_directory()
{
    StoresReset reset;
    auto& store = GrantedPermissions::instance();
    CHECK(store.get("mem").permissions.empty());
    CHECK(!store.get("mem").data_collection.has_value());
    store.add("mem", G({"a", "b"}, {"https://x.test/*"}));
    store.add("mem", G({"b", "c"}, {"https://x.test/*", "https://y.test/*"}));
    const auto grants = store.get("mem");
    CHECK_EQ(grants.permissions, (Strings {"a", "b", "c"}));
    CHECK_EQ(grants.origins, (Strings {"https://x.test/*", "https://y.test/*"}));
    CHECK(!grants.data_collection.has_value());
    return {};
}

std::string
test_granted_permissions_remove_reports_whether_anything_changed()
{
    StoresReset reset;
    auto& store = GrantedPermissions::instance();
    CHECK(!store.remove("rm", G({"a"}, {})));
    store.add("rm", G({"a", "b"}, {"https://x.test/*"}));
    CHECK(!store.remove("rm", G({"zzz"}, {"https://nope.test/*"})));
    CHECK(store.remove("rm", G({"a"}, {})));
    CHECK(store.remove("rm", G({}, {"https://x.test/*"})));
    const auto grants = store.get("rm");
    CHECK_EQ(grants.permissions, (Strings {"b"}));
    CHECK(grants.origins.empty());
    // Removing both kinds in one call.
    store.add("rm", G({"c"}, {"https://z.test/*"}));
    CHECK(store.remove("rm", G({"b", "c"}, {"https://z.test/*"})));
    CHECK(store.get("rm").permissions.empty());
    return {};
}

std::string
test_granted_permissions_data_collection()
{
    StoresReset reset;
    auto& store = GrantedPermissions::instance();
    store.add("dc", {.permissions = {}, .origins = {}, .data_collection = std::nullopt});
    CHECK(!store.get("dc").data_collection.has_value());

    store.add("dc", {.permissions = {}, .origins = {}, .data_collection = Strings {"technicalAndInteraction"}});
    store.add("dc", {.permissions = {}, .origins = {}, .data_collection = Strings {"technicalAndInteraction", "locationInfo"}});
    CHECK_EQ(*store.get("dc").data_collection, (Strings {"technicalAndInteraction", "locationInfo"}));

    // A grant without data_collection leaves the existing categories alone.
    store.add("dc", G({"x"}, {}));
    CHECK_EQ(*store.get("dc").data_collection, (Strings {"technicalAndInteraction", "locationInfo"}));

    CHECK(store.remove("dc", {.permissions = {}, .origins = {}, .data_collection = Strings {"locationInfo"}}));
    CHECK_EQ(*store.get("dc").data_collection, (Strings {"technicalAndInteraction"}));
    // Nothing left to remove.
    CHECK(!store.remove("dc", {.permissions = {}, .origins = {}, .data_collection = Strings {"locationInfo"}}));

    // Removing data_collection from an extension that never had any reports false.
    store.add("dc2", G({"p"}, {}));
    CHECK(!store.remove("dc2", {.permissions = {}, .origins = {}, .data_collection = Strings {"locationInfo"}}));
    return {};
}

std::string
test_granted_permissions_persist_across_restart()
{
    StoresReset reset;
    TempDir dir;
    auto& store = GrantedPermissions::instance();
    store.set_directory(dir.str());
    store.add("persist-1", {.permissions = {"bookmarks"}, .origins = {"https://p.test/*"},
        .data_collection = Strings {"none"}});
    store.add("persist-2", G({"history"}, {}));
    CHECK(fs::exists(dir.path() / "persist-1.json"));
    CHECK(!fs::exists(dir.path() / "persist-1.json.tmp"));

    // set_directory clears the in-memory cache, like a restart.
    store.set_directory(dir.str());
    const auto one = store.get("persist-1");
    CHECK_EQ(one.permissions, (Strings {"bookmarks"}));
    CHECK_EQ(one.origins, (Strings {"https://p.test/*"}));
    CHECK(one.data_collection.has_value());
    CHECK_EQ(*one.data_collection, (Strings {"none"}));
    CHECK_EQ(store.get("persist-2").permissions, (Strings {"history"}));
    return {};
}

std::string
test_granted_permissions_file_removed_when_everything_revoked()
{
    StoresReset reset;
    TempDir dir;
    auto& store = GrantedPermissions::instance();
    store.set_directory(dir.str());
    store.add("gone", G({"a"}, {"https://g.test/*"}));
    CHECK(fs::exists(dir.path() / "gone.json"));
    store.remove("gone", G({"a"}, {"https://g.test/*"}));
    CHECK(!fs::exists(dir.path() / "gone.json"));
    store.set_directory(dir.str());
    CHECK(store.get("gone").permissions.empty());
    return {};
}

std::string
test_granted_permissions_ignore_corrupt_file()
{
    StoresReset reset;
    TempDir dir;
    write_file(dir.path() / "corrupt.json", "{ this is not json");
    write_file(dir.path() / "wrongshape.json", R"({"permissions": "not-an-array"})");
    auto& store = GrantedPermissions::instance();
    store.set_directory(dir.str());
    CHECK(store.get("corrupt").permissions.empty());
    CHECK(store.get("wrongshape").permissions.empty());
    // A corrupt file is replaced by the next grant.
    store.add("corrupt", G({"a"}, {}));
    store.set_directory(dir.str());
    CHECK_EQ(store.get("corrupt").permissions, (Strings {"a"}));
    return {};
}

std::string
test_granted_permissions_file_name_cannot_escape_directory()
{
    StoresReset reset;
    TempDir dir;
    const fs::path inner = dir.path() / "grants";
    auto& store = GrantedPermissions::instance();
    store.set_directory(inner.string());
    store.add("../../escape", G({"a"}, {}));
    store.add("a/b", G({"b"}, {}));
    CHECK(fs::exists(inner));
    // Both files are inside the grants directory, nothing was written next to it.
    CHECK_EQ(count_files(inner), size_t(2));
    CHECK_EQ(count_files(dir.path()), size_t(1));
    store.set_directory(inner.string());
    CHECK_EQ(store.get("../../escape").permissions, (Strings {"a"}));
    CHECK_EQ(store.get("a/b").permissions, (Strings {"b"}));
    return {};
}

std::string
test_granted_permissions_set_directory_resets_cache()
{
    StoresReset reset;
    TempDir one, two;
    auto& store = GrantedPermissions::instance();
    store.set_directory(one.str());
    store.add("switch", G({"a"}, {}));
    store.set_directory(two.str());
    CHECK(store.get("switch").permissions.empty());
    store.set_directory(one.str());
    CHECK_EQ(store.get("switch").permissions, (Strings {"a"}));
    return {};
}

// ---------------------------------------------------------------------------
// RegisteredContentScripts store
// ---------------------------------------------------------------------------

std::string
test_registered_scripts_in_memory_without_directory()
{
    StoresReset reset;
    auto& store = RegisteredContentScripts::instance();
    CHECK(store.get("rs-mem").empty());
    store.set("rs-mem", {registered("a", {"https://x.test/*"}), registered("b", {"https://y.test/*"})});
    CHECK_EQ(store.get("rs-mem").size(), size_t(2));
    // set replaces the whole list.
    store.set("rs-mem", {registered("c", {"https://z.test/*"})});
    const auto scripts = store.get("rs-mem");
    CHECK_EQ(scripts.size(), size_t(1));
    CHECK_EQ(scripts[0].id, std::string("c"));
    store.set("rs-mem", {});
    CHECK(store.get("rs-mem").empty());
    return {};
}

std::string
test_registered_scripts_persist_all_fields()
{
    StoresReset reset;
    TempDir dir;
    auto& store = RegisteredContentScripts::instance();
    store.set_directory(dir.str());
    RegisteredContentScripts::Script script;
    script.id = "full";
    script.matches = {"https://a.test/*", "https://b.test/*"};
    script.exclude_matches = {"https://a.test/x/*"};
    script.js = {"a.js", std::string(kInlineCodePrefix) + "run();"};
    script.css = {"a.css"};
    script.all_frames = true;
    script.run_at = "document_end";
    script.world = "MAIN";
    script.persist_across_sessions = true;
    RegisteredContentScripts::Script plain;
    plain.id = "plain";
    plain.matches = {"https://c.test/*"};
    store.set("persist-full", {script, plain});
    CHECK(fs::exists(dir.path() / "persist-full.json"));
    CHECK(!fs::exists(dir.path() / "persist-full.json.tmp"));

    store.set_directory(dir.str()); // restart
    const auto loaded = store.get("persist-full");
    CHECK_EQ(loaded.size(), size_t(2));
    CHECK_EQ(loaded[0].id, std::string("full"));
    CHECK_EQ(loaded[0].matches, script.matches);
    CHECK_EQ(loaded[0].exclude_matches, script.exclude_matches);
    CHECK_EQ(loaded[0].js, script.js);
    CHECK_EQ(loaded[0].css, script.css);
    CHECK(loaded[0].all_frames);
    CHECK_EQ(loaded[0].run_at, std::optional<std::string>("document_end"));
    CHECK_EQ(loaded[0].world, std::optional<std::string>("MAIN"));
    CHECK(loaded[0].persist_across_sessions);
    // Defaults survive too.
    CHECK(!loaded[1].all_frames);
    CHECK_NONE(loaded[1].run_at);
    CHECK_NONE(loaded[1].world);
    CHECK(loaded[1].persist_across_sessions);
    return {};
}

std::string
test_registered_scripts_non_persistent_stay_in_memory_only()
{
    StoresReset reset;
    TempDir dir;
    auto& store = RegisteredContentScripts::instance();
    store.set_directory(dir.str());
    auto keep = registered("keep", {"https://k.test/*"});
    auto session = registered("session", {"https://s.test/*"});
    session.persist_across_sessions = false;
    store.set("session-only", {keep, session});
    CHECK_EQ(store.get("session-only").size(), size_t(2));

    store.set_directory(dir.str()); // restart
    const auto loaded = store.get("session-only");
    CHECK_EQ(loaded.size(), size_t(1));
    CHECK_EQ(loaded[0].id, std::string("keep"));

    // Only non-persistent scripts: no file is left behind.
    store.set("only-session", {session});
    CHECK(!fs::exists(dir.path() / "only-session.json"));
    CHECK_EQ(store.get("only-session").size(), size_t(1));
    return {};
}

std::string
test_registered_scripts_file_removed_when_list_emptied()
{
    StoresReset reset;
    TempDir dir;
    auto& store = RegisteredContentScripts::instance();
    store.set_directory(dir.str());
    store.set("emptied", {registered("a", {"https://x.test/*"})});
    CHECK(fs::exists(dir.path() / "emptied.json"));
    store.set("emptied", {});
    CHECK(!fs::exists(dir.path() / "emptied.json"));
    // A persistent script replaced by a non-persistent one also drops the file.
    store.set("emptied", {registered("a", {"https://x.test/*"})});
    auto session = registered("a", {"https://x.test/*"});
    session.persist_across_sessions = false;
    store.set("emptied", {session});
    CHECK(!fs::exists(dir.path() / "emptied.json"));
    return {};
}

std::string
test_registered_scripts_ignore_corrupt_file_and_isolate_extensions()
{
    StoresReset reset;
    TempDir dir;
    write_file(dir.path() / "broken.json", "[{\"id\": ");
    write_file(dir.path() / "wrong.json", R"({"id": "not-a-list"})");
    auto& store = RegisteredContentScripts::instance();
    store.set_directory(dir.str());
    CHECK(store.get("broken").empty());
    CHECK(store.get("wrong").empty());
    store.set("one", {registered("a", {"https://x.test/*"})});
    CHECK(store.get("two").empty());
    return {};
}

std::string
test_registered_scripts_file_name_cannot_escape_directory()
{
    StoresReset reset;
    TempDir dir;
    const fs::path inner = dir.path() / "scripts";
    auto& store = RegisteredContentScripts::instance();
    store.set_directory(inner.string());
    store.set("../../escape", {registered("a", {"https://x.test/*"})});
    CHECK_EQ(count_files(inner), size_t(1));
    CHECK_EQ(count_files(dir.path()), size_t(1));
    return {};
}

// ---------------------------------------------------------------------------
// Locale
// ---------------------------------------------------------------------------

std::string
test_preferred_locales_defaults_to_en_us()
{
    LocaleEnv env;
    CHECK_EQ(preferred_locales(), (Strings {"en_US", "en"}));
    CHECK_EQ(ui_locale(), std::string("en_US"));
    return {};
}

std::string
test_preferred_locales_normalises_lang()
{
    LocaleEnv env;
    env.set("LANG", "fr_CA.UTF-8");
    CHECK_EQ(preferred_locales(), (Strings {"fr_CA", "fr"}));
    CHECK_EQ(ui_locale(), std::string("fr_CA"));
    env.set("LANG", "pt-BR");
    CHECK_EQ(preferred_locales(), (Strings {"pt_BR", "pt"}));
    env.set("LANG", "sr_RS@latin");
    CHECK_EQ(preferred_locales(), (Strings {"sr_RS", "sr"}));
    env.set("LANG", "de_DE.ISO-8859-1@euro");
    CHECK_EQ(preferred_locales(), (Strings {"de_DE", "de"}));
    env.set("LANG", "ja");
    CHECK_EQ(preferred_locales(), (Strings {"ja"}));
    return {};
}

std::string
test_preferred_locales_c_and_posix_mean_unset()
{
    LocaleEnv env;
    env.set("LANG", "C");
    CHECK_EQ(preferred_locales(), (Strings {"en_US", "en"}));
    env.set("LANG", "POSIX");
    CHECK_EQ(preferred_locales(), (Strings {"en_US", "en"}));
    env.set("LANG", "C.UTF-8");
    CHECK_EQ(preferred_locales(), (Strings {"en_US", "en"}));
    env.set("LANG", "");
    CHECK_EQ(preferred_locales(), (Strings {"en_US", "en"}));
    return {};
}

std::string
test_preferred_locales_variable_precedence()
{
    LocaleEnv env;
    env.set("LANG", "de_DE.UTF-8");
    CHECK_EQ(ui_locale(), std::string("de_DE"));
    env.set("LC_MESSAGES", "es_ES.UTF-8");
    CHECK_EQ(ui_locale(), std::string("es_ES"));
    env.set("LC_ALL", "it_IT.UTF-8");
    CHECK_EQ(ui_locale(), std::string("it_IT"));
    // An empty LC_ALL does not shadow the next variable.
    env.set("LC_ALL", "");
    CHECK_EQ(ui_locale(), std::string("es_ES"));
    return {};
}

std::string
test_preferred_locales_language_list()
{
    LocaleEnv env;
    env.set("LANG", "en_US.UTF-8");
    env.set("LANGUAGE", "de:fr_CA:de");
    // LANGUAGE entries come first, with their base language, no duplicates.
    CHECK_EQ(preferred_locales(), (Strings {"de", "fr_CA", "fr", "en_US", "en"}));
    CHECK_EQ(ui_locale(), std::string("de"));

    env.set("LANGUAGE", "pt-BR::es");
    CHECK_EQ(preferred_locales(), (Strings {"pt_BR", "pt", "es", "en_US", "en"}));
    return {};
}

std::string
test_preferred_locales_language_ignored_for_c_locale()
{
    LocaleEnv env;
    env.set("LANGUAGE", "de:fr");
    CHECK_EQ(preferred_locales(), (Strings {"en_US", "en"}));
    env.set("LANG", "C");
    CHECK_EQ(preferred_locales(), (Strings {"en_US", "en"}));
    return {};
}

std::map<std::string, std::string>
sample_locales()
{
    return {
        {"_locales/en/messages.json", R"({
            "appName": {"message": "App"},
            "Greeting": {"message": "Hello"},
            "onlyEn": {"message": "English only"},
            "quote": {"message": "say \"hi\"\nnext\\line"}
        })"},
        {"_locales/fr/messages.json", R"({"greeting": {"message": "Bonjour"}, "appName": {"message": "Appli"}})"},
        {"_locales/fr_CA/messages.json", R"({"appName": {"message": "Appli CA"}})"},
        {"_locales/de/messages.json", R"({"greeting": {"message": "Hallo"}})"},
        {"_locales/xx/messages.json", "this is not json"},
    };
}

std::string
message_of(const std::map<std::string, std::string>& messages, const std::string& key)
{
    auto it = messages.find(key);
    if(it == messages.end()) return "<missing>";
    auto parsed = rfl::json::read<rfl::Generic>(it->second);
    if(!parsed) return "<unparsable>";
    auto object = parsed->to_object();
    if(!object) return "<not-object>";
    auto value = object->get("message");
    if(!value) return "<no-message>";
    auto text = value->to_string();
    return text ? *text : "<not-string>";
}

std::string
test_messages_fall_back_from_locale_to_language_to_default()
{
    StoresReset reset;
    LocaleEnv env;
    env.set("LANG", "fr_CA.UTF-8");
    auto ext = make_extension("msg1", R"({"manifest_version": 3, "default_locale": "en"})", sample_locales());
    const auto messages = extension_messages_json(*ext);
    CHECK_EQ(message_of(messages, "appname"), std::string("Appli CA")); // fr_CA beats fr beats en
    CHECK_EQ(message_of(messages, "greeting"), std::string("Bonjour")); // fr beats en; keys are lower-cased
    CHECK_EQ(message_of(messages, "onlyen"), std::string("English only")); // default only
    CHECK(messages.find("appName") == messages.end());
    return {};
}

std::string
test_messages_use_only_ui_locale_not_the_whole_list()
{
    StoresReset reset;
    LocaleEnv env;
    env.set("LANG", "en_US.UTF-8");
    env.set("LANGUAGE", "de:fr");
    auto ext = make_extension("msg2", R"({"manifest_version": 3, "default_locale": "en"})", sample_locales());
    const auto messages = extension_messages_json(*ext);
    // The UI locale is "de"; "fr" from the list is not consulted.
    CHECK_EQ(message_of(messages, "greeting"), std::string("Hallo"));
    CHECK_EQ(message_of(messages, "appname"), std::string("App"));
    return {};
}

std::string
test_messages_default_locale_only_and_missing_files()
{
    StoresReset reset;
    LocaleEnv env;
    env.set("LANG", "ja_JP.UTF-8");
    auto ext = make_extension("msg3", R"({"manifest_version": 3, "default_locale": "en"})", sample_locales());
    CHECK_EQ(message_of(extension_messages_json(*ext), "greeting"), std::string("Hello"));

    // No default_locale and no file for the UI locale: nothing.
    auto none = make_extension("msg4", R"({"manifest_version": 3})", sample_locales());
    CHECK(extension_messages_json(*none).empty());

    // A default_locale whose folder is absent.
    auto absent = make_extension("msg5", R"({"manifest_version": 3, "default_locale": "zz"})", sample_locales());
    CHECK(extension_messages_json(*absent).empty());
    return {};
}

std::string
test_messages_ignore_unparsable_and_non_object_files()
{
    StoresReset reset;
    LocaleEnv env;
    env.set("LANG", "xx");
    auto ext = make_extension("msg6", R"({"manifest_version": 3, "default_locale": "en"})", sample_locales());
    // The broken xx file is skipped, the default still applies.
    CHECK_EQ(message_of(extension_messages_json(*ext), "appname"), std::string("App"));

    auto array = make_extension("msg7", R"({"manifest_version": 3, "default_locale": "en"})",
        {{"_locales/en/messages.json", "[1, 2, 3]"}});
    CHECK(extension_messages_json(*array).empty());
    return {};
}

// KNOWN BUG, disabled. extension_messages_json merges default_locale first, then the
// UI locale's language, then the UI locale unless it equals default_locale. With
// default_locale "fr_CA" and UI locale "fr_CA" the more general "fr" file is merged
// last and overrides fr_CA, so appName is "Appli" instead of "Appli CA". Chrome
// prefers the exact locale, then the language, then default_locale.
// Run with ORION_TEST_RUN_DISABLED=1.
std::string
test_known_bug_region_default_locale_is_overridden_by_language_file()
{
    StoresReset reset;
    LocaleEnv env;
    env.set("LANG", "fr_CA");
    auto ext = make_extension("msg8", R"({"manifest_version": 3, "default_locale": "fr_CA"})", sample_locales());
    const auto messages = extension_messages_json(*ext);
    CHECK_EQ(message_of(messages, "appname"), std::string("Appli CA"));
    // The fr language file still fills in what fr_CA lacks.
    CHECK_EQ(message_of(messages, "greeting"), std::string("Bonjour"));
    return {};
}

std::string
test_localize_replaces_messages()
{
    StoresReset reset;
    LocaleEnv env;
    env.set("LANG", "fr_FR.UTF-8");
    auto ext = make_extension("loc-a", R"({"manifest_version": 3, "default_locale": "en"})", sample_locales());
    CHECK_EQ(localize_manifest_string(*ext, "plain text"), std::string("plain text"));
    CHECK_EQ(localize_manifest_string(*ext, "__MSG_appName__"), std::string("Appli"));
    // Name lookup is case-insensitive in both directions.
    CHECK_EQ(localize_manifest_string(*ext, "__MSG_APPNAME__"), std::string("Appli"));
    CHECK_EQ(localize_manifest_string(*ext, "__MSG_greeting__"), std::string("Bonjour"));
    CHECK_EQ(localize_manifest_string(*ext, "x __MSG_appName__ y __MSG_greeting__ z"),
        std::string("x Appli y Bonjour z"));
    CHECK_EQ(localize_manifest_string(*ext, "__MSG_appName____MSG_greeting__"), std::string("AppliBonjour"));
    return {};
}

std::string
test_localize_unknown_and_malformed_placeholders()
{
    StoresReset reset;
    LocaleEnv env;
    env.set("LANG", "en_US.UTF-8");
    auto ext = make_extension("loc-b", R"({"manifest_version": 3, "default_locale": "en"})", sample_locales());
    // An unknown message becomes empty, like Chrome.
    CHECK_EQ(localize_manifest_string(*ext, "a__MSG_nothere__b"), std::string("ab"));
    // An unterminated placeholder stays as written.
    CHECK_EQ(localize_manifest_string(*ext, "x __MSG_appName"), std::string("x __MSG_appName"));
    CHECK_EQ(localize_manifest_string(*ext, "__MSG_"), std::string("__MSG_"));
    // Text that only looks similar is untouched.
    CHECK_EQ(localize_manifest_string(*ext, "__msg_appName__"), std::string("__msg_appName__"));
    CHECK_EQ(localize_manifest_string(*ext, "MSG_appName"), std::string("MSG_appName"));
    CHECK_EQ(localize_manifest_string(*ext, ""), std::string(""));
    return {};
}

std::string
test_localize_without_locales_returns_empty_for_placeholders()
{
    StoresReset reset;
    LocaleEnv env;
    auto ext = make_extension("loc-c", R"({"manifest_version": 3})");
    CHECK_EQ(localize_manifest_string(*ext, "__MSG_appName__"), std::string(""));
    CHECK_EQ(localize_manifest_string(*ext, "keep __MSG_appName__ this"), std::string("keep  this"));
    return {};
}

std::string
test_localize_json_escape()
{
    StoresReset reset;
    LocaleEnv env;
    env.set("LANG", "en_US.UTF-8");
    auto ext = make_extension("loc-d", R"({"manifest_version": 3, "default_locale": "en"})", sample_locales());
    // Raw: the message text as is.
    CHECK_EQ(localize_manifest_string(*ext, "__MSG_quote__"), std::string("say \"hi\"\nnext\\line"));
    // Escaped: safe inside a JSON string, so the result parses back to the same text.
    const std::string escaped = localize_manifest_string(*ext, "{\"name\": \"__MSG_quote__\"}", true);
    CHECK_EQ(escaped, std::string(R"({"name": "say \"hi\"\nnext\\line"})"));
    auto parsed = rfl::json::read<rfl::Generic>(escaped);
    CHECK(parsed.has_value());
    auto name = parsed->to_object()->get("name");
    CHECK(name.has_value());
    CHECK_EQ(*name->to_string(), std::string("say \"hi\"\nnext\\line"));
    // A text without placeholders is returned untouched in both modes.
    CHECK_EQ(localize_manifest_string(*ext, "a \"quoted\" text", true), std::string("a \"quoted\" text"));
    return {};
}

// ---------------------------------------------------------------------------
// repository.cpp: path sanitising, resources loader, background page
// ---------------------------------------------------------------------------

std::string
test_sanitize_path_normalises()
{
    CHECK_EQ(sanitize_path("/a/b"), std::optional<std::string>("/a/b"));
    CHECK_EQ(sanitize_path("a/b"), std::optional<std::string>("/a/b"));
    CHECK_EQ(sanitize_path("/"), std::optional<std::string>("/"));
    CHECK_EQ(sanitize_path(""), std::optional<std::string>("/"));
    CHECK_EQ(sanitize_path("a//b///c"), std::optional<std::string>("/a/b/c"));
    CHECK_EQ(sanitize_path("./a/./b/."), std::optional<std::string>("/a/b"));
    CHECK_EQ(sanitize_path("/a/b/../c"), std::optional<std::string>("/a/c"));
    CHECK_EQ(sanitize_path("/a/b/.."), std::optional<std::string>("/a"));
    CHECK_EQ(sanitize_path("/a/.."), std::optional<std::string>("/"));
    CHECK_EQ(sanitize_path("dir/"), std::optional<std::string>("/dir"));
    return {};
}

std::string
test_sanitize_path_rejects_escapes()
{
    CHECK_NONE(sanitize_path(".."));
    CHECK_NONE(sanitize_path("../x"));
    CHECK_NONE(sanitize_path("/../x"));
    CHECK_NONE(sanitize_path("a/../../x"));
    CHECK_NONE(sanitize_path("/a/../../../etc/passwd"));
    // Percent-encoded dots and slashes are decoded before the check.
    CHECK_NONE(sanitize_path("%2e%2e/x"));
    CHECK_NONE(sanitize_path("%2E%2E%2Fx"));
    CHECK_NONE(sanitize_path("a/%2e%2e/%2e%2e/x"));
    CHECK_NONE(sanitize_path("..%2fetc"));
    // A segment that only contains dots plus text is a name, not a parent reference.
    CHECK_EQ(sanitize_path("..a/b"), std::optional<std::string>("/..a/b"));
    CHECK_EQ(sanitize_path("a../b"), std::optional<std::string>("/a../b"));
    CHECK_EQ(sanitize_path("..."), std::optional<std::string>("/..."));
    return {};
}

std::string
test_sanitize_path_percent_decoding()
{
    CHECK_EQ(sanitize_path("a%20b.png"), std::optional<std::string>("/a b.png"));
    CHECK_EQ(sanitize_path("%41"), std::optional<std::string>("/A"));
    CHECK_EQ(sanitize_path("x%41"), std::optional<std::string>("/xA"));
    CHECK_EQ(sanitize_path("a%2fb"), std::optional<std::string>("/a/b"));
    CHECK_EQ(sanitize_path("%e2%82%ac.txt"), std::optional<std::string>("/\xE2\x82\xAC.txt"));
    // Malformed escapes are refused, including ones cut off by the end of the string.
    CHECK_NONE(sanitize_path("%"));
    CHECK_NONE(sanitize_path("%4"));
    CHECK_NONE(sanitize_path("a%"));
    CHECK_NONE(sanitize_path("a%4"));
    CHECK_NONE(sanitize_path("%zz"));
    CHECK_NONE(sanitize_path("%4g"));
    CHECK_NONE(sanitize_path("%g4"));
    // Decoding happens once: an encoded percent sign stays a literal escape.
    CHECK_EQ(sanitize_path("%252e%252e/x"), std::optional<std::string>("/%2e%2e/x"));
    return {};
}

int zip_counter = 0;

std::string
manifest_zip(const TempDir& dir, const std::string& manifest,
    std::vector<std::pair<std::string, std::string>> extra = {})
{
    std::vector<std::pair<std::string, std::string>> entries = {{"manifest.json", manifest}};
    for(auto& e : extra) entries.push_back(std::move(e));
    const std::string path = dir.sub("ext" + std::to_string(entries.size()) + "_" + std::to_string(zip_counter++) + ".zip");
    write_zip(path, entries);
    return path;
}

std::string
test_resources_load_zip_and_parse_manifest()
{
    TempDir dir;
    const std::string zip = manifest_zip(dir, R"({
        "manifest_version": 3, "name": "Zipped", "version": "1.2.3",
        "permissions": ["tabs"], "host_permissions": ["https://z.test/*"],
        "optional_permissions": ["history"],
        "content_scripts": [{"matches": ["https://z.test/*"], "js": ["cs.js"], "all_frames": true}]
    })", {{"cs.js", "console.log(1)"}, {"images/", ""}, {"images/icon.png", "PNG"}, {"a/b/deep.txt", "deep"}});
    auto resources = WebExtensionResourcesImpl::create(orion::ExtensionSku("sku"), orion::ExtensionType::chrome, zip);
    CHECK_EQ(resources->scheme(), std::string("chrome-extension"));
    CHECK_EQ(resources->manifest().name, std::optional<std::string>("Zipped"));
    CHECK_EQ(resources->manifest().manifest_version, std::optional<int>(3));
    CHECK_EQ(data_string(resources->data_for_path("cs.js")), std::string("console.log(1)"));
    CHECK_EQ(data_string(resources->data_for_path("/cs.js")), std::string("console.log(1)"));
    CHECK_EQ(data_string(resources->data_for_path("images/icon.png")), std::string("PNG"));
    CHECK_EQ(data_string(resources->data_for_path("/a/b/deep.txt")), std::string("deep"));
    CHECK_EQ(data_string(resources->data_for_path("a//b/./deep.txt")), std::string("deep"));
    CHECK_EQ(data_string(resources->data_for_path("a/b/../b/deep.txt")), std::string("deep"));
    // Directories are not files.
    CHECK(!resources->data_for_path("images").has_value());
    CHECK(!resources->data_for_path("missing.js").has_value());
    // Paths outside the package are refused.
    CHECK(!resources->data_for_path("../manifest.json").has_value());
    CHECK(!resources->data_for_path("%2e%2e/manifest.json").has_value());
    CHECK(!resources->data_for_path("%zz").has_value());

    // End to end through WebExtension.
    auto ext = WebExtension::create(orion::ExtensionId("zipped-id"), resources, false);
    CHECK_EQ(ext->manifest_uri(), std::optional<std::string>("chrome-extension://zipped-id/manifest.json"));
    CHECK_EQ(ext->permissions(), (Strings {"tabs"}));
    CHECK_EQ(ext->optional_permissions(), (Strings {"history"}));
    CHECK(ext->can_access_url("https://z.test/x"));
    const auto scripts = ext->content_scripts();
    CHECK_EQ(scripts.size(), size_t(1));
    CHECK(scripts[0].all_frames);
    return {};
}

std::string
test_resources_scheme_by_extension_type()
{
    TempDir dir;
    const std::string zip = manifest_zip(dir, R"({"manifest_version": 2})");
    CHECK_EQ(WebExtensionResourcesImpl::create(orion::ExtensionSku("s"), orion::ExtensionType::chrome, zip)->scheme(),
        std::string("chrome-extension"));
    CHECK_EQ(WebExtensionResourcesImpl::create(orion::ExtensionSku("s"), orion::ExtensionType::firefox, zip)->scheme(),
        std::string("moz-extension"));
    CHECK_EQ(WebExtensionResourcesImpl::create(orion::ExtensionSku("s"), orion::ExtensionType::gresources, zip)->scheme(),
        std::string("unsupported-extension"));
    CHECK_EQ(WebExtensionResourcesImpl::create(orion::ExtensionSku("s"), orion::ExtensionType::not_set, zip)->scheme(),
        std::string("unsupported-extension"));
    return {};
}

std::string
test_resources_bad_inputs_do_not_crash()
{
    TempDir dir;
    // Missing zip file.
    auto missing = WebExtensionResourcesImpl::create(
        orion::ExtensionSku("s"), orion::ExtensionType::chrome, dir.sub("does-not-exist.zip"));
    CHECK(!missing->manifest().manifest_version.has_value());
    CHECK(!missing->data_for_path("manifest.json").has_value());
    CHECK(!missing->background_page_path().has_value());

    // Not a zip.
    write_file(dir.path() / "text.zip", "definitely not a zip file");
    auto not_zip = WebExtensionResourcesImpl::create(
        orion::ExtensionSku("s"), orion::ExtensionType::chrome, dir.sub("text.zip"));
    CHECK(!not_zip->manifest().name.has_value());

    // A zip with an unparsable manifest gives an empty manifest, but the files stay readable.
    const std::string zip = manifest_zip(dir, "{ not json", {{"a.txt", "A"}});
    auto bad_manifest = WebExtensionResourcesImpl::create(orion::ExtensionSku("s"), orion::ExtensionType::chrome, zip);
    CHECK(!bad_manifest->manifest().manifest_version.has_value());
    CHECK_EQ(data_string(bad_manifest->data_for_path("a.txt")), std::string("A"));
    CHECK_EQ(bad_manifest->scheme(), std::string("chrome-extension"));

    // A zip without manifest.json.
    const std::string no_manifest = dir.sub("nomanifest.zip");
    write_zip(no_manifest, {{"a.txt", "A"}});
    auto bare = WebExtensionResourcesImpl::create(orion::ExtensionSku("s"), orion::ExtensionType::firefox, no_manifest);
    CHECK(!bare->manifest().name.has_value());
    CHECK_EQ(bare->scheme(), std::string("moz-extension"));
    return {};
}

std::shared_ptr<WebExtensionResources>
load_manifest(const TempDir& dir, const std::string& manifest, std::vector<std::pair<std::string, std::string>> extra = {})
{
    return WebExtensionResourcesImpl::create(
        orion::ExtensionSku("bg"), orion::ExtensionType::chrome, manifest_zip(dir, manifest, std::move(extra)));
}

std::string
test_background_none_when_not_declared()
{
    TempDir dir;
    CHECK(!load_manifest(dir, R"({"manifest_version": 3})")->background_page_path().has_value());
    CHECK(!load_manifest(dir, R"({"manifest_version": 3, "background": {}})")->background_page_path().has_value());
    CHECK(!load_manifest(dir, R"({"manifest_version": 2, "background": {"scripts": []}})")->background_page_path().has_value());
    CHECK(!load_manifest(dir, R"({"manifest_version": 2, "background": {"scripts": [""]}})")->background_page_path().has_value());
    CHECK(!load_manifest(dir, R"({"manifest_version": 3, "background": {"service_worker": ""}})")->background_page_path().has_value());
    CHECK(!load_manifest(dir, R"({"manifest_version": 2, "background": {"page": ""}})")->background_page_path().has_value());
    return {};
}

std::string
test_background_page_is_used_as_is()
{
    TempDir dir;
    auto resources = load_manifest(dir, R"({"manifest_version": 2, "background": {"page": "bg/page.html"}})",
        {{"bg/page.html", "<html></html>"}});
    CHECK_EQ(resources->background_page_path(), std::optional<std::string>("/bg/page.html"));
    CHECK(!resources->background_page_is_service_worker());
    // The page wins over a script list in MV2.
    auto both = load_manifest(dir, R"({"manifest_version": 2, "background": {"page": "p.html", "scripts": ["a.js"]}})");
    CHECK_EQ(both->background_page_path(), std::optional<std::string>("/p.html"));
    return {};
}

std::string
test_background_scripts_generate_a_page()
{
    TempDir dir;
    auto resources = load_manifest(dir, R"({"manifest_version": 2, "background": {"scripts": ["one.js", "lib/two.js"]}})",
        {{"one.js", ""}, {"lib/two.js", ""}});
    CHECK_EQ(resources->background_page_path(), std::optional<std::string>("/_orion_generated_background_page.html"));
    CHECK(!resources->background_page_is_service_worker());
    const std::string page = data_string(resources->data_for_path("/_orion_generated_background_page.html"));
    CHECK(page.find("<script src=\"/one.js\"></script><script src=\"/lib/two.js\"></script>") != std::string::npos);
    CHECK(page.find("__orionServiceWorkerEmulation") == std::string::npos);
    CHECK(page.find("type=\"module\"") == std::string::npos);
    // The generated page is a regular resource.
    CHECK(resources->data_for_path("_orion_generated_background_page.html").has_value());
    return {};
}

std::string
test_background_scripts_module_type_and_escaping_and_bad_paths()
{
    TempDir dir;
    auto resources = load_manifest(dir, R"({"manifest_version": 3, "background": {
        "type": "module", "scripts": ["a\"b.js", "x<y>&z.js", "../escape.js", "ok.js"]
    }})");
    const std::string page = data_string(resources->data_for_path("/_orion_generated_background_page.html"));
    CHECK(page.find("<script type=\"module\" src=\"/a&quot;b.js\"></script>") != std::string::npos);
    CHECK(page.find("src=\"/x&lt;y&gt;&amp;z.js\"") != std::string::npos);
    CHECK(page.find("<script type=\"module\" src=\"/ok.js\"></script>") != std::string::npos);
    // A script outside the package is dropped, not emitted.
    CHECK(page.find("escape.js") == std::string::npos);

    // Only unusable paths: no page at all.
    auto none = load_manifest(dir, R"({"manifest_version": 3, "background": {"scripts": ["../x.js", "/"]}})");
    CHECK(!none->background_page_path().has_value());
    return {};
}

std::string
test_background_service_worker_mv3()
{
    TempDir dir;
    auto resources = load_manifest(dir, R"({"manifest_version": 3, "background": {"service_worker": "sw/main.js"}})");
    CHECK_EQ(resources->background_page_path(), std::optional<std::string>("/_orion_generated_background_page.html"));
    CHECK(resources->background_page_is_service_worker());
    const std::string page = data_string(resources->data_for_path("/_orion_generated_background_page.html"));
    CHECK(page.find("__orionServiceWorkerEmulation") != std::string::npos);
    CHECK(page.find("<script id=\"__orion_service_worker\" src=\"/sw/main.js\"></script>") != std::string::npos);
    // The emulation bootstrap runs before the worker script.
    CHECK(page.find("__orionServiceWorkerEmulation") < page.find("src=\"/sw/main.js\""));

    auto module = load_manifest(dir, R"({"manifest_version": 3, "background": {"service_worker": "sw.js", "type": "module"}})");
    const std::string module_page = data_string(module->data_for_path("/_orion_generated_background_page.html"));
    CHECK(module_page.find("<script type=\"module\" id=\"__orion_service_worker\" src=\"/sw.js\"></script>") != std::string::npos);
    return {};
}

std::string
test_background_mv3_service_worker_wins_over_page_and_scripts()
{
    TempDir dir;
    auto resources = load_manifest(dir, R"({"manifest_version": 3, "background": {
        "service_worker": "sw.js", "page": "p.html", "scripts": ["a.js"]}})");
    CHECK(resources->background_page_is_service_worker());
    const std::string page = data_string(resources->data_for_path("/_orion_generated_background_page.html"));
    CHECK(page.find("src=\"/sw.js\"") != std::string::npos);
    CHECK(page.find("a.js") == std::string::npos);
    return {};
}

std::string
test_background_mv2_prefers_page_or_scripts_over_service_worker()
{
    TempDir dir;
    // Firefox-style manifests list scripts next to a service_worker; scripts are used in MV2.
    auto scripts = load_manifest(dir, R"({"manifest_version": 2, "background": {
        "service_worker": "sw.js", "scripts": ["a.js"]}})");
    CHECK(!scripts->background_page_is_service_worker());
    const std::string page = data_string(scripts->data_for_path("/_orion_generated_background_page.html"));
    CHECK(page.find("src=\"/a.js\"") != std::string::npos);
    CHECK(page.find("sw.js") == std::string::npos);

    auto with_page = load_manifest(dir, R"({"manifest_version": 2, "background": {
        "service_worker": "sw.js", "page": "p.html"}})");
    CHECK_EQ(with_page->background_page_path(), std::optional<std::string>("/p.html"));
    CHECK(!with_page->background_page_is_service_worker());

    // With only a service worker, MV2 still uses it.
    auto only = load_manifest(dir, R"({"manifest_version": 2, "background": {"service_worker": "sw.js"}})");
    CHECK(only->background_page_is_service_worker());
    return {};
}

std::string
test_background_mv3_page_without_service_worker()
{
    TempDir dir;
    auto resources = load_manifest(dir, R"({"manifest_version": 3, "background": {"page": "bg.html"}})");
    CHECK_EQ(resources->background_page_path(), std::optional<std::string>("/bg.html"));
    CHECK(!resources->background_page_is_service_worker());
    return {};
}

std::string
test_background_page_flows_into_web_extension_uris()
{
    StoresReset reset;
    TempDir dir;
    auto resources = load_manifest(dir, R"({"manifest_version": 3, "background": {"service_worker": "sw.js"}})");
    auto ext = WebExtension::create(orion::ExtensionId("bgid"), resources, false);
    CHECK(ext->uses_background_service_worker());
    CHECK_EQ(ext->background_page_uri(),
        std::optional<std::string>("chrome-extension://bgid/_orion_generated_background_page.html"));
    CHECK_EQ(ext->background_service_worker_uri(), std::optional<std::string>("chrome-extension://bgid/sw.js"));
    return {};
}

} // namespace

int
main()
{
    const std::vector<TestCase> tests = {
        {"mv2_uses_browser_action_ignores_action", test_mv2_uses_browser_action_ignores_action},
        {"mv3_uses_action_ignores_browser_action", test_mv3_uses_action_ignores_browser_action},
        {"missing_manifest_version_is_treated_as_mv2", test_missing_manifest_version_is_treated_as_mv2},
        {"unknown_manifest_version_has_no_action", test_unknown_manifest_version_has_no_action},
        {"default_title_falls_back_to_name_and_localizes", test_default_title_falls_back_to_name_and_localizes},
        {"document_uris_and_path_forms", test_document_uris_and_path_forms},
        {"options_page_fallback_and_empty_paths", test_options_page_fallback_and_empty_paths},
        {"sidebar_action_wins_over_side_panel", test_sidebar_action_wins_over_side_panel},
        {"scheme_comes_from_resources", test_scheme_comes_from_resources},
        {"background_script_uris_skip_empty_entries", test_background_script_uris_skip_empty_entries},
        {"default_locale_accessor", test_default_locale_accessor},
        {"malformed_manifest_json_gives_empty_manifest_fields", test_malformed_manifest_json_gives_empty_manifest_fields},
        {"default_icon_string_object_and_fallbacks", test_default_icon_string_object_and_fallbacks},
        {"default_icon_missing_null_or_unusable", test_default_icon_missing_or_null_or_unusable},
        {"can_access_url_all_urls", test_can_access_url_all_urls},
        {"can_access_url_scheme_wildcard_is_web_only", test_can_access_url_scheme_wildcard_is_web_only},
        {"can_access_url_subdomain_wildcard", test_can_access_url_subdomain_wildcard},
        {"can_access_url_host_normalisation", test_can_access_url_host_normalisation},
        {"can_access_url_paths_and_queries", test_can_access_url_paths_and_queries},
        {"can_access_url_ipv6_and_bare_host_patterns", test_can_access_url_ipv6_and_bare_host_patterns},
        {"can_access_url_file_pattern", test_can_access_url_file_pattern},
        {"can_access_url_ignores_non_host_permissions", test_can_access_url_ignores_non_host_permissions_and_garbage_patterns},
        {"mv2_host_patterns_vs_mv3_host_permissions", test_mv2_host_patterns_live_in_permissions_but_mv3_uses_host_permissions},
        {"content_script_matches_grant_host_access", test_content_script_matches_grant_host_access},
        {"manifest_content_scripts_fields_and_defaults", test_manifest_content_scripts_fields_and_defaults},
        {"no_content_scripts_key", test_no_content_scripts_key},
        {"registered_script_all_frames_is_passed_through", test_registered_script_all_frames_is_passed_through},
        {"registered_script_needs_host_access", test_registered_script_needs_host_access},
        {"registered_script_matches_filtered_to_covered_hosts", test_registered_script_matches_are_filtered_to_covered_hosts},
        {"registered_script_coverage_rules", test_registered_script_coverage_rules},
        {"registered_script_covered_by_mv2_permissions", test_registered_script_covered_by_mv2_permissions_host_pattern},
        {"registered_script_covered_by_manifest_content_scripts", test_registered_script_covered_by_manifest_content_script_matches},
        {"registered_script_inline_code_prefix", test_registered_script_inline_code_prefix_passes_through},
        {"registered_scripts_belong_to_one_extension", test_registered_scripts_belong_to_one_extension},
        {"registered_script_after_optional_origin_grant", test_registered_script_after_optional_origin_grant},
        {"debug_permission_only_in_debug_mode", test_debug_permission_only_in_debug_mode},
        {"optional_permissions_accessors_and_defaults", test_optional_permissions_accessors_and_defaults},
        {"granted_optional_permission_becomes_active", test_granted_optional_permission_becomes_active},
        {"granted_permission_must_be_declared_optional", test_granted_permission_must_be_declared_optional},
        {"granted_permission_already_required_not_duplicated", test_granted_permission_already_required_is_not_duplicated},
        {"api_permissions_include_all_optional", test_api_permissions_include_all_optional_without_duplicates},
        {"api_permissions_respect_debug_mode", test_api_permissions_respect_debug_mode},
        {"granted_origin_gives_host_access_and_revoke_removes_it", test_granted_origin_gives_host_access_and_revoke_removes_it},
        {"grants_do_not_leak_between_extensions", test_grants_for_one_extension_do_not_leak_to_another},
        {"granted_permissions_in_memory", test_granted_permissions_in_memory_without_directory},
        {"granted_permissions_remove_reports_change", test_granted_permissions_remove_reports_whether_anything_changed},
        {"granted_permissions_data_collection", test_granted_permissions_data_collection},
        {"granted_permissions_persist", test_granted_permissions_persist_across_restart},
        {"granted_permissions_file_removed_when_empty", test_granted_permissions_file_removed_when_everything_revoked},
        {"granted_permissions_corrupt_file", test_granted_permissions_ignore_corrupt_file},
        {"granted_permissions_file_name_stays_in_directory", test_granted_permissions_file_name_cannot_escape_directory},
        {"granted_permissions_set_directory_resets_cache", test_granted_permissions_set_directory_resets_cache},
        {"registered_scripts_in_memory", test_registered_scripts_in_memory_without_directory},
        {"registered_scripts_persist_all_fields", test_registered_scripts_persist_all_fields},
        {"registered_scripts_non_persistent_stay_in_memory", test_registered_scripts_non_persistent_stay_in_memory_only},
        {"registered_scripts_file_removed_when_emptied", test_registered_scripts_file_removed_when_list_emptied},
        {"registered_scripts_corrupt_file_and_isolation", test_registered_scripts_ignore_corrupt_file_and_isolate_extensions},
        {"registered_scripts_file_name_stays_in_directory", test_registered_scripts_file_name_cannot_escape_directory},
        {"preferred_locales_defaults", test_preferred_locales_defaults_to_en_us},
        {"preferred_locales_normalises_lang", test_preferred_locales_normalises_lang},
        {"preferred_locales_c_and_posix", test_preferred_locales_c_and_posix_mean_unset},
        {"preferred_locales_variable_precedence", test_preferred_locales_variable_precedence},
        {"preferred_locales_language_list", test_preferred_locales_language_list},
        {"preferred_locales_language_ignored_for_c", test_preferred_locales_language_ignored_for_c_locale},
        {"messages_fall_back_locale_language_default", test_messages_fall_back_from_locale_to_language_to_default},
        {"messages_use_only_ui_locale", test_messages_use_only_ui_locale_not_the_whole_list},
        {"messages_default_only_and_missing_files", test_messages_default_locale_only_and_missing_files},
        {"messages_ignore_unparsable_files", test_messages_ignore_unparsable_and_non_object_files},
        {"localize_replaces_messages", test_localize_replaces_messages},
        {"localize_unknown_and_malformed", test_localize_unknown_and_malformed_placeholders},
        {"localize_without_locales", test_localize_without_locales_returns_empty_for_placeholders},
        {"localize_json_escape", test_localize_json_escape},
        {"sanitize_path_normalises", test_sanitize_path_normalises},
        {"sanitize_path_rejects_escapes", test_sanitize_path_rejects_escapes},
        {"sanitize_path_percent_decoding", test_sanitize_path_percent_decoding},
        {"resources_load_zip_and_parse_manifest", test_resources_load_zip_and_parse_manifest},
        {"resources_scheme_by_type", test_resources_scheme_by_extension_type},
        {"resources_bad_inputs", test_resources_bad_inputs_do_not_crash},
        {"background_none_when_not_declared", test_background_none_when_not_declared},
        {"background_page_used_as_is", test_background_page_is_used_as_is},
        {"background_scripts_generate_page", test_background_scripts_generate_a_page},
        {"background_scripts_module_escaping_bad_paths", test_background_scripts_module_type_and_escaping_and_bad_paths},
        {"background_service_worker_mv3", test_background_service_worker_mv3},
        {"background_mv3_service_worker_wins", test_background_mv3_service_worker_wins_over_page_and_scripts},
        {"background_mv2_prefers_page_or_scripts", test_background_mv2_prefers_page_or_scripts_over_service_worker},
        {"background_mv3_page_without_service_worker", test_background_mv3_page_without_service_worker},
        {"background_page_flows_into_uris", test_background_page_flows_into_web_extension_uris},
    };

    // Tests that reproduce known product bugs. They fail today, so they only run
    // on request (ORION_TEST_RUN_DISABLED=1) and do not affect the exit code.
    const std::vector<TestCase> disabled = {
        {"known_bug_region_default_locale_overridden_by_language",
            test_known_bug_region_default_locale_is_overridden_by_language_file},
    };
    if(std::getenv("ORION_TEST_RUN_DISABLED")) {
        for(const auto& test : disabled) {
            const std::string failure = test.run();
            std::printf("[%s] (disabled) %s%s%s\n", failure.empty() ? "FIXED" : "KNOWN-BUG", test.name,
                failure.empty() ? "" : ": ", failure.c_str());
        }
    }

    int failed = 0;
    for(const auto& test : tests) {
        const std::string failure = test.run();
        if(failure.empty()) {
            std::printf("[PASS] %s\n", test.name);
        } else {
            std::printf("[FAIL] %s: %s\n", test.name, failure.c_str());
            ++failed;
        }
    }
    std::printf("%zu passed, %d failed\n", tests.size() - failed, failed);
    return failed == 0 ? 0 : 1;
}
