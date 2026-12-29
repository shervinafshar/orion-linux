// Tests for browser_import: finding Firefox and Chromium profiles under a home directory, reading
// their bookmarks as a Netscape file (and importing that file back), and reading their history.
// All fixtures are built in a temporary directory, with real SQLite files for places.sqlite and History.

#include <sqlite3.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include <core/bookmark_html_importer.h>
#include <core/browser_import.h>

#include "test_harness.h"

namespace fs = std::filesystem;
using namespace orion;

namespace {

// A temporary directory that is removed on destruction. It also becomes TMPDIR so that the
// importer's database copies land inside it and leftovers can be detected.
class TempDir {
public:
    TempDir()
    {
        std::string pattern = (fs::temp_directory_path() / "orion-core-test-XXXXXX").string();
        std::vector<char> buf(pattern.begin(), pattern.end());
        buf.push_back('\0');
        const char* made = mkdtemp(buf.data());
        m_path = made ? made : "";
        const char* old = std::getenv("TMPDIR");
        m_old_tmpdir = old ? old : "";
        m_had_tmpdir = old != nullptr;
        setenv("TMPDIR", m_path.c_str(), 1);
    }
    ~TempDir()
    {
        if (m_had_tmpdir) setenv("TMPDIR", m_old_tmpdir.c_str(), 1);
        else unsetenv("TMPDIR");
        std::error_code ec;
        fs::remove_all(m_path, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const fs::path& path() const { return m_path; }
    std::string str() const { return m_path.string(); }

    // Names of entries directly inside the directory.
    std::set<std::string> entries() const
    {
        std::set<std::string> out;
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(m_path, ec)) out.insert(e.path().filename().string());
        return out;
    }

private:
    fs::path m_path;
    std::string m_old_tmpdir;
    bool m_had_tmpdir = false;
};

void
write_file(const fs::path& path, const std::string& content)
{
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out << content;
}

void
sql_exec(const fs::path& db_path, const std::string& sql)
{
    fs::create_directories(db_path.parent_path());
    sqlite3* db = nullptr;
    if (sqlite3_open(db_path.string().c_str(), &db) != SQLITE_OK) {
        orion_test::fail("cannot create " + db_path.string(), __FILE__, __LINE__);
        return;
    }
    char* msg = nullptr;
    if (sqlite3_exec(db, sql.c_str(), nullptr, nullptr, &msg) != SQLITE_OK) {
        orion_test::fail(std::string("fixture sql failed: ") + (msg ? msg : "?"), __FILE__, __LINE__);
        sqlite3_free(msg);
    }
    sqlite3_close(db);
}

// Firefox profile: <home>/.mozilla/firefox with a profiles.ini that lists the given profiles.
struct FirefoxProfile {
    std::string name;
    std::string path;       // as written in profiles.ini
    bool relative = true;
    bool has_places = true; // create places.sqlite (an empty file is enough for discovery)
};

void
make_firefox_root(const fs::path& root, const std::vector<FirefoxProfile>& profiles, const char* eol = "\n")
{
    std::string ini = std::string("[Install4F96D1932A9F858E]") + eol + "Default=ignored.dir" + eol + "Locked=1" + eol + eol;
    int n = 0;
    for (const auto& p : profiles) {
        ini += "[Profile" + std::to_string(n++) + "]" + eol;
        if (!p.name.empty()) ini += "Name=" + p.name + eol;
        ini += "IsRelative=" + std::string(p.relative ? "1" : "0") + eol;
        ini += "Path=" + p.path + eol + eol;
        if (p.has_places) {
            const fs::path dir = p.relative ? root / p.path : fs::path(p.path);
            write_file(dir / "places.sqlite", "");
        }
    }
    ini += std::string("[General]") + eol + "StartWithLastProfile=1" + eol + "Version=2" + eol;
    write_file(root / "profiles.ini", ini);
}

BrowserImportSource
firefox_source(const fs::path& dir)
{
    return BrowserImportSource{BrowserImportSource::Kind::firefox, "Mozilla Firefox", "test", dir.string()};
}

BrowserImportSource
chromium_source(const fs::path& dir)
{
    return BrowserImportSource{BrowserImportSource::Kind::chromium, "Chromium", "Default", dir.string()};
}

// Flatten a BookmarkItemDto tree to text, same shape as in the bookmark HTML tests.
void
dump(const BookmarkItemDto& item, int depth, std::string* out)
{
    out->append(depth * 2, ' ');
    if (item.type == BookmarkItemType::folder) *out += "F[" + std::string(item.folder.name) + "]\n";
    else *out += "B[" + std::string(item.bookmark.name) + "|" + std::string(item.bookmark.address) + "]\n";
    for (const auto& c : item.children) dump(c, depth + 1, out);
}

std::string
imported_dump(const std::string& html)
{
    BookmarkItemDto root;
    auto err = BookmarkHtmlImporter::create()->import_bookmarks_from_html(html, &root);
    if (err) orion_test::fail("importing browser_bookmarks_as_html output failed: " + err.message(), __FILE__, __LINE__);
    std::string out;
    dump(root, 0, &out);
    return out;
}

std::string
bookmarks_html(const BrowserImportSource& source, int* count = nullptr)
{
    std::string html;
    int n = -1;
    auto err = browser_bookmarks_as_html(source, &html, &n);
    if (err) orion_test::fail("browser_bookmarks_as_html failed: " + err.message(), __FILE__, __LINE__);
    if (count) *count = n;
    return html;
}

// ---- Firefox places.sqlite fixture -------------------------------------------------------------

const char* kPlacesSchema = R"(
    CREATE TABLE moz_places (id INTEGER PRIMARY KEY, url TEXT, title TEXT, hidden INTEGER DEFAULT 0, last_visit_date INTEGER);
    CREATE TABLE moz_bookmarks (id INTEGER PRIMARY KEY, type INTEGER, fk INTEGER, parent INTEGER, position INTEGER, title TEXT, guid TEXT);
    INSERT INTO moz_bookmarks (id, type, parent, position, title, guid) VALUES
        (1, 2, 0, 0, '',        'root________'),
        (2, 2, 1, 0, 'menu',    'menu________'),
        (3, 2, 1, 1, 'toolbar', 'toolbar_____'),
        (4, 2, 1, 2, 'tags',    'tags________'),
        (5, 2, 1, 3, 'unfiled', 'unfiled_____'),
        (6, 2, 1, 4, 'mobile',  'mobile______');
)";

// ---- Chromium fixtures -------------------------------------------------------------------------

std::string
chromium_url(const std::string& name, const std::string& url)
{
    return R"({"type":"url","name":")" + name + R"(","url":")" + url + R"("})";
}

std::string
chromium_folder(const std::string& name, const std::string& children_json)
{
    return R"({"type":"folder","name":")" + name + R"(","children":[)" + children_json + "]}";
}

std::string
chromium_file(const std::string& bar, const std::string& other, const std::string& synced)
{
    return R"({"roots":{"bookmark_bar":)" + bar + R"(,"other":)" + other + R"(,"synced":)" + synced + R"(},"version":1})";
}

} // namespace

