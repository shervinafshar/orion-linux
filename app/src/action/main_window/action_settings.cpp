#define ENABLE_VERBOSE_LOGS 0

#include "action_internal.h"
#include "window/bookmarks_dialog.h"
#include "window/editable_cell_widget/orion_editable_cell_entry.h"
#include <adwaita.h>
#include <common/src/defer.h>
#include <glib/gi18n.h>

namespace orion::gtk::main_window {

static void
on_clear_reading_list_confirmation(AdwAlertDialog* self, gchar* response, gpointer user_data)
{
	orion::log_debug("on_clear_reading_list_confirmation: %s", response);
    if(strcmp(response, "clear") == 0)
    {
        orion::GetReadingListEntryIdsQuery query{};
        query.profile_id = main_window_get_current_profile_id(MAIN_WINDOW(user_data));
        query.added_after = UnixTimeUtc64(std::numeric_limits<int64_t>::min());
        query.added_before = orion::UnixTimeUtc64Max;
        global_core_api->get_reading_list_entry_ids(query, [](orion::GetReadingListEntryIdsReply reply){
            VERIFY_LOG(reply.err);
            global_core_api->delete_reading_list_entries(reply.ids, [](orion::Error err){VERIFY_LOG(err);});
        });
    }
}

void
reading_list_clear_all_items(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    AdwDialog* dialog = adw_alert_dialog_new(NULL, NULL);

	adw_alert_dialog_format_body_markup(
		ADW_ALERT_DIALOG(dialog),
		_("<b>Are you sure you want to clear your Reading List?</b>\n\nAll items in your Reading List will be removed.")
    );

	adw_alert_dialog_add_responses(
		ADW_ALERT_DIALOG(dialog),
		"cancel", _("C_ancel"),
		"clear", _("_Clear"),
		NULL
    );

	adw_alert_dialog_set_response_appearance(
		ADW_ALERT_DIALOG(dialog),
		"clear",
		ADW_RESPONSE_DESTRUCTIVE
    );

	adw_alert_dialog_set_default_response(ADW_ALERT_DIALOG(dialog), "clear");
	adw_alert_dialog_set_close_response(ADW_ALERT_DIALOG(dialog), "cancel");

	g_signal_connect(dialog, "response", G_CALLBACK(on_clear_reading_list_confirmation), win);
	adw_dialog_present(dialog, GTK_WIDGET(win));

	// popping down the popover is crucial to be able to receive the "response" signal
    main_window_popdown_all_popovers(win);
}

void
open_reading_list_bookmarks(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    BookmarksDialog* dialog = BOOKMARKS_DIALOG(bookmarks_dialog_new());
    bookmarks_dialog_sidebar_select(dialog, 2);
    adw_dialog_present(ADW_DIALOG(dialog), GTK_WIDGET(win));
}

void
sidebar_rename_bookmark(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    //relies on the exact structure of the widgets inside the columnview
    GtkWidget* box = main_window_get_last_right_clicked_widget(MAIN_WINDOW(win));
    OrionEditableCellEntry* entry = ORION_EDITABLE_CELL_ENTRY(gtk_widget_get_last_child(box));
    orion_editable_cell_entry_set_editable(entry,true);
    gtk_widget_grab_focus(GTK_WIDGET(entry));
}

void
show_tab_preview_on_hover(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    GVariant* state = g_action_get_state(G_ACTION(self));
    defer([state]{ g_variant_unref(state); });
    if(!!g_variant_get_boolean(state) == !!g_variant_get_boolean(parameter)) return;

    global_core_api->set_setting(
        main_window_get_current_profile_id(win), orion::settings::tabs::show_tab_preview_on_hover,
        g_variant_get_boolean(parameter), [](orion::SetSettingReply<bool> reply){
            VERIFY_LOG(reply.err);
        });
}

void
tab_switch_order(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    size_t len;
    const char* parameter_string = g_variant_get_string(parameter, &len);
    char* end;
    int val = strtol(parameter_string, &end, 10);
    if((size_t)(end-parameter_string)!=len)
    {
        orion::log_debug("programming error: tab_switch_order action got passed a bad string: \"%s\"", parameter_string);
        return;
    }
    orion::settings::TabSwitchOrder order = orion::settings::TabSwitchOrder(val);
    global_core_api->set_setting(main_window_get_current_profile_id(win), orion::settings::tabs::tab_switch_order, 
        order, [](orion::SetSettingReply<orion::settings::TabSwitchOrder> reply){
            VERIFY_LOG(reply.err);
        });
}

void
show_tab_switcher(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    global_core_api->set_setting(main_window_get_current_profile_id(win), orion::settings::tabs::use_tab_switcher_ui_for_ctrl_tab, 
        g_variant_get_boolean(parameter), [](orion::SetSettingReply<bool> reply){
            VERIFY_LOG(reply.err);
        });
}

void
show_nested_tabs(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    GVariant* state = g_action_get_state(G_ACTION(self));
    defer([state]{ g_variant_unref(state); });

    global_core_api->set_setting(
        main_window_get_current_profile_id(win), orion::settings::tabs::show_nested_vertical_tabs,
        !g_variant_get_boolean(state), [](orion::SetSettingReply<bool> reply){
            VERIFY_LOG(reply.err);
        });
}

void
open_new_tab_next_to_current_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    GVariant* state = g_action_get_state(G_ACTION(self));
    defer([state]{ g_variant_unref(state); });

