#define ENABLE_VERBOSE_LOGS 0

#include "action_internal.h"
#include "util/action_util.h"
#include "util/compatibility_mode.h"
#include "util/container_util.h"
#include "util/data_util.h"
#include "util/dialog_util.h"
#include "util/favorites_util.h"
#include "util/file_util.h"
#include "util/html_description_util.h"
#include "util/menu_util.h"
#include "util/profile_manager.h"
#include "util/ref_util.h"
#include "util/text_util.h"
#include "window/main_window/main_window.h"
#include "window/manage_containers_dialog.h"
#include "window/orion_webview_tabview_widgets/scripts/orion_internals_scripts.h"
#include <adwaita.h>
#include <common/src/log.h>
#include <common/src/ptr_util.h>
#include <common/src/string_util.h>
#include <common/src/time_util.h>
#include <common/src/uuid.h>
#include <core/downloader.h>
#include <core/settings.h>

namespace orion::gtk::main_window {

void
new_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    OrionWebviewTabView* tab_view = main_window_get_webview_tab_view(win);
    orion_webview_tab_view_new_tab(tab_view);
}

void
new_tab_in_container(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    OrionWebviewTabView* tab_view = main_window_get_webview_tab_view(win);
    orion_webview_tab_view_new_tab_with_uri(tab_view, "orion://newtab/", {
        .focus_address_entry = true,
        .autoselect = true,
        .ignore_when_opening_setting = true,
        .container_id = g_variant_get_int64(parameter),
    });
}

// Parameter (xx): tab id, target container id. A web view cannot change its
// cookie jar, so this opens the tab's page in a new tab in the target
// container, next to the old one, then closes the old tab.
void
reopen_tab_in_container(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    TabId tab_id{};
    int64_t container_id = 0;
    g_variant_get(parameter, "(xx)", &tab_id.value, &container_id);

    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
    AdwTabPage* page = orion_webview_tab_view_get_page_with_tab_id(view, tab_id);
    if (!page) return;
    OrionWebviewTabContainer* container = ORION_WEBVIEW_TAB_CONTAINER(adw_tab_page_get_child(page));
    std::string uri = orion_webview_tab_container_get_uri(container).uri();
    if (uri.empty()) uri = "orion://newtab/";

    CreateTabQuery query{};
    query.window_id = main_window_get_window_id(win);
    query.uri = uri;
    query.seq_num = orion_webview_tab_container_get_seq_num(container); // placed right after the old tab
    query.parent_tab_id = orion_webview_tab_container_get_parent_id(container);
    query.container_id = container_id;

    WeakRefWrapper win_weak(win);
    global_core_api->create_tab(query, [win_weak, tab_id](CreateTabReply reply){
        VERIFY_LOG(reply.err);
        auto win_strong = win_weak.lock();
        if (!win_strong) return;
        MainWindow* win = MAIN_WINDOW(win_strong.get());
        main_window_autoselect_next_created_tab_with_id(win, reply.id);
        // This reply comes before the tab change reaches the tab view. Close
        // the old tab a moment later, so it is never the window's last tab.
        struct ReopenData { WeakRefWrapper win; TabId old_id; TabId new_id; };
        auto* data = new ReopenData{WeakRefWrapper(win), tab_id, reply.id};
        g_timeout_add_once(300, [](gpointer user_data){
            std::unique_ptr<ReopenData> data(static_cast<ReopenData*>(user_data));
            auto win_strong = data->win.lock();
            if (!win_strong) return;
            MainWindow* win = MAIN_WINDOW(win_strong.get());
            gtk_widget_activate_action(GTK_WIDGET(win), "win.close-tab", "x", data->old_id.value);
            // Closing selects a neighbour; select the reopened tab instead.
            OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
            if (AdwTabPage* page = orion_webview_tab_view_get_page_with_tab_id(view, data->new_id)) {
                adw_tab_view_set_selected_page(orion_webview_tab_view_get_actual_view(view), page);
            }
        }, data);
    });
}

// Parameter: tab id. Adds "always open this tab's site in its container",
// or removes that rule when it is already set.
void
toggle_site_container_rule(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    TabId tab_id{g_variant_get_int64(parameter)};
    OrionWebviewTabContent* content = main_window_get_orion_webview_tab_content_by_tab_id(win, tab_id);
    if (!content) return;
    int64_t container_id = orion_webview_tab_content_get_container_id(content);
    std::string authority = orion_webview_tab_content_get_uri(content).authority();
    if (container_id <= 0 || authority.empty()) return;
    ProfileId profile_id = main_window_get_current_profile_id(win);
    orion::containers::with_rules(profile_id, [profile_id, authority, container_id](){
        bool has_rule = orion::containers::rule_for_authority(profile_id, authority) == container_id;
        orion::containers::set_rule(profile_id, authority, has_rule ? -1 : container_id);
    });
}

void
manage_containers(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    adw_dialog_present(manage_containers_dialog_new(), GTK_WIDGET(win));
}

void
command_bar_new_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_show_command_bar(win, "", false);
}

void
command_bar(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_show_command_bar(win, "", true);
}

void
new_private_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ProfileId profile_id = main_window_get_current_profile_id(win);
    orion::profile::open_new_window(profile_id, profile::FocusMode::no, orion::PrivateMode::yes);
}