// ---- find_browser_import_sources ---------------------------------------------------------------

TEST(sources_empty_and_missing_home)
{
    TempDir home;
    CHECK(find_browser_import_sources(home.str()).empty());
    CHECK(find_browser_import_sources((home.path() / "does-not-exist").string()).empty());
    CHECK(find_browser_import_sources("").empty());
}

TEST(sources_firefox_relative_profile)
{
    TempDir home;
    make_firefox_root(home.path() / ".mozilla/firefox", {{"default-release", "abc.default-release"}});
    auto sources = find_browser_import_sources(home.str());
    CHECK_EQ(sources.size(), static_cast<size_t>(1));
    if (sources.size() != 1) return;
    CHECK(sources[0].kind == BrowserImportSource::Kind::firefox);
    CHECK_EQ(sources[0].browser_name, std::string("Mozilla Firefox"));
    CHECK_EQ(sources[0].profile_name, std::string("default-release"));
    CHECK_EQ(sources[0].profile_dir, (home.path() / ".mozilla/firefox/abc.default-release").string());
}

TEST(sources_firefox_skips_profiles_without_places_and_without_path)
{
    TempDir home;
    const fs::path root = home.path() / ".mozilla/firefox";
    make_firefox_root(root, {{"has", "has.dir"}, {"hasnot", "hasnot.dir", true, false}});
    // A section without a Path line is ignored as well.
    write_file(root / "profiles.ini", "[Profile0]\nName=nopath\nIsRelative=1\n\n[Profile1]\nName=has\nPath=has.dir\nIsRelative=1\n");
    auto sources = find_browser_import_sources(home.str());
    CHECK_EQ(sources.size(), static_cast<size_t>(1));
    if (!sources.empty()) CHECK_EQ(sources[0].profile_name, std::string("has"));
}

TEST(sources_firefox_absolute_path_and_name_fallback)
{
    TempDir home;
    TempDir elsewhere;
    make_firefox_root(home.path() / ".mozilla/firefox",
        {{"", (elsewhere.path() / "abs.profile").string(), false}, {"", "rel.noname"}});
    auto sources = find_browser_import_sources(home.str());
    CHECK_EQ(sources.size(), static_cast<size_t>(2));
    if (sources.size() != 2) return;
    CHECK_EQ(sources[0].profile_dir, (elsewhere.path() / "abs.profile").string());
    CHECK_EQ(sources[0].profile_name, (elsewhere.path() / "abs.profile").string()); // no Name: the Path is shown
    CHECK_EQ(sources[1].profile_name, std::string("rel.noname"));
}

TEST(sources_firefox_ini_with_crlf_line_endings)
{
    TempDir home;
    make_firefox_root(home.path() / ".mozilla/firefox", {{"win", "win.dir"}}, "\r\n");
    auto sources = find_browser_import_sources(home.str());
    CHECK_EQ(sources.size(), static_cast<size_t>(1));
    if (!sources.empty()) {
        CHECK_EQ(sources[0].profile_name, std::string("win"));
        CHECK_EQ(sources[0].profile_dir, (home.path() / ".mozilla/firefox/win.dir").string());
    }
}

