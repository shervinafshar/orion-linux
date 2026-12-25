#pragma once

// Shared includes and cross-file helpers for the action_*.cpp files.
// action.cpp was split by domain; code was moved, not changed.

#include "action.h"

#include <iostream>
#include <filesystem>
#include <adwaita.h>
#include <gtk/gtkunixprint.h>
#include <glib/gi18n.h>
#include <regex>
#include <rfl.hpp>

#include <common/src/log.h>
#include <core/settings.h>
#include <common/src/string_util.h>
#include <core/downloader.h>
#include <common/src/time_util.h>
#include <common/src/uuid.h>
#include <common/src/ptr_util.h>

#include "util/data_util.h"
#include "util/favorites_util.h"
#include "util/ref_util.h"
#include "util/html_description_util.h"
#include "util/menu_util.h"
#include "util/dialog_util.h"
#include "util/action_util.h"
#include "util/file_util.h"
#include "util/text_util.h"
#include "util/compatibility_mode.h"
#include "util/profile_manager.h"

#include "window/main_window/main_window.h"
#include "window/main_window/js_sidebar/js_sidebar.h"
#include "window/main_window/header/bookmarks_bar.h"

#include "window/about_dialog.h"
#include "window/reset_orion_dialog.h"
#include "window/settings_dialog.h"
#include "window/manage_containers_dialog.h"
#include "util/container_util.h"
#include "window/check_for_updates_dialog.h"
#include "window/settings_for_website_dialog.h"
#include "window/bookmarks_dialog.h"
#include "window/get_orion_plus_dialog.h"
#include "window/profile_dialog.h"
#include "window/popular_extensions_dialog.h"
#include "window/install_site_as_app_dialog.h"
#include "window/add_bookmark_dialog.h"
#include "window/add_bookmarks_for_tabs_dialog.h"
#include "window/clear_history_dialog.h"
#include "window/import_from_url_dialog.h"
#include "window/customize_toolbar_dialog.h"
#include "window/low_power_mode_dialog.h"
#include "window/programmable_button_popover.h"
#include "window/edit_bookmark_dialog.h"
#include "window/import_from_browser_dialog.h"
#include "window/import_from_extension_dialog.h"
#include "window/edit_password_dialog.h"
#include "window/summary_unavailable_dialog.h"
#include "window/export_profile_data_dialog.h"
#include "window/import_profile_data_dialog.h"
#include "window/import_csv_passwords_dialog.h"
#include "window/delete_csv_passwords_dialog.h"
#include "window/add_search_engine_dialog.h"
#include "window/quit_orion_dialog.h"
#include "window/main_window/sidebar/sidebar.h"
#include "window/downloads_dialog.h"
#include "window/import_html_bookmarks_dialog.h"

#include "window/page_tweaks_popover.h"

#include "data_item/bookmarks_columnview_item.h"
#include "data_item/history_columnview_item.h"
#include "data_item/reading_list_columnview_item.h"
#include "data_item/profiles_columnview_item.h"

#include "window/editable_cell_widget/orion_editable_cell_entry.h"

#include "window/orion_webview_tabview_widgets/orion_webview_tab_content.h"
#include "window/orion_webview_tabview_widgets/orion_webview_tab_container.h"
#include "window/orion_webview_tabview_widgets/scripts/orion_internals_scripts.h"
#include "window/orion_webview_tabview_widgets/orion_webview_preview_window.h"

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