void
new_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ProfileId profile_id = main_window_get_current_profile_id(win);
    orion::profile::open_new_window(profile_id, profile::FocusMode::no, orion::PrivateMode::no);
}

void
new_focus_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ProfileId profile_id = main_window_get_current_profile_id(win);
    orion::profile::open_new_window(profile_id, profile::FocusMode::yes, orion::PrivateMode::no);
}

void
new_private_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ProfileId profile_id = main_window_get_current_profile_id(win);
    orion::profile::open_new_window(profile_id, profile::FocusMode::no, orion::PrivateMode::yes);
}

static void
on_open_file_ready(GObject* source_object, GAsyncResult* result, gpointer data)
{
	orion::log_info("on_open_file_ready()");

	GError* error_ptr = NULL;

	GFile* file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source_object), result, &error_ptr);

	if (error_ptr != NULL) {
		if (error_ptr->code == GTK_DIALOG_ERROR_DISMISSED) {
			orion::log_info("on_open_file_ready: user dismissed the dialog by clicking Cancel button");
		}
		orion::log_error("on_open_file_ready: failed to open file: %s (GError code %d)", error_ptr->message, error_ptr->code);
		g_error_free(error_ptr);
	}

	if (file != NULL) {
		orion::log_info("on_open_file_ready: %s", g_file_peek_path(file));
		g_object_unref(file);
	}
}

void
open_file(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
	auto file_dialog = gtk_file_dialog_new(); // file chooser
	gtk_file_dialog_open(file_dialog, GTK_WINDOW(win), NULL, on_open_file_ready, NULL);
	g_object_unref(file_dialog);
}

void
edit_window_group_internal(orion::WindowId window_id, MainWindow* win, bool delete_window_on_cancel)
{
	// we have to popdown Window List Popover before popping up Save Window popover,
	// the UI would break otherwise
    main_window_popdown_all_popovers(win);

    orion::gtk::WeakRefWrapper win_weak(win);

    global_core_api->get_windows({window_id},
        [win_weak,window_id,delete_window_on_cancel](orion::GetWindowsReply reply){

        VERIFY_LOG(reply.err);

        if (reply.windows.empty()) {
            orion::log_error("edit_current_window_group_internal: could not find window with id %ld", window_id.value);
            return;
        }
        orion::WindowDto window = reply.windows.at(0);

        if (window.is_private) {
            orion::log_warning("edit_current_window_group_internal: private window cannot be saved or edited");
            return;
        }
        
        auto win_strong = win_weak.lock();
        if (!win_strong) return;
        MainWindow* win = MAIN_WINDOW(win_strong.get());

        SaveWindowPopover* popover = main_window_on_save_window(win);
        
        save_window_popover_set_name(popover, window.name.c_str());
        save_window_popover_select_name(popover);
        save_window_popover_set_icon_name(popover, window.icon_name.c_str());
        save_window_popover_set_keyboard_shortcut(popover, window.keyboard_shortcut.c_str());
        save_window_popover_set_window_id(popover, window_id);
        save_window_popover_set_delete_window_on_cancel(popover, delete_window_on_cancel);
    });
}

void
edit_window_group(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    orion::WindowId window_id = static_cast<orion::WindowId>(g_variant_get_int64(parameter));
    edit_window_group_internal(window_id, win, false);
}

void
edit_current_window_group(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    orion::WindowId window_id = main_window_get_window_id(win);
    edit_window_group_internal(window_id, win, false);
}

void
close_current_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    gtk_window_close(GTK_WINDOW(win));
}

void
close_all_windows(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_close_all_windows(win);
}

void
close_current_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    AdwTabView* view = orion_webview_tab_view_get_actual_view(main_window_get_webview_tab_view(win));
    AdwTabPage* page = adw_tab_view_get_selected_page(view);
    if(!page) return;
    adw_tab_view_close_page(view, page);
}

void
close_current_tab_tree(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    TabId tab_id = main_window_get_current_tab_id(win);
    ProfileId profile_id = main_window_get_current_profile_id(win);
    WindowId window_id = main_window_get_window_id(win);
    close_tab_tracking_recent_internal(tab_id, profile_id, window_id, TabType::tree);
}

static void
on_save_page_ready(GObject* source_object, GAsyncResult* result, gpointer data)
{
	orion::log_info("on_save_page_ready()");

	GError* error_ptr = NULL;

	GFile* file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source_object), result, &error_ptr);

	if (error_ptr != NULL) {
		if (error_ptr->code == GTK_DIALOG_ERROR_DISMISSED) {
			orion::log_info("on_save_page_ready: user dismissed the dialog by clicking Cancel button");
		}
		orion::log_error("on_save_page_ready: failed to save file: %s (GError code %d)", error_ptr->message, error_ptr->code);
		g_error_free(error_ptr);
	}

	if (file != NULL) {
		orion::log_info("on_save_page_ready: %s", g_file_peek_path(file));
		g_object_unref(file);
	}
}

void
save_page(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
	auto file_dialog = gtk_file_dialog_new();
	gtk_file_dialog_save(file_dialog, GTK_WINDOW(win), NULL, on_save_page_ready, NULL);
	g_object_unref(file_dialog);
}


} // namespace orion::gtk::main_window