TEST(sources_firefox_malformed_ini_is_ignored)
{
    TempDir home;
    const fs::path root = home.path() / ".mozilla/firefox";
    write_file(root / "profiles.ini", std::string("\0\x01\x02garbage\n===\n[Profile\nPath\n=\n[Profile0", 36));
    CHECK(find_browser_import_sources(home.str()).empty());
    write_file(root / "profiles.ini", "");
    CHECK(find_browser_import_sources(home.str()).empty());
}

TEST(sources_firefox_install_locations_are_labelled)
{
    TempDir home;
    make_firefox_root(home.path() / ".config/mozilla/firefox", {{"xdg", "xdg.dir"}});
    make_firefox_root(home.path() / "snap/firefox/common/.mozilla/firefox", {{"snap", "snap.dir"}});
    make_firefox_root(home.path() / ".var/app/org.mozilla.firefox/.mozilla/firefox", {{"flat1", "f1.dir"}});
    make_firefox_root(home.path() / ".var/app/org.mozilla.firefox/config/mozilla/firefox", {{"flat2", "f2.dir"}});
    auto sources = find_browser_import_sources(home.str());
    CHECK_EQ(sources.size(), static_cast<size_t>(4));
    if (sources.size() != 4) return;
    CHECK_EQ(sources[0].browser_name, std::string("Mozilla Firefox"));
    CHECK_EQ(sources[1].browser_name, std::string("Mozilla Firefox (Snap)"));
    CHECK_EQ(sources[2].browser_name, std::string("Mozilla Firefox (Flatpak)"));
    CHECK_EQ(sources[3].browser_name, std::string("Mozilla Firefox (Flatpak)"));
}

TEST(sources_chromium_family_roots)
{
    TempDir home;
    const std::vector<std::pair<std::string, std::string>> roots = {
        {".config/google-chrome", "Google Chrome"},
        {".config/chromium", "Chromium"},
        {"snap/chromium/common/chromium", "Chromium (Snap)"},
        {".config/BraveSoftware/Brave-Browser", "Brave"},
        {".config/microsoft-edge", "Microsoft Edge"},
        {".config/vivaldi", "Vivaldi"},
        {".var/app/com.google.Chrome/config/google-chrome", "Google Chrome (Flatpak)"},
    };
    for (const auto& [dir, name] : roots) write_file(home.path() / dir / "Default/Bookmarks", "{}");
    auto sources = find_browser_import_sources(home.str());
    CHECK_EQ(sources.size(), roots.size());
    std::set<std::string> names;
    for (const auto& s : sources) {
        CHECK(s.kind == BrowserImportSource::Kind::chromium);
        CHECK_EQ(s.profile_name, std::string("Default"));
        names.insert(s.browser_name);
    }
    for (const auto& [dir, name] : roots) CHECK(names.count(name) == 1);
}

TEST(sources_chromium_profile_dirs_and_names)
{
    TempDir home;
    const fs::path root = home.path() / ".config/google-chrome";
    write_file(root / "Default/Bookmarks", "{}");
    write_file(root / "Profile 1/History", "");                      // History alone is enough
    write_file(root / "Profile 2/Cookies", "");                      // none of Bookmarks, History, Login Data: skipped
    write_file(root / "Profile 4/Login Data", "");                   // Login Data alone is enough
    write_file(root / "System Profile/Bookmarks", "{}");             // not a user profile
    write_file(root / "Guest Profile/Bookmarks", "{}");
    write_file(root / "Profile3/Bookmarks", "{}");                   // no space after "Profile": not matched
    write_file(root / "Local State",
        R"({"profile":{"info_cache":{"Default":{"name":"Work"},"Profile 1":{"name":"Profile 1"},"Profile 2":{"name":"Unused"}}}})");
    auto sources = find_browser_import_sources(home.str());
    CHECK_EQ(sources.size(), static_cast<size_t>(3));
    if (sources.size() != 3) return;
    CHECK_EQ(sources[0].profile_name, std::string("Work (Default)"));
    CHECK_EQ(sources[0].profile_dir, (root / "Default").string());
    CHECK_EQ(sources[1].profile_name, std::string("Profile 1")); // display name equals the dir: not repeated
    CHECK_EQ(sources[2].profile_name, std::string("Profile 4"));
}

TEST(sources_chromium_bad_local_state_falls_back_to_dir_names)
{
    TempDir home;
    const fs::path root = home.path() / ".config/chromium";
    write_file(root / "Default/Bookmarks", "{}");
    for (const char* bad : {"", "not json", "[]", "{}", R"({"profile":5})", R"({"profile":{"info_cache":"x"}})",
             R"({"profile":{"info_cache":{"Default":5}}})", R"({"profile":{"info_cache":{"Default":{"name":7}}}})"}) {
        write_file(root / "Local State", bad);
        auto sources = find_browser_import_sources(home.str());
        if (sources.size() != 1) {
            orion_test::fail(std::string("expected one source for Local State: ") + bad, __FILE__, __LINE__);
            continue;
        }
        CHECK_EQ(sources[0].profile_name, std::string("Default"));
    }
}

