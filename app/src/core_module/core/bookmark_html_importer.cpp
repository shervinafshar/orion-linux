#include "bookmark_html_importer.h"

#include <memory>
#include <map>
#include <format>
#include <regex>
#include <cctype>
#include <deque>
#include <string_view>

#include <common/src/string_util.h>
#include <core/html_entities.h>

namespace orion {

namespace {

bool
iequals(const std::string& a, const char* b)
{
    const std::string_view bv(b);
    if (a.size() != bv.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); i++) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(bv[i]))) {
            return false;
        }
    }
    return true;
}

bool
istarts_with(const std::string& a, const char* prefix)
{
    const std::string_view pv(prefix);
    return a.size() >= pv.size() && iequals(a.substr(0, pv.size()), prefix);
}

// True when a "<dt", "<dl" or "</dl" tag (any case) starts at pos.
bool
starts_item_tag(const std::string& s, size_t pos)
{
    const char* tags[] = { "<dt", "<dl", "</dl" };
    for (const char* tag : tags) {
        const size_t n = std::string_view(tag).size();
        if (s.size() >= pos + n && iequals(s.substr(pos, n), tag)) {
            const char next = pos + n < s.size() ? s[pos + n] : '>';
            return !std::isalnum(static_cast<unsigned char>(next));
        }
    }
    return false;
}

// Splits the file into lines and also starts a new line at every <DT>, <DL> and </DL> tag,
// so a file with several items on one line (minified) is read like a regular one.
std::deque<std::string>
split_into_items(const std::string& html)
{
    std::deque<std::string> items;
    std::string current;
    bool has_content = false;
    for (size_t i = 0; i < html.size(); i++) {
        const char c = html[i];
        if (c == '\n') {
            items.push_back(std::move(current));
            current.clear();
            has_content = false;
            continue;
        }
        if (c == '<' && has_content && starts_item_tag(html, i)) {
            items.push_back(std::move(current));
            current.clear();
        }
        if (!std::isspace(static_cast<unsigned char>(c))) {
            has_content = true;
        }
        current += c;
    }
    items.push_back(std::move(current));
    return items;
}

} // namespace

class BookmarkHtmlImporterImpl : public BookmarkHtmlImporter {
public:
    ~BookmarkHtmlImporterImpl() override = default;
    Error import_bookmarks_from_html(const std::string& html, BookmarkItemDto* out_root_item) override;

private:
    std::function<std::string(const std::string&)> m_unescape_html_text_fn;
    std::function<std::string(const std::string&)> m_unescape_uri_fn;

    friend std::shared_ptr<BookmarkHtmlImporter> BookmarkHtmlImporter::create();
};

std::shared_ptr<BookmarkHtmlImporter>
BookmarkHtmlImporter::create()
{
    auto importer = std::make_shared<BookmarkHtmlImporterImpl>();

    importer->m_unescape_html_text_fn = [](const std::string& text) {
        return html_unescape(text);
    };

    importer->m_unescape_uri_fn = [](const std::string& uri) {
        // "%22" is a valid part of a URL and is kept as is; a quote is written as &quot;
        return html_unescape(uri);
    };

    return importer;
}

Error
BookmarkHtmlImporterImpl::import_bookmarks_from_html(
    const std::string& html, BookmarkItemDto* out_root_item)
{
    RAISE_CHECK(out_root_item);

    // <DT>                      Definition Term (begins a new bookmark item or folder item)
    // <DL><p>                   Definition List (starts a container for folder's contents)
    // <H3>                      Folder title
    // ADD_DATE                  Unix timestamp of when the bookmark or folder was created
    // LAST_MODIFIED             Unix timestamp of when the bookmark or folder was last modified
    // PERSONAL_TOOLBAR_FOLDER   Bookmarks Toolbar (folder)
    // PERSONAL_UNFILED_FOLDER   Other Bookmarks (folder)
    
    const std::regex folder_name_regex(R"(<DT>[^<]*<H3[^>]*>([^<]*)</H3>)", std::regex::icase);
    const std::regex bookmark_regex(R"zzz(<DT>[^<]*<A\s+[^>]*HREF="([^"]*)"[^>]*>([^<]*)</A>)zzz", std::regex::icase);

    std::deque<std::string> lines = split_into_items(html);
    int line_num = 0;
    bool header_found = false;
    std::map<BookmarkItemDto*, BookmarkItemDto*> parent_map; // child -> parent
    BookmarkItemDto* current_item = out_root_item;

    current_item->type = BookmarkItemType::folder; // root is a (virtual) folder
    current_item->folder = BookmarkFolderDto{
        .name = "",
        .type = BookmarkFolderType::normal,
    };

    for (auto& line : lines) {
        line_num++;
        orion::str::trim(&line);

        if (line.empty()) {
            continue;
        }

        if (istarts_with(line, "<!DOCTYPE NETSCAPE-Bookmark-file-1>")) {
            header_found = true;
            continue;
        }

        if (!header_found) {
            continue;
        }

        // <HTML> tag may be present but we do not require it

        std::smatch match{};

        if (std::regex_search(line, match, folder_name_regex)) {
            if (match.size() != 2) {
                RAISE(ErrorCode::assert, "unexpected regex match size %zu instead of %zu at line %d",
                    match.size(), 2, line_num);
            }

            std::string name = m_unescape_html_text_fn(match[1].str());

            current_item->children.push_back(BookmarkItemDto{
                .folder = BookmarkFolderDto{
                    .name = name,
                },
                .type = BookmarkItemType::folder,
            });
            auto parent = current_item;
            current_item = &current_item->children.back();
            parent_map[current_item] = parent;
            continue;
        }

        if (iequals(line, "<DL><p>") || iequals(line, "<DL>")) {
            continue;
        }

        if (std::regex_search(line, match, bookmark_regex)) {
            if (match.size() != 3) {
                RAISE(ErrorCode::assert, "unexpected regex match size %zu instead of %zu at line %d",
                    match.size(), 3, line_num);
            }

            std::string url = m_unescape_uri_fn(match[1].str());
            std::string name = m_unescape_html_text_fn(match[2].str());

            current_item->children.push_back(BookmarkItemDto{
                .bookmark = BookmarkDto{
                    .name = name,
                    .address = url,
                },
                .type = BookmarkItemType::bookmark,
            });
            continue;
        }

        if (iequals(line, "</DL><p>") || iequals(line, "</DL>")) {
            // Current folder item is finished

            // This check would break Chrome/Firefox bookmark import:
            // if (current_item == out_root_item) {
            //     RAISE(ErrorCode::assert, "unexpected closing </DL> tag at line %d", line_num);
            // }

            // Move up to the parent folder
            auto it = parent_map.find(current_item);
            if (it == parent_map.end()) {
                // This check would break Chrome/Firefox bookmark import:
                //RAISE(ErrorCode::assert, "parent folder not found for current folder at line %d", line_num);
                current_item = out_root_item; 
            } else {
                current_item = it->second;
            }
            continue;
        }

        // Ignore </HTML> possibly marking the end of the file
    }
    SUCCEED();
}

} // namespace orion