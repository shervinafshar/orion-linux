#pragma once

// Pure selection logic for "Reopen All Windows from Last Session". Kept header-only and free of
// GTK/core dependencies so it can be unit tested without a display.

#include <algorithm>
#include <vector>

namespace orion {

// Returns the windows (in their original order) that should be reopened: remembered from the last
// session, still existing, not private, and without an open UI window. A window is never listed twice.
// Window must have `id`, `is_private`; `is_open(id)` tells whether a UI window already shows it.
template<typename Window, typename Id, typename IsOpenFn>
std::vector<Window>
select_last_session_windows_to_reopen(
    const std::vector<Window>& existing, const std::vector<Id>& remembered_ids, IsOpenFn is_open)
{
    std::vector<Window> result;
    for (const Window& window : existing) {
        if (window.is_private) continue;
        if (std::find(remembered_ids.begin(), remembered_ids.end(), window.id) == remembered_ids.end()) continue;
        if (is_open(window.id)) continue;
        bool already = std::any_of(result.begin(), result.end(), [&](const Window& w){ return w.id == window.id; });
        if (!already) result.push_back(window);
    }
    return result;
}

// Picks the windows to remember at startup: non-private windows that had a UI window when the last
// session ended.
template<typename Window>
std::vector<decltype(Window::id)>
select_last_session_window_ids(const std::vector<Window>& windows)
{
    std::vector<decltype(Window::id)> ids;
    for (const Window& window : windows) {
        if (!window.is_private && window.has_ui_window) ids.push_back(window.id);
    }
    return ids;
}

} // namespace orion