TEST(sources_chromium_profiles_are_sorted_by_dir_name)
{
    TempDir home;
    const fs::path root = home.path() / ".config/chromium";
    for (const char* d : {"Profile 3", "Default", "Profile 1"}) write_file(root / d / "Bookmarks", "{}");
    auto sources = find_browser_import_sources(home.str());
    CHECK_EQ(sources.size(), static_cast<size_t>(3));
    if (sources.size() != 3) return;
    CHECK_EQ(sources[0].profile_name, std::string("Default"));
    CHECK_EQ(sources[1].profile_name, std::string("Profile 1"));
    CHECK_EQ(sources[2].profile_name, std::string("Profile 3"));
}

TEST(sources_firefox_is_listed_before_chromium)
{
    TempDir home;
    write_file(home.path() / ".config/google-chrome/Default/Bookmarks", "{}");
    make_firefox_root(home.path() / ".mozilla/firefox", {{"ff", "ff.dir"}});
    auto sources = find_browser_import_sources(home.str());
    CHECK_EQ(sources.size(), static_cast<size_t>(2));
    if (sources.size() == 2) {
        CHECK(sources[0].kind == BrowserImportSource::Kind::firefox);
        CHECK(sources[1].kind == BrowserImportSource::Kind::chromium);
    }
}

TEST(sources_a_file_where_a_directory_is_expected_is_ignored)
{
    TempDir home;
    write_file(home.path() / ".config/google-chrome", "i am a file");
    write_file(home.path() / ".mozilla/firefox", "i am a file");
    CHECK(find_browser_import_sources(home.str()).empty());
}

// ---- bookmarks: Chromium -----------------------------------------------------------------------

TEST(chromium_bookmarks_full_tree_and_import_back)
{
    TempDir dir;
    write_file(dir.path() / "Bookmarks",
        chromium_file(
            chromium_folder("Bookmarks bar",
                chromium_url("Example", "https://example.org/") + "," +
                chromium_folder("News", chromium_url("Site", "http://news.example/a?b=1&c=2") + "," +
                    chromium_folder("Deep", chromium_url("Leaf", "ftp://files.example/x")))),
            chromium_folder("Other bookmarks", chromium_url("Local file", "file:///home/u/a.html")),
            chromium_folder("Mobile bookmarks", "")));
    int count = 0;
    const std::string html = bookmarks_html(chromium_source(dir.path()), &count);
    CHECK_EQ(count, 4);
    CHECK_EQ(imported_dump(html), std::string(
        "F[]\n"
        "  F[Bookmarks bar]\n"
        "    B[Example|https://example.org/]\n"
        "    F[News]\n"
        "      B[Site|http://news.example/a?b=1&c=2]\n"
        "      F[Deep]\n"
        "        B[Leaf|ftp://files.example/x]\n"
        "  F[Other bookmarks]\n"
        "    B[Local file|file:///home/u/a.html]\n"));
}

TEST(chromium_bookmarks_skips_unsupported_urls_and_empty_folders)
{
    TempDir dir;
    write_file(dir.path() / "Bookmarks",
        chromium_file(
            chromium_folder("bar",
                chromium_url("js", "javascript:alert(1)") + "," + chromium_url("internal", "chrome://settings") + "," +
                chromium_url("about", "about:blank") + "," + chromium_url("data", "data:text/html,hi") + "," +
                chromium_url("empty", "") + "," +
                chromium_folder("only-junk", chromium_url("x", "chrome://flags")) + "," +
                chromium_url("kept", "https://kept.example/")),
            chromium_folder("other", ""), chromium_folder("synced", "")));
    int count = 0;
    const std::string html = bookmarks_html(chromium_source(dir.path()), &count);
    CHECK_EQ(count, 1);
    CHECK_EQ(imported_dump(html), std::string("F[]\n  F[bar]\n    B[kept|https://kept.example/]\n"));
}

TEST(chromium_bookmarks_escapes_titles_and_urls_for_the_importer)
{
    TempDir dir;
    // JSON \u003c is "<", \" is a double quote, \n a line break.
    write_file(dir.path() / "Bookmarks",
        chromium_file(
            chromium_folder("a\\u003cb\\u003e", chromium_url("<i>t</i>\\nsecond line", "https://q.example/?x=\\\"1\\\"\\n")),
            chromium_folder("o", ""), chromium_folder("s", "")));
    CHECK_EQ(imported_dump(bookmarks_html(chromium_source(dir.path()))),
        std::string("F[]\n  F[a<b>]\n    B[<i>t</i> second line|https://q.example/?x=\"1\"]\n"));
}

