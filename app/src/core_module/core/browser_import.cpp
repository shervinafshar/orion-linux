#include <core/browser_import.h>

#include <common/src/log.h>
#include <core/db/db.h>
#include <core/html_entities.h>

#include <rfl/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <random>
#include <sstream>

namespace fs = std::filesystem;

namespace orion {

namespace {

std::optional<std::string>
read_file(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if(!in) return std::nullopt;
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

bool
is_file(const fs::path& path)
{
    std::error_code ec;
    return fs::is_regular_file(path, ec);
}

bool
is_dir(const fs::path& path)
{
    std::error_code ec;
    return fs::is_directory(path, ec);
}

// --- Finding profiles -------------------------------------------------------

void
add_firefox_profiles(const fs::path& root, const std::string& browser_name, std::vector<BrowserImportSource>* out)
{
    auto ini = read_file(root / "profiles.ini");
    if(!ini) return;
    // [ProfileN] sections with Name=, Path=, IsRelative=.
    std::string name, path;
    bool relative = true;
    bool in_profile = false;
    auto flush = [&]() {
        if(in_profile && !path.empty()) {
            const fs::path dir = relative ? root / path : fs::path(path);
            if(is_file(dir / "places.sqlite")) {
                out->push_back(BrowserImportSource{
                    .kind = BrowserImportSource::Kind::firefox,
                    .browser_name = browser_name,
                    .profile_name = name.empty() ? path : name,
                    .profile_dir = dir.string(),
                });
            }
        }
        name.clear();
        path.clear();
        relative = true;
    };
    std::istringstream lines(*ini);
    std::string line;
    while(std::getline(lines, line)) {
        if(!line.empty() && line.back() == '\r') line.pop_back();
        if(!line.empty() && line.front() == '[') {
            flush();
            in_profile = line.rfind("[Profile", 0) == 0;
            continue;
        }
        const size_t eq = line.find('=');
        if(eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq);
        const std::string value = line.substr(eq + 1);
        if(key == "Name") name = value;
        else if(key == "Path") path = value;
        else if(key == "IsRelative") relative = value != "0";
    }
    flush();
}

// Profile display names from Chromium's "Local State" file.
std::map<std::string, std::string>
chromium_profile_names(const fs::path& root)
{
    std::map<std::string, std::string> names;
    auto text = read_file(root / "Local State");
    if(!text) return names;
    auto state = rfl::json::read<rfl::Generic>(*text);
    if(!state) return names;
    auto object = state->to_object();
    if(!object) return names;
    auto profile = object->get("profile").and_then([](const rfl::Generic& g) { return g.to_object(); });
    if(!profile) return names;
    auto cache = profile->get("info_cache").and_then([](const rfl::Generic& g) { return g.to_object(); });
    if(!cache) return names;
    for(const auto& [dir, info] : *cache) {
        auto info_object = info.to_object();
        if(!info_object) continue;
        if(auto value = info_object->get("name").and_then([](const rfl::Generic& g) { return g.to_string(); })) {
            names[dir] = *value;
        }
    }
    return names;
}

void
add_chromium_profiles(const fs::path& root, const std::string& browser_name, std::vector<BrowserImportSource>* out)
{
    if(!is_dir(root)) return;
    const auto names = chromium_profile_names(root);
    std::vector<std::string> dirs;
    std::error_code ec;
    for(const auto& entry : fs::directory_iterator(root, ec)) {
        const std::string dir = entry.path().filename().string();
        if(dir != "Default" && dir.rfind("Profile ", 0) != 0) continue;
        if(is_file(entry.path() / "Bookmarks") || is_file(entry.path() / "History") || is_file(entry.path() / "Login Data")) dirs.push_back(dir);
    }
    std::sort(dirs.begin(), dirs.end());
    for(const auto& dir : dirs) {
        const auto it = names.find(dir);
        out->push_back(BrowserImportSource{
            .kind = BrowserImportSource::Kind::chromium,
            .browser_name = browser_name,
            .profile_name = it != names.end() && it->second != dir ? it->second + " (" + dir + ")" : dir,
            .profile_dir = (root / dir).string(),
        });
    }
}

// --- Reading ---------------------------------------------------------------

// The browser may be running and hold its database locked, so read a copy
// (with its write-ahead log, which holds the latest changes).
class DatabaseCopy {
public:
    explicit DatabaseCopy(const fs::path& source)
    {
        std::random_device random;
        std::error_code ec;
        m_dir = fs::temp_directory_path(ec) / ("orion-import-" + std::to_string(random()));
        if(ec || !fs::create_directories(m_dir, ec)) return;
        const fs::path target = m_dir / source.filename();
        if(!fs::copy_file(source, target, ec)) return;
        const fs::path wal = source.string() + "-wal";
        if(is_file(wal)) fs::copy_file(wal, target.string() + "-wal", ec);
        m_path = target;
    }
    ~DatabaseCopy()
    {
        std::error_code ec;
        if(!m_dir.empty()) fs::remove_all(m_dir, ec);
    }
    const fs::path& path() const { return m_path; }

private:
    fs::path m_dir;
    fs::path m_path;
};

struct BookmarkNode {
    std::string title;
    std::string url; // empty for a folder
    std::vector<BookmarkNode> children;
};

std::string
html_text(std::string text)
{
    // One line per item; the importer decodes the entities written by html_escape().
    std::replace(text.begin(), text.end(), '\n', ' ');
    std::replace(text.begin(), text.end(), '\r', ' ');
    return html_escape(text);
}

std::string
html_url(std::string url)
{
    url.erase(std::remove_if(url.begin(), url.end(), [](char c) { return c == '\n' || c == '\r'; }), url.end());
    return html_escape(url);
}

bool
importable_url(const std::string& url)
{
    // Skip Firefox "place:" queries, javascript: bookmarklets and internal
    // pages of the other browser.
    return url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0
        || url.rfind("file://", 0) == 0 || url.rfind("ftp://", 0) == 0;
}

void
write_html(const BookmarkNode& folder, std::string* html, int* count)
{
    for(const auto& child : folder.children) {
        if(child.url.empty()) {
            *html += "<DT><H3>" + html_text(child.title) + "</H3>\n<DL><p>\n";
            write_html(child, html, count);
            *html += "</DL><p>\n";
        } else {
            *html += "<DT><A HREF=\"" + html_url(child.url) + "\">" + html_text(child.title.empty() ? child.url : child.title) + "</A>\n";
            ++*count;
        }
    }
}

Error
firefox_bookmarks(const BrowserImportSource& source, BookmarkNode* root)
{
    DatabaseCopy copy(fs::path(source.profile_dir) / "places.sqlite");
    if(copy.path().empty()) RAISE(ErrorCode::not_found, "cannot copy places.sqlite from %s", source.profile_dir.c_str());
    auto db = Db::create();
    VERIFY(db->open(copy.path().string()));

    struct Row { int64_t type; int64_t parent; std::string title; std::string guid; std::string url; };
    std::map<int64_t, Row> rows;
    std::map<int64_t, std::vector<int64_t>> children;
    DbStmt stmt;
    VERIFY(db->query(R"(
        SELECT b.id AS id, b.type AS type, b.parent AS parent, b.title AS title, b.guid AS guid, p.url AS url
        FROM moz_bookmarks b LEFT JOIN moz_places p ON b.fk = p.id
        ORDER BY b.parent, b.position;
    )", &stmt));
    while(stmt.next()) {
        const int64_t id = stmt.integer("id");
        rows[id] = Row{stmt.integer("type"), stmt.integer("parent"), stmt.text("title"), stmt.text("guid"), stmt.text("url")};
        children[rows[id].parent].push_back(id);
    }
    VERIFY(stmt.error());

    std::function<void(int64_t, BookmarkNode*)> fill = [&](int64_t id, BookmarkNode* node) {
        for(const int64_t child_id : children[id]) {
            const Row& row = rows[child_id];
            if(row.type == 2) {
                BookmarkNode folder{.title = row.title, .url = {}, .children = {}};
                fill(child_id, &folder);
                if(!folder.children.empty()) node->children.push_back(std::move(folder));
            } else if(row.type == 1 && importable_url(row.url)) {
                node->children.push_back(BookmarkNode{.title = row.title, .url = row.url, .children = {}});
            }
        }
    };
    const std::map<std::string, std::string> top_folders = {
        {"toolbar_____", "Bookmarks Toolbar"},
        {"menu________", "Bookmarks Menu"},
        {"unfiled_____", "Other Bookmarks"},
        {"mobile______", "Mobile Bookmarks"},
    };
    for(const char* guid : {"toolbar_____", "menu________", "unfiled_____", "mobile______"}) {
        for(const auto& [id, row] : rows) {
            if(row.guid != guid) continue;
            BookmarkNode folder{.title = top_folders.at(guid), .url = {}, .children = {}};
            fill(id, &folder);
            if(!folder.children.empty()) root->children.push_back(std::move(folder));
        }
    }
    SUCCEED();
}

void
chromium_node(const rfl::Generic& value, BookmarkNode* parent)
{
    auto object = value.to_object();
    if(!object) return;
    auto str = [&object](const char* key) {
        return object->get(key).and_then([](const rfl::Generic& g) { return g.to_string(); }).value_or("");
    };
    const std::string type = str("type");
    if(type == "url") {
        const std::string url = str("url");
        if(importable_url(url)) parent->children.push_back(BookmarkNode{.title = str("name"), .url = url, .children = {}});
        return;
    }
    if(type != "folder") return;
    BookmarkNode folder{.title = str("name"), .url = {}, .children = {}};
    if(auto list = object->get("children").and_then([](const rfl::Generic& g) { return g.to_array(); })) {
        for(const auto& child : *list) chromium_node(child, &folder);
    }
    if(!folder.children.empty()) parent->children.push_back(std::move(folder));
}

Error
chromium_bookmarks(const BrowserImportSource& source, BookmarkNode* root)
{
    auto text = read_file(fs::path(source.profile_dir) / "Bookmarks");
    if(!text) SUCCEED(); // no bookmarks yet
    auto parsed = rfl::json::read<rfl::Generic>(*text);
    if(!parsed) RAISE(ErrorCode::assert, "cannot parse %s/Bookmarks", source.profile_dir.c_str());
    auto roots = parsed->to_object().and_then([](const rfl::Object<rfl::Generic>& o) { return o.get("roots"); })
        .and_then([](const rfl::Generic& g) { return g.to_object(); });
    if(!roots) SUCCEED();
    for(const char* key : {"bookmark_bar", "other", "synced"}) {
        if(auto node = roots->get(key)) chromium_node(*node, root);
    }
    SUCCEED();
}

} // namespace

std::vector<BrowserImportSource>
find_browser_import_sources(const std::string& home_dir)
{
    const fs::path home(home_dir);
    std::vector<BrowserImportSource> sources;
    add_firefox_profiles(home / ".mozilla/firefox", "Mozilla Firefox", &sources);
    add_firefox_profiles(home / ".config/mozilla/firefox", "Mozilla Firefox", &sources);
    add_firefox_profiles(home / "snap/firefox/common/.mozilla/firefox", "Mozilla Firefox (Snap)", &sources);
    add_firefox_profiles(home / ".var/app/org.mozilla.firefox/.mozilla/firefox", "Mozilla Firefox (Flatpak)", &sources);
    add_firefox_profiles(home / ".var/app/org.mozilla.firefox/config/mozilla/firefox", "Mozilla Firefox (Flatpak)", &sources);

    const std::pair<const char*, const char*> chromium_roots[] = {
        {".config/google-chrome", "Google Chrome"},
        {".config/google-chrome-beta", "Google Chrome Beta"},
        {".config/chromium", "Chromium"},
        {"snap/chromium/common/chromium", "Chromium (Snap)"},
        {".config/BraveSoftware/Brave-Browser", "Brave"},
        {".config/microsoft-edge", "Microsoft Edge"},
        {".config/vivaldi", "Vivaldi"},
        {".var/app/com.google.Chrome/config/google-chrome", "Google Chrome (Flatpak)"},
        {".var/app/org.chromium.Chromium/config/chromium", "Chromium (Flatpak)"},
        {".var/app/com.brave.Browser/config/BraveSoftware/Brave-Browser", "Brave (Flatpak)"},
        {".var/app/com.microsoft.Edge/config/microsoft-edge", "Microsoft Edge (Flatpak)"},
    };
    for(const auto& [dir, name] : chromium_roots) add_chromium_profiles(home / dir, name, &sources);
    // Opera keeps a single profile in its root folder.
    for(const auto& [dir, name] : {std::pair{".config/opera", "Opera"}, std::pair{".var/app/com.opera.Opera/config/opera", "Opera (Flatpak)"}}) {
        if(is_file(home / dir / "Login Data") || is_file(home / dir / "Bookmarks")) {
            sources.push_back(BrowserImportSource{
                .kind = BrowserImportSource::Kind::chromium,
                .browser_name = name,
                .profile_name = "Default",
                .profile_dir = (home / dir).string(),
            });
        }
    }
    return sources;
}

Error
browser_bookmarks_as_html(const BrowserImportSource& source, std::string* html, int* count)
{
    RAISE_CHECK(html && count);
    BookmarkNode root;
    if(source.kind == BrowserImportSource::Kind::firefox) {
        VERIFY(firefox_bookmarks(source, &root));
    } else {
        VERIFY(chromium_bookmarks(source, &root));
    }
    *count = 0;
    *html = "<!DOCTYPE NETSCAPE-Bookmark-file-1>\n"
        "<META HTTP-EQUIV=\"Content-Type\" CONTENT=\"text/html; charset=UTF-8\">\n"
        "<TITLE>Bookmarks</TITLE>\n<H1>Bookmarks</H1>\n<DL><p>\n";
    write_html(root, html, count);
    *html += "</DL><p>\n";
    SUCCEED();
}

Error
browser_history(
    const BrowserImportSource& source, int64_t since_unix_seconds, size_t max_entries,
    std::vector<CreateHistoryEntryQuery>* entries)
{
    RAISE_CHECK(entries);
    const bool firefox = source.kind == BrowserImportSource::Kind::firefox;
    const fs::path file = fs::path(source.profile_dir) / (firefox ? "places.sqlite" : "History");
    if(!is_file(file)) SUCCEED();
    DatabaseCopy copy(file);
    if(copy.path().empty()) RAISE(ErrorCode::not_found, "cannot copy %s", file.string().c_str());
    auto db = Db::create();
    VERIFY(db->open(copy.path().string()));

    // Firefox: microseconds since 1970. Chromium: microseconds since 1601.
    constexpr int64_t chromium_epoch_offset_seconds = 11644473600;
    const int64_t since = firefox
        ? since_unix_seconds * 1000000
        : (since_unix_seconds + chromium_epoch_offset_seconds) * 1000000;
    const std::string sql = firefox
        ? R"(SELECT url, title, last_visit_date AS visited FROM moz_places
             WHERE last_visit_date >= ? AND hidden = 0 AND (url LIKE 'http://%' OR url LIKE 'https://%')
             ORDER BY last_visit_date DESC LIMIT ?;)"
        : R"(SELECT url, title, last_visit_time AS visited FROM urls
             WHERE last_visit_time >= ? AND hidden = 0 AND (url LIKE 'http://%' OR url LIKE 'https://%')
             ORDER BY last_visit_time DESC LIMIT ?;)";
    DbStmt stmt;
    VERIFY(db->query(sql, {since, static_cast<int64_t>(max_entries)}, &stmt));
    while(stmt.next()) {
        const int64_t visited = stmt.integer("visited");
        const int64_t seconds = visited / 1000000 - (firefox ? 0 : chromium_epoch_offset_seconds);
        entries->push_back(CreateHistoryEntryQuery{
            .profile_id = ProfileId(0),
            .visited_at = UnixTimeUtc64(seconds),
            .website = stmt.text("title"),
            .address = stmt.text("url"),
        });
    }
    VERIFY(stmt.error());
    SUCCEED();
}

} // namespace orion
