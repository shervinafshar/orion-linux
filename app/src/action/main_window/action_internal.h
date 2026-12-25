#pragma once

// Shared includes and cross-file helpers for the action_*.cpp files.
// action.cpp was split by domain; code was moved, not changed.

#include "action.h"

#include <functional>
#include <string>
#include <vector>

namespace orion::gtk::main_window {

// Helpers defined in one action_*.cpp and used by several. They were `static`
// in the single action.cpp; they are not part of the public action.h API.
void close_tab_tracking_recent_internal(TabId tab_id, ProfileId profile_id, WindowId window_id, TabType type, std::function<void(Error)> done_cb = nullptr);
void open_window_in_separate_window_internal(WindowId window_id, std::function<void(MainWindow*)> cb = nullptr);
void switch_to_tab_internal(MainWindow* win, TabId tab_id);
void open_uri_in_new_window_internal(const std::string& uri, MainWindow* win);
void open_uri_in_preview_window_internal(const std::string& uri, double native_x, double native_y, MainWindow* win);
void suspend_tabs_internal(MainWindow* win, const std::vector<TabId>& tab_ids);
void close_window_internal(WindowId window_id);
void open_window_in_separate_window_or_switch_to_existing_internal(WindowId window_id, std::function<void(MainWindow*)> cb = nullptr);
void open_recently_closed_tab_internal(MainWindow* win, RecentlyClosedTabId tab_id);
void open_recently_closed_window_internal(MainWindow* win, RecentlyClosedWindowId window_id);
void edit_window_group_internal(orion::WindowId window_id, MainWindow* win, bool delete_window_on_cancel);
void import_passwords_csv_file_internal(MainWindow* main_window, bool show_passwords_button);

} // namespace orion::gtk::main_window