TEST(chromium_bookmarks_empty_title_uses_the_url)
{
    TempDir dir;
    write_file(dir.path() / "Bookmarks",
        chromium_file(chromium_folder("bar", chromium_url("", "https://untitled.example/")), chromium_folder("o", ""), chromium_folder("s", "")));
    CHECK_EQ(imported_dump(bookmarks_html(chromium_source(dir.path()))),
        std::string("F[]\n  F[bar]\n    B[https://untitled.example/|https://untitled.example/]\n"));
}

TEST(chromium_bookmarks_folder_order_is_bar_other_synced)
{
    TempDir dir;
    write_file(dir.path() / "Bookmarks",
        chromium_file(chromium_folder("1bar", chromium_url("a", "https://a.example/")),
                      chromium_folder("2other", chromium_url("b", "https://b.example/")),
                      chromium_folder("3synced", chromium_url("c", "https://c.example/"))));
    CHECK_EQ(imported_dump(bookmarks_html(chromium_source(dir.path()))),
        std::string("F[]\n  F[1bar]\n    B[a|https://a.example/]\n  F[2other]\n    B[b|https://b.example/]\n  F[3synced]\n    B[c|https://c.example/]\n"));
}

TEST(chromium_bookmarks_missing_file_is_success_with_zero_items)
{
    TempDir dir;
    int count = 99;
    const std::string html = bookmarks_html(chromium_source(dir.path()), &count);
    CHECK_EQ(count, 0);
    CHECK_EQ(imported_dump(html), std::string("F[]\n")); // a valid, empty bookmark file
}

TEST(chromium_bookmarks_without_roots_gives_empty_file)
{
    TempDir dir;
    for (const char* body : {"{}", R"({"roots":5})", R"({"roots":{}})", R"({"roots":{"other":{"type":"url"}}})", "[]", R"({"roots":{"bookmark_bar":7}})"}) {
        write_file(dir.path() / "Bookmarks", body);
        int count = -1;
        std::string html;
        auto err = browser_bookmarks_as_html(chromium_source(dir.path()), &html, &count);
        if (err) orion_test::fail(std::string("unexpected error for: ") + body, __FILE__, __LINE__);
        CHECK_EQ(count, 0);
        CHECK_EQ(imported_dump(html), std::string("F[]\n"));
    }
}

TEST(chromium_bookmarks_invalid_json_is_an_error)
{
    TempDir dir;
    for (const char* body : {"not json", "{", R"({"roots":)", "\xff\xfe\x01garbage"}) {
        write_file(dir.path() / "Bookmarks", body);
        std::string html;
        int count = 0;
        auto err = browser_bookmarks_as_html(chromium_source(dir.path()), &html, &count);
        if (!err) orion_test::fail(std::string("accepted invalid JSON: ") + body, __FILE__, __LINE__);
    }
}