    global_core_api->set_setting(
        main_window_get_current_profile_id(win), orion::settings::tabs::open_new_tab_next_to_current_tab,
        !g_variant_get_boolean(state), [](orion::SetSettingReply<bool> reply){
            VERIFY_LOG(reply.err);
        });
}

void
show_favicons_inside_tabs(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    GVariant* state = g_action_get_state(G_ACTION(self));
    defer([state]{ g_variant_unref(state); });

    global_core_api->set_setting(
        main_window_get_current_profile_id(win), orion::settings::tabs::show_favicons_inside_tabs,
        !g_variant_get_boolean(state), [](orion::SetSettingReply<bool> reply){
            VERIFY_LOG(reply.err);
        });
}

void
always_show_website_titles_in_tabs(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    GVariant* state = g_action_get_state(G_ACTION(self));
    defer([state]{ g_variant_unref(state); });

    global_core_api->set_setting(
        main_window_get_current_profile_id(win), orion::settings::tabs::always_show_website_titles_in_tabs,
        !g_variant_get_boolean(state), [](orion::SetSettingReply<bool> reply){
            VERIFY_LOG(reply.err);
        });
}


void
when_opening_link_in_new_tab_make_it_active(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ProfileId profile_id = main_window_get_current_profile_id(win);

    GVariant* state = g_action_get_state(G_ACTION(self));
    defer([state]{ g_variant_unref(state); });

    global_core_api->set_setting(
        profile_id, orion::settings::tabs::when_opening_link_in_new_tab_make_it_active,
        !g_variant_get_boolean(state), [](orion::SetSettingReply<bool> reply){
            VERIFY_LOG(reply.err);
        }
    );
}


void
open_recently_closed_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    auto tab_id = RecentlyClosedTabId(g_variant_get_int64(parameter));
    open_recently_closed_tab_internal(win, tab_id);
}

void
open_recently_closed_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    auto window_id = RecentlyClosedWindowId(g_variant_get_int64(parameter));
    open_recently_closed_window_internal(win, window_id);
}

void
auto_show_sidebar(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    WeakRefWrapper win_weak(win);
    ProfileId profile_id = main_window_get_current_profile_id(win);

    GVariant* state = g_action_get_state(G_ACTION(self));
    defer([state]{ g_variant_unref(state); });

    global_core_api->set_setting(
        profile_id, orion::settings::appearance::auto_show_sidebar,
        !g_variant_get_boolean(state), [win_weak](orion::SetSettingReply<bool> reply){
            VERIFY_LOG(reply.err);

            auto win_strong = win_weak.lock();
            if (!win_strong) return;
            MainWindow* win = MAIN_WINDOW(win_strong.get());

            main_window_set_show_sidebar_setting(win, !reply.new_value);
        }
    );
}

void
auto_show_sidebar_in_fullscreen(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    WeakRefWrapper win_weak(win);
    ProfileId profile_id = main_window_get_current_profile_id(win);

    GVariant* state = g_action_get_state(G_ACTION(self));
    defer([state]{ g_variant_unref(state); });

    global_core_api->set_setting(
        profile_id, orion::settings::appearance::auto_show_sidebar_in_fullscreen,
        !g_variant_get_boolean(state), [win_weak](orion::SetSettingReply<bool> reply){
            VERIFY_LOG(reply.err);
        }
    );
}

