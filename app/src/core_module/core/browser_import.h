#pragma once

#include <string>
#include <vector>

#include <common/src/error.h>
#include <core/dto/history_entry_dto.h>

namespace orion {

// A browser profile on this computer whose bookmarks, history and passwords can be
// imported.
struct BrowserImportSource {
    enum class Kind { firefox, chromium };
    Kind kind = Kind::firefox;
    std::string browser_name;  // "Mozilla Firefox", "Google Chrome", ...
    std::string profile_name;  // "default-release", "Default", "Profile 1", ...
    std::string profile_dir;   // absolute path
};

// Firefox (native, Snap, Flatpak) and Chromium-family browsers (Chrome,
// Chromium, Brave, Edge, Vivaldi; native, Snap, Flatpak) under home_dir.
std::vector<BrowserImportSource> find_browser_import_sources(const std::string& home_dir);

// The source's bookmarks as a Netscape bookmark file, the format
// CoreApi::import_bookmarks_from_html reads. The browser's own top-level
// folders (toolbar, menu, other) become folders. count gets the number of
// bookmarks.
Error browser_bookmarks_as_html(const BrowserImportSource& source, std::string* html, int* count);

// Pages visited since since_unix_seconds, newest first, at most max_entries,
// one entry per page at its last visit. website holds the page title.
Error browser_history(
    const BrowserImportSource& source, int64_t since_unix_seconds, size_t max_entries,
    std::vector<CreateHistoryEntryQuery>* entries);

} // namespace orion