TEST(chromium_bookmarks_node_with_wrong_types_is_skipped)
{
    TempDir dir;
    write_file(dir.path() / "Bookmarks",
        R"({"roots":{"bookmark_bar":{"type":"folder","name":"bar","children":[1,"x",null,{"type":7},{"type":"url","name":5,"url":6},{"type":"url","name":"ok","url":"https://ok.example/"}]},"other":{"type":"folder","name":"o","children":"nope"}}})");
    int count = 0;
    CHECK_EQ(imported_dump(bookmarks_html(chromium_source(dir.path()), &count)), std::string("F[]\n  F[bar]\n    B[ok|https://ok.example/]\n"));
    CHECK_EQ(count, 1);
}

TEST(bookmarks_null_arguments_are_rejected)
{
    TempDir dir;
    std::string html;
    int count = 0;
    CHECK_ERR(browser_bookmarks_as_html(chromium_source(dir.path()), nullptr, &count));
    CHECK_ERR(browser_bookmarks_as_html(chromium_source(dir.path()), &html, nullptr));
}

TEST(chromium_bookmarks_large_file)
{
    TempDir dir;
    std::string children;
    for (int i = 0; i < 2000; i++) {
        if (i) children += ",";
        children += chromium_url("t" + std::to_string(i), "https://big.example/" + std::to_string(i));
    }
    write_file(dir.path() / "Bookmarks", chromium_file(chromium_folder("bar", children), chromium_folder("o", ""), chromium_folder("s", "")));
    int count = 0;
    bookmarks_html(chromium_source(dir.path()), &count);
    CHECK_EQ(count, 2000);
}

// ---- bookmarks: Firefox ------------------------------------------------------------------------

TEST(firefox_bookmarks_tree_and_import_back)
{
    TempDir dir;
    sql_exec(dir.path() / "places.sqlite", std::string(kPlacesSchema) + R"(
        INSERT INTO moz_places (id, url, title) VALUES
            (1, 'https://a.example/', 'A'), (2, 'https://b.example/', 'B'), (3, 'place:type=6&sort=14', 'smart'),
            (4, 'javascript:void(0)', 'js'), (5, 'https://c.example/', 'C <tag>'), (6, 'https://m.example/', 'Mobile one'),
            (7, 'https://u.example/', 'Unfiled one'), (8, 'https://t.example/', 'Tagged');
        INSERT INTO moz_bookmarks (id, type, fk, parent, position, title, guid) VALUES
            (10, 1, 1, 3, 0, 'A', 'g10'),
            (11, 2, NULL, 3, 1, 'Sub', 'g11'),
            (12, 1, 2, 11, 0, 'B', 'g12'),
            (13, 1, 3, 3, 2, 'smart', 'g13'),
            (14, 1, 4, 3, 3, 'js', 'g14'),
            (15, 3, NULL, 3, 4, NULL, 'g15'),
            (16, 1, 5, 2, 0, 'C <tag>', 'g16'),
            (17, 1, 6, 6, 0, 'Mobile one', 'g17'),
            (18, 1, 7, 5, 0, 'Unfiled one', 'g18'),
            (19, 1, 8, 4, 0, 'Tagged', 'g19'),
            (20, 2, NULL, 2, 1, 'Empty folder', 'g20');
    )");
    int count = 0;
    const std::string html = bookmarks_html(firefox_source(dir.path()), &count);
    CHECK_EQ(count, 5);
    CHECK_EQ(imported_dump(html), std::string(
        "F[]\n"
        "  F[Bookmarks Toolbar]\n"
        "    B[A|https://a.example/]\n"
        "    F[Sub]\n"
        "      B[B|https://b.example/]\n"
        "  F[Bookmarks Menu]\n"
        "    B[C <tag>|https://c.example/]\n"
        "  F[Other Bookmarks]\n"
        "    B[Unfiled one|https://u.example/]\n"
        "  F[Mobile Bookmarks]\n"
        "    B[Mobile one|https://m.example/]\n"));
}

TEST(firefox_bookmarks_order_follows_position_and_untitled_uses_url)
{
    TempDir dir;
    sql_exec(dir.path() / "places.sqlite", std::string(kPlacesSchema) + R"(
        INSERT INTO moz_places (id, url, title) VALUES (1, 'https://one.example/', 'one'), (2, 'https://two.example/', NULL), (3, 'https://three.example/', 'three');
        INSERT INTO moz_bookmarks (id, type, fk, parent, position, title, guid) VALUES
            (10, 1, 3, 3, 2, 'three', 'g10'),
            (11, 1, 1, 3, 0, 'one', 'g11'),
            (12, 1, 2, 3, 1, NULL, 'g12');
    )");
    CHECK_EQ(imported_dump(bookmarks_html(firefox_source(dir.path()))), std::string(
        "F[]\n  F[Bookmarks Toolbar]\n    B[one|https://one.example/]\n"
        "    B[https://two.example/|https://two.example/]\n    B[three|https://three.example/]\n"));
}

TEST(firefox_bookmarks_empty_database_gives_empty_file)
{
    TempDir dir;
    sql_exec(dir.path() / "places.sqlite", kPlacesSchema);
    int count = -1;
    const std::string html = bookmarks_html(firefox_source(dir.path()), &count);
    CHECK_EQ(count, 0);
    CHECK_EQ(imported_dump(html), std::string("F[]\n"));
}

TEST(firefox_bookmarks_missing_places_file_is_an_error)
{
    TempDir dir;
    std::string html;
    int count = 0;
    auto err = browser_bookmarks_as_html(firefox_source(dir.path()), &html, &count);
    CHECK_ERR(err);
    CHECK(err.code() == ErrorCode::not_found);
}

TEST(firefox_bookmarks_corrupt_or_wrong_database_is_an_error)
{
    TempDir dir;
    std::string html;
    int count = 0;
    write_file(dir.path() / "places.sqlite", std::string(5000, 'x')); // not a database
    CHECK_ERR(browser_bookmarks_as_html(firefox_source(dir.path()), &html, &count));
    fs::remove(dir.path() / "places.sqlite");
    sql_exec(dir.path() / "places.sqlite", "CREATE TABLE unrelated (a INTEGER);");
    CHECK_ERR(browser_bookmarks_as_html(firefox_source(dir.path()), &html, &count));
    fs::remove(dir.path() / "places.sqlite");
    write_file(dir.path() / "places.sqlite", ""); // empty file: opens as an empty database, but has no tables
    CHECK_ERR(browser_bookmarks_as_html(firefox_source(dir.path()), &html, &count));
}

TEST(firefox_bookmarks_leaves_original_untouched_and_removes_its_copy)
{
    TempDir dir;
    const fs::path places = dir.path() / "profile/places.sqlite";
    sql_exec(places, std::string(kPlacesSchema) + "INSERT INTO moz_places (id, url, title) VALUES (1, 'https://a.example/', 'A');"
        "INSERT INTO moz_bookmarks (id, type, fk, parent, position, title, guid) VALUES (10, 1, 1, 3, 0, 'A', 'g10');");
    const auto before_entries = dir.entries();
    const auto size_before = fs::file_size(places);
    bookmarks_html(firefox_source(dir.path() / "profile"));
    // The importer reads a copy in TMPDIR (which is `dir`); nothing may be left behind there.
    CHECK(dir.entries() == before_entries);
    CHECK_EQ(fs::file_size(places), size_before);
    CHECK(!fs::exists(dir.path() / "profile/places.sqlite-wal"));
}

TEST(firefox_bookmarks_reads_changes_that_are_only_in_the_wal_file)
{
    TempDir dir;
    const fs::path places = dir.path() / "places.sqlite";
    sql_exec(places, kPlacesSchema);
    // Keep a connection open so that new rows stay in places.sqlite-wal (as with a running Firefox).
    sqlite3* db = nullptr;
    CHECK(sqlite3_open(places.string().c_str(), &db) == SQLITE_OK);
    sqlite3_exec(db, "PRAGMA journal_mode=WAL; PRAGMA wal_autocheckpoint=0;", nullptr, nullptr, nullptr);
    sqlite3_exec(db,
        "INSERT INTO moz_places (id, url, title) VALUES (1, 'https://wal.example/', 'Only in WAL');"
        "INSERT INTO moz_bookmarks (id, type, fk, parent, position, title, guid) VALUES (10, 1, 1, 3, 0, 'Only in WAL', 'g10');",
        nullptr, nullptr, nullptr);
    CHECK(fs::exists(places.string() + "-wal"));
    int count = 0;
    bookmarks_html(firefox_source(dir.path()), &count);
    sqlite3_close(db);
    CHECK_EQ(count, 1);
}

// ---- history -----------------------------------------------------------------------------------

namespace {

constexpr int64_t kChromiumEpochOffset = 11644473600LL; // seconds from 1601 to 1970

std::vector<CreateHistoryEntryQuery>
history(const BrowserImportSource& source, int64_t since, size_t max, Error* err_out = nullptr)
{
    std::vector<CreateHistoryEntryQuery> entries;
    auto err = browser_history(source, since, max, &entries);
    if (err_out) *err_out = err;
    else if (err) orion_test::fail("browser_history failed: " + err.message(), __FILE__, __LINE__);
    return entries;
}

std::string
firefox_history_fixture()
{
    // last_visit_date is in microseconds since 1970.
    return R"(
        CREATE TABLE moz_places (id INTEGER PRIMARY KEY, url TEXT, title TEXT, hidden INTEGER DEFAULT 0, last_visit_date INTEGER);
        INSERT INTO moz_places (id, url, title, hidden, last_visit_date) VALUES
            (1, 'https://old.example/',    'Old',      0, 1000000000),
            (2, 'https://mid.example/',    'Middle',   0, 2000000000),
            (3, 'http://new.example/',     'New',      0, 3000000000),
            (4, 'https://hidden.example/', 'Hidden',   1, 3500000000),
            (5, 'about:preferences',       'Prefs',    0, 3600000000),
            (6, 'file:///tmp/a.html',      'Local',    0, 3700000000),
            (7, 'https://notitle.example/', NULL,      0, 2500000000),
            (8, 'https://never.example/',  'Never',    0, NULL),
            (9, 'ftp://ftp.example/',      'Ftp',      0, 3800000000);
    )";
}

} // namespace