//-------------------------------------------------------------------------
// Settings dialog
//-------------------------------------------------------------------------

void
share_crash_reports_setting(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    int32_t val = g_variant_get_int32(parameter);
    auto weak_ref = orion::gtk::WeakRefWrapper(self);
    global_core_api->set_setting(main_window_get_current_profile_id(win), orion::settings::privacy::share_crash_reports, 
        orion::settings::ShareCrashReports(val), [weak_ref](orion::SetSettingReply<orion::settings::ShareCrashReports> reply){
            VERIFY_LOG(reply.err);
            auto ref = weak_ref.lock();
            if (!ref) {
                return;
            }
            GAction* action = G_ACTION(ref.get());
            GVariant* var = g_variant_new_int32((int32_t)reply.new_value);
            g_action_change_state(action, var);
        });
}

void
app_icon_setting(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    std::string val = g_variant_get_string(parameter, NULL);
    auto weak_ref = orion::gtk::WeakRefWrapper(self);
    global_core_api->set_setting(main_window_get_current_profile_id(win), orion::settings::appearance::app_icon, 
        val, [weak_ref](orion::SetSettingReply<std::string> reply){
            VERIFY_LOG(reply.err);
            auto ref = weak_ref.lock();
            if (!ref) {
                return;
            }
            GAction* action = G_ACTION(ref.get());
            GVariant* var = g_variant_new_string(reply.new_value.c_str());
            g_action_change_state(action, var);
        });
}

void
tab_layout_setting(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    const char* string = g_variant_get_string(parameter, NULL);
    int32_t val = 0;
    if(strcmp(string, "standard")==0)
    {
        val = 1;
    }
    else if(strcmp(string, "compact")==0)
    {
        val = 2;
    }
    else if(strcmp(string, "vertical")==0)
    {
        val = 3;
    }

    ProfileId profile_id = main_window_get_current_profile_id(win);
    settings::TabLayout tab_layout = settings::TabLayout(val);
    WeakRefWrapper win_weak(win);

    if(val)
    {
        global_core_api->set_setting(profile_id, settings::tabs::tab_layout, tab_layout,
            [profile_id,win_weak](SetSettingReply<settings::TabLayout> reply){
                VERIFY_LOG(reply.err);

                auto old_layout = reply.old_value;
                auto new_layout = reply.new_value;

                auto win_strong = win_weak.lock();
                if (!win_strong) return;
                MainWindow* win = MAIN_WINDOW(win_strong.get());

                if (old_layout == settings::TabLayout::vertical && new_layout != settings::TabLayout::vertical) {
                    // When switching away from Vertical Tabs layout, also switch to Tab Groups page in Sidebar
                    // automatically (this is Mac behavior)
                    main_window_switch_to_sidebar_page(win, "windows");
                    main_window_set_show_sidebar_setting(win, FALSE);
                }
            }
        );
    }
}

void
file_download_location(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    size_t len;
    const char* parameter_string = g_variant_get_string(parameter, &len);
    char* end;
    int val = strtol(parameter_string, &end, 10);
    if((size_t)(end-parameter_string)!=len)
    {
        orion::log_debug("programming error: file_download_location action got passed a bad string: \"%s\"", parameter_string);
        return;
    }
    orion::settings::FileDownloadLocation value = orion::settings::FileDownloadLocation(val);
    global_core_api->set_setting(main_window_get_current_profile_id(win), orion::settings::general::file_download_location, 
        value, [](orion::SetSettingReply<orion::settings::FileDownloadLocation> reply){
            VERIFY_LOG(reply.err);
        });
}

void
file_download_custom_path(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    size_t len;
    const char* parameter_string = g_variant_get_string(parameter, &len);
    if(len)
    {
        global_core_api->set_setting(main_window_get_current_profile_id(win), orion::settings::general::file_download_custom_path,
            parameter_string, [](orion::SetSettingReply<std::string> reply){
                VERIFY_LOG(reply.err);
            });
    }
    else
    {
        orion::log_debug("programming error: file_download_custom_path action got passed a bad string: \"%s\"", parameter_string);
    }
}


} // namespace orion::gtk::main_window