TEST(history_firefox_filters_orders_and_converts_times)
{
    TempDir dir;
    sql_exec(dir.path() / "places.sqlite", firefox_history_fixture());
    auto entries = history(firefox_source(dir.path()), 0, 100);
    CHECK_EQ(entries.size(), static_cast<size_t>(4)); // old, mid, new, notitle: http(s) only, not hidden, visited
    if (entries.size() != 4) return;
    CHECK_EQ(std::string(entries[0].address), std::string("http://new.example/"));
    CHECK_EQ(entries[0].visited_at.value, static_cast<int64_t>(3000));
    CHECK_EQ(std::string(entries[0].website), std::string("New"));
    CHECK_EQ(std::string(entries[1].address), std::string("https://notitle.example/"));
    CHECK_EQ(std::string(entries[1].website), std::string()); // NULL title becomes empty
    CHECK_EQ(std::string(entries[2].address), std::string("https://mid.example/"));
    CHECK_EQ(std::string(entries[3].address), std::string("https://old.example/"));
    CHECK_EQ(entries[3].visited_at.value, static_cast<int64_t>(1000));
    for (const auto& e : entries) CHECK_EQ(e.profile_id.value, static_cast<int64_t>(0));
}

TEST(history_firefox_since_is_inclusive_and_max_entries_limits_newest_first)
{
    TempDir dir;
    sql_exec(dir.path() / "places.sqlite", firefox_history_fixture());
    auto since_mid = history(firefox_source(dir.path()), 2000, 100);
    CHECK_EQ(since_mid.size(), static_cast<size_t>(3)); // mid (exactly at since), notitle, new
    auto after_mid = history(firefox_source(dir.path()), 2001, 100);
    CHECK_EQ(after_mid.size(), static_cast<size_t>(2));
    auto limited = history(firefox_source(dir.path()), 0, 2);
    CHECK_EQ(limited.size(), static_cast<size_t>(2));
    if (limited.size() == 2) {
        CHECK_EQ(std::string(limited[0].address), std::string("http://new.example/"));
        CHECK_EQ(std::string(limited[1].address), std::string("https://notitle.example/"));
    }
    CHECK(history(firefox_source(dir.path()), 0, 0).empty());
    CHECK(history(firefox_source(dir.path()), 1000000, 100).empty()); // in the far future
}

TEST(history_firefox_negative_since_and_huge_max)
{
    TempDir dir;
    sql_exec(dir.path() / "places.sqlite", firefox_history_fixture());
    CHECK_EQ(history(firefox_source(dir.path()), -1000, 100).size(), static_cast<size_t>(4));
    CHECK_EQ(history(firefox_source(dir.path()), 0, static_cast<size_t>(1) << 40).size(), static_cast<size_t>(4));
}

TEST(history_chromium_converts_the_1601_epoch)
{
    TempDir dir;
    auto t = [](int64_t unix_seconds) { return std::to_string((unix_seconds + kChromiumEpochOffset) * 1000000); };
    sql_exec(dir.path() / "History",
        "CREATE TABLE urls (id INTEGER PRIMARY KEY, url TEXT, title TEXT, last_visit_time INTEGER, hidden INTEGER DEFAULT 0);"
        "INSERT INTO urls (url, title, last_visit_time, hidden) VALUES"
        " ('https://a.example/', 'A', " + t(1700000000) + ", 0),"
        " ('https://b.example/', 'B', " + t(1700000500) + ", 0),"
        " ('https://hidden.example/', 'H', " + t(1700001000) + ", 1),"
        " ('chrome://settings/', 'S', " + t(1700002000) + ", 0),"
        " ('https://c.example/', '', " + t(1600000000) + ", 0);");
    auto entries = history(chromium_source(dir.path()), 0, 100);
    CHECK_EQ(entries.size(), static_cast<size_t>(3));
    if (entries.size() != 3) return;
    CHECK_EQ(std::string(entries[0].address), std::string("https://b.example/"));
    CHECK_EQ(entries[0].visited_at.value, static_cast<int64_t>(1700000500));
    CHECK_EQ(entries[1].visited_at.value, static_cast<int64_t>(1700000000));
    CHECK_EQ(entries[2].visited_at.value, static_cast<int64_t>(1600000000));
    auto recent = history(chromium_source(dir.path()), 1700000000, 100);
    CHECK_EQ(recent.size(), static_cast<size_t>(2)); // since is inclusive
}

TEST(history_missing_file_is_success_and_appends_to_existing_entries)
{
    TempDir dir;
    std::vector<CreateHistoryEntryQuery> entries(2);
    CHECK_OK(browser_history(firefox_source(dir.path()), 0, 10, &entries));
    CHECK_OK(browser_history(chromium_source(dir.path()), 0, 10, &entries));
    CHECK_EQ(entries.size(), static_cast<size_t>(2));

    sql_exec(dir.path() / "places.sqlite", firefox_history_fixture());
    CHECK_OK(browser_history(firefox_source(dir.path()), 0, 10, &entries));
    CHECK_EQ(entries.size(), static_cast<size_t>(6)); // appended after the two that were already there
}

TEST(history_null_output_is_rejected)
{
    TempDir dir;
    CHECK_ERR(browser_history(firefox_source(dir.path()), 0, 10, nullptr));
}

TEST(history_corrupt_or_wrong_database_is_an_error)
{
    TempDir dir;
    write_file(dir.path() / "places.sqlite", std::string(4096, 'z'));
    Error err;
    history(firefox_source(dir.path()), 0, 10, &err);
    CHECK_ERR(err);

    sql_exec(dir.path() / "History", "CREATE TABLE other (a INTEGER);");
    history(chromium_source(dir.path()), 0, 10, &err);
    CHECK_ERR(err);
}

TEST(history_removes_its_database_copy)
{
    TempDir dir;
    sql_exec(dir.path() / "profile/places.sqlite", firefox_history_fixture());
    const auto before = dir.entries();
    history(firefox_source(dir.path() / "profile"), 0, 10);
    CHECK(dir.entries() == before);
}

TEST(history_cleans_up_the_copy_even_when_reading_fails)
{
    TempDir dir;
    write_file(dir.path() / "profile/places.sqlite", std::string(4096, 'z'));
    const auto before = dir.entries();
    Error err;
    history(firefox_source(dir.path() / "profile"), 0, 10, &err);
    CHECK_ERR(err);
    CHECK(dir.entries() == before);
}

// ---- bugs found (disabled, minimal reproductions) ----------------------------------------------

// Chromium: a title or URL containing "&" is written as is and read back as is, but an "&lt;" typed
// in a page title is turned into "<" on import. Same entity gap as the bookmark HTML importer.
TEST(chromium_title_with_literal_entity_survives_import)
{
    TempDir dir;
    write_file(dir.path() / "Bookmarks",
        chromium_file(chromium_folder("bar", chromium_url("a &lt; b", "https://e.example/")), chromium_folder("o", ""), chromium_folder("s", "")));
    CHECK_EQ(imported_dump(bookmarks_html(chromium_source(dir.path()))),
        std::string("F[]\n  F[bar]\n    B[a &lt; b|https://e.example/]\n"));
}
