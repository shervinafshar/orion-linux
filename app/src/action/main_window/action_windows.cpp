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
#include "window/add_bookmarks_for_tabs_dialog.h"
#include "window/main_window/main_window.h"
#include "window/orion_webview_tabview_widgets/scripts/orion_internals_scripts.h"
#include <adwaita.h>
#include <common/src/log.h>
#include <common/src/ptr_util.h>
#include <common/src/string_util.h>
#include <common/src/time_util.h>
#include <common/src/uuid.h>
#include <core/downloader.h>
#include <core/settings.h>
#include <glib/gi18n.h>
#include "util/float_on_top.h"

#ifdef ORION_HAVE_GTK_X11
#include <gdk/x11/gdkx.h>
#include <X11/Xlib.h>
#endif

namespace orion::gtk::main_window {

//-------------------------------------------------------------------------
// Window List Box
//-------------------------------------------------------------------------

void
take_workspace_snapshot(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ProfileId profile_id = main_window_get_current_profile_id(win);
    global_core_api->create_snapshot(profile_id, [](orion::CreateSnapshotReply reply){
        VERIFY_LOG(reply.err);
        orion::log_debug("take_workspace_snapshot: created snapshot with timestamp %lld", reply.created_at.value);
    });
}

struct RestoreSnapshotCallbackData
{
    MainWindow* win;
    ProfileId profile_id;
    orion::UnixTimeUtc64 created_at;
};

static void
on_restore_snapshot_confirmation(AdwAlertDialog* self, gchar* response, gpointer user_data)
{
	orion::log_debug("on_restore_snapshot_confirmation: %s", response);
    if (g_strcmp0(response, "yes") != 0) {
        return;
    }

    RestoreSnapshotCallbackData* data = static_cast<RestoreSnapshotCallbackData*>(user_data);

    orion::RestoreSnapshotQuery query{
        .profile_id = data->profile_id,
        .created_at = data->created_at,
    };

    // we need to close all existing UI main windows first - this process has to run asynchronously
    global_core_api->async([query]{    
        // first, close all existing UI windows

        // create a temporary dummy UI window reference to prevent the app from quitting
        // after we close all existing UI windows
        global_core_api->ref_ui_window();
        defer([]{ global_core_api->unref_ui_window(); });

        std::vector<UiWindowId> ui_ids = global_core_api->get_registered_ui_window_ids();
        for (UiWindowId ui_id : ui_ids) {
            orion::log_debug("restore_snapshot: closing window with ui_id %p", ui_id.value);
            MainWindow* main_window = MAIN_WINDOW(ui_id.value);
            main_window_close(main_window);
        }

        // second, open UI windows from the saved snapshot
        global_core_api->restore_snapshot(query, [profile_id = query.profile_id](orion::RestoreSnapshotReply reply){
            VERIFY_LOG(reply.err);
            orion::log_debug("restore_snapshot: restored snapshot with timestamp %lld", reply.created_at.value);
            
            orion::profile::open_from_snapshot(profile_id);
        });
    });
}

// for example "Today, 3:45 PM", or "5. 9. 2025, 3:56 PM"
std::string
format_timestamp(orion::UnixTimeUtc64 timestamp)
{
    GDateTime* date_time = g_date_time_new_from_unix_utc(timestamp.value);
    defer([date_time]{ g_date_time_unref(date_time); });

    GDateTime* local_time = g_date_time_to_local(date_time);
    defer([local_time]{ g_date_time_unref(local_time); });
    
    {
        // handle today
        GDateTime* now = g_date_time_new_now_utc();
        defer([now]{ g_date_time_unref(now); });
        if (g_date_time_get_year(now) == g_date_time_get_year(date_time) &&
            g_date_time_get_month(now) == g_date_time_get_month(date_time) &&
            g_date_time_get_day_of_month(now) == g_date_time_get_day_of_month(date_time)
        ) {
            char* formatted = g_date_time_format(local_time, "%-I:%M %p");
            defer([formatted]{ g_free(formatted); });
            return std::string(_("Today")) + ", " + formatted;
        }
    }

    char* formatted = g_date_time_format(local_time, "%-e. %-m. %Y, %-I:%M %p");
    defer([formatted]{ g_free(formatted); });
    std::string result = formatted;
    return result;
}

static void
no_snapshot_to_restore_dialog(MainWindow* win)
{
    AdwDialog* dialog = adw_alert_dialog_new(_("No Snapshot"), _("No workspace snapshot created yet."));

    adw_alert_dialog_add_response(ADW_ALERT_DIALOG(dialog), "ok", "_OK");
    adw_alert_dialog_set_response_appearance(ADW_ALERT_DIALOG(dialog), "ok", ADW_RESPONSE_SUGGESTED);
    adw_dialog_present(dialog, GTK_WIDGET(win));
}

void
restore_snapshot_menu(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ProfileId profile_id = main_window_get_current_profile_id(win);
    orion::gtk::WeakRefWrapper win_weak(win);

    global_core_api->get_last_snapshot(profile_id, [win_weak](orion::GetLastSnapshotReply reply){
        VERIFY_LOG(reply.err);
        orion::log_debug("get_last_snapshot: got snapshot with timestamp %lld", reply.snapshot.created_at.value);

        auto win_ptr = win_weak.lock();
        if (!win_ptr) return;
        MainWindow* win = MAIN_WINDOW(win_ptr.get());

        if (reply.snapshot.created_at == orion::UnixTimeUtc64(0)) {
            no_snapshot_to_restore_dialog(win);
            orion::log_warning("restore_snapshot_menu: no snapshot to restore");
            return;
        }

        std::string timestamp_desc = format_timestamp(reply.snapshot.created_at);

        AdwDialog* dialog = adw_alert_dialog_new(NULL, NULL);

        adw_alert_dialog_format_body_markup(
            ADW_ALERT_DIALOG(dialog),
            _("<b>Are you sure you want to restore snapshot taken on “%s”?</b>"),
            timestamp_desc.c_str()
        );

        adw_alert_dialog_add_responses(
            ADW_ALERT_DIALOG(dialog),
            "no", _("_No"),
            "yes", _("_Yes"),
            NULL
        );

        adw_alert_dialog_set_response_appearance(
            ADW_ALERT_DIALOG(dialog),
            "yes",
            ADW_RESPONSE_SUGGESTED
        );

        adw_alert_dialog_set_default_response(ADW_ALERT_DIALOG(dialog), "yes");
        adw_alert_dialog_set_close_response(ADW_ALERT_DIALOG(dialog), "no");

        RestoreSnapshotCallbackData* callback_data = new RestoreSnapshotCallbackData{
            .win = win,
            .profile_id = main_window_get_current_profile_id(win),
            .created_at = reply.snapshot.created_at,
        };

        g_signal_connect_data(dialog, "response", G_CALLBACK(on_restore_snapshot_confirmation), callback_data,
            [](gpointer data, GClosure* closure){
                delete static_cast<RestoreSnapshotCallbackData*>(data);
            }, G_CONNECT_AFTER);

        adw_dialog_present(dialog, GTK_WIDGET(win));

        // popping down the popover is crucial to be able to receive the "response" signal
        main_window_popdown_all_popovers(win);
    });
}

void
show_recently_opened_on_top(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    GVariant* state = g_action_get_state(G_ACTION(self));
    defer([state]{ g_variant_unref(state); });

    global_core_api->set_setting(
        main_window_get_current_profile_id(win),
        orion::settings::windows::show_recently_opened_on_top,
        !g_variant_get_boolean(state),
        [](orion::SetSettingReply<bool> reply){
            VERIFY_LOG(reply.err);
        });
}

void
switch_saved_windows_in_place(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    GVariant* state = g_action_get_state(G_ACTION(self));
    defer([state]{ g_variant_unref(state); });

    global_core_api->set_setting(
        main_window_get_current_profile_id(win),
        orion::settings::windows::switch_saved_windows_in_place,
        !g_variant_get_boolean(state),
        [](orion::SetSettingReply<bool> reply){
            VERIFY_LOG(reply.err);
        });
}

void
duplicate_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    orion::WindowId window_id = static_cast<orion::WindowId>(g_variant_get_int64(parameter));
    orion::gtk::WeakRefWrapper win_weak(win);
    
    global_core_api->get_windows({window_id}, [window_id,win_weak](orion::GetWindowsReply reply){
        VERIFY_LOG(reply.err);

        if (reply.windows.empty()) {
            orion::log_warning("duplicate_window: no window found with id %lu", window_id);
            return;
        }

        const auto& window = reply.windows.front();

        // By default, the duplicated window name should be empty (it is an Unsaved Tab Group)
        std::string name = "";

        if (window.is_private) {
            // The duplicated private window name should be "Copy of X" where X is the original window name
            name = orion::text::translatef("Copy of %1$s", window.name.c_str());
        }

        orion::DuplicateWindowQuery query{
            .window_id = window_id,
            .name = name,
        };

        global_core_api->duplicate_window(query, [win_weak,window](orion::DuplicateWindowReply reply){
            VERIFY_LOG(reply.err);

            auto win_ptr = win_weak.lock();
            if(!win_ptr) return;
            MainWindow* win = MAIN_WINDOW(win_ptr.get());
            ProfileId profile_id = main_window_get_current_profile_id(win);
            PrivateMode private_mode = window.is_private ? PrivateMode::yes : PrivateMode::no;

            orion::profile::open_window(profile_id, reply.new_window_id, private_mode);
        });
    });
}

void
open_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    orion::WindowId window_id = static_cast<orion::WindowId>(g_variant_get_int64(parameter));
    main_window_switch_to_window_id_in_place(win, window_id);
}

// Closes all UI windows that are owned by the given window_id.
void
close_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    orion::WindowId window_id = static_cast<orion::WindowId>(g_variant_get_int64(parameter));
    close_window_internal(window_id);
}

static void
switch_main_windows_to_different_window_id(ProfileId profile_id, WindowId window_id)
{
    // in each main window, switch to the first existing window that is not suspended (if possible)
    global_core_api->get_window_ids({.profile_id=profile_id}, [profile_id,window_id](orion::GetWindowIdsReply reply){
        VERIFY_LOG(reply.err);

        global_core_api->get_windows(reply.ids, [profile_id,window_id](orion::GetWindowsReply reply){
            VERIFY_LOG(reply.err);

            // cannot use std::map because we need to preserve insertion order
            std::vector<orion::WindowDto> window_dtos = reply.windows;

            std::vector<UiWindowId> main_windows = global_core_api->get_ui_windows_by_window_id(window_id);
            for (UiWindowId ui_id : main_windows) {
                MainWindow* main_window = MAIN_WINDOW(ui_id.value);

                // try to switch to the first non-suspended window that is not the current one
                for (const auto& window : window_dtos) {
                    if (window.id != window_id && !window.is_suspended) {
                        main_window_switch_to_window_id_in_place(main_window, window.id);
                        return;
                    }
                }

                // try to switch to the first window that is not the current one
                for (const auto& window : window_dtos) {
                    if (window.id != window_id) {
                        main_window_switch_to_window_id_in_place(main_window, window.id);
                        return;
                    }
                }

                // no windows left to switch to - close the main window
                orion::log_debug("switch_main_windows_to_different_window_id: no other windows in profile %lu, closing main window %p",
                    main_window_get_current_profile_id(main_window),
                    main_window
                );
                main_window_close(main_window);
            }
        });
    });
}

void
suspend_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    // TODO: suspend the window in webkit
    orion::WindowId window_id = static_cast<orion::WindowId>(g_variant_get_int64(parameter));
    ProfileId profile_id = main_window_get_current_profile_id(win);

    orion::UpdateWindowQuery query{};
    query.id = window_id;
    query.is_suspended = true;
    query.update_is_suspended = true;

    global_core_api->update_window(query, [window_id,profile_id](orion::Error err){
        VERIFY_LOG(err);
        // in each main window, switch to the first existing window if the current one is suspended        
        switch_main_windows_to_different_window_id(profile_id, window_id);
    });
}

struct DeleteStoredWindowCallbackData
{
    MainWindow* main_window;
    orion::WindowId window_id;
};

static void
on_delete_stored_window_confirmation(AdwAlertDialog* self, gchar* response, gpointer user_data)
{
    // alert dialog is always closed automatically after any response
	if (g_strcmp0(response, "cancel") == 0) {
        return;
    }

    DeleteStoredWindowCallbackData* callback_data = static_cast<DeleteStoredWindowCallbackData*>(user_data);
    MainWindow* main_window = callback_data->main_window;
    orion::WindowId window_id = callback_data->window_id;

    ProfileId profile_id = main_window_get_current_profile_id(main_window);

    global_core_api->delete_windows({window_id}, [window_id,profile_id](orion::Error err){
        VERIFY_LOG(err);

        // in each main window, switch to the first existing window if the current one is deleted        
        switch_main_windows_to_different_window_id(profile_id, window_id);
    });
}

void
delete_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    orion::WindowId window_id = static_cast<orion::WindowId>(g_variant_get_int64(parameter));
    orion::gtk::WeakRefWrapper win_weak(win);

    global_core_api->get_windows({window_id}, [window_id,win_weak](orion::GetWindowsReply reply){
        VERIFY_LOG(reply.err);
        if (reply.windows.empty()) {
            orion::log_warning("delete_window: no such window with id %lu", window_id);
            return;
        }
        orion::WindowDto window = reply.windows.at(0);

        orion::GetTabIdsQuery query{};
        query.window_id = window_id;
        global_core_api->get_tab_ids(query, [window,win_weak](orion::GetTabIdsReply reply){
            VERIFY_LOG(reply.err);

            auto win_ptr = win_weak.lock();
            if (!win_ptr) return;
            MainWindow* win = MAIN_WINDOW(win_ptr.get());

            const char* window_group_name = window.name.c_str();
            int tabs_count = reply.ids.size();

            AdwDialog* dialog = adw_alert_dialog_new(NULL, NULL);

            adw_alert_dialog_format_heading(ADW_ALERT_DIALOG(dialog), _("Delete “%s”?"), window_group_name);

            adw_alert_dialog_format_body_markup(
                ADW_ALERT_DIALOG(dialog),
                _("Are you sure you want to delete “%s”?\n\nThis would delete a group with %d tabs."),
                window_group_name,
                tabs_count);

            adw_alert_dialog_add_responses(
                ADW_ALERT_DIALOG(dialog),
                "cancel", _("_Cancel"),
                "delete", _("_Delete"),
                NULL);

            adw_alert_dialog_set_response_appearance(
                ADW_ALERT_DIALOG(dialog),
                "delete",
                ADW_RESPONSE_DESTRUCTIVE);

            adw_alert_dialog_set_default_response(ADW_ALERT_DIALOG(dialog), "delete");
            adw_alert_dialog_set_close_response(ADW_ALERT_DIALOG(dialog), "cancel");

            // pass both window.id and main_window pointer to the callback
            DeleteStoredWindowCallbackData* callback_data = new DeleteStoredWindowCallbackData{win, window.id};

            g_signal_connect_data(dialog, "response", G_CALLBACK(on_delete_stored_window_confirmation), callback_data,
                [](gpointer data, GClosure* closure){
                    delete static_cast<DeleteStoredWindowCallbackData*>(data);
                },
                G_CONNECT_DEFAULT);

            adw_dialog_present(dialog, GTK_WIDGET(win));

            // popping down the popovers is crucial to be able to receive the "response" signal
            main_window_popdown_all_popovers(win);
        });
    });
}

void
copy_tab_links_of_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    orion::WindowId window_id = static_cast<orion::WindowId>(g_variant_get_int64(parameter));

    global_core_api->get_windows({window_id}, [window_id](orion::GetWindowsReply reply){
        VERIFY_LOG(reply.err);
        if (reply.windows.empty()) {
            orion::log_warning("copy_tab_links_of_window: no such window with id %lu", window_id);
            return;
        }
        orion::WindowDto window = reply.windows.at(0);

        orion::GetTabIdsQuery query{};
        query.window_id = window_id;
        global_core_api->get_tab_ids(query, [window](orion::GetTabIdsReply reply){
            VERIFY_LOG(reply.err);
            
            global_core_api->get_tabs(reply.ids, [window](orion::GetTabsReply reply){
                VERIFY_LOG(reply.err);
                std::string result;
                // include Window title and web page title, not just URIs
                if (window.is_tab_group) {
                    result += _("Tab Group");
                } else {
                    result += window.name;
                }

                for (const auto& tab : reply.tabs)
                {
                    result += "\n\n";
                    bool is_start_page = tab.uri.empty() || tab.uri == "orion://newtab/";
                    if (is_start_page) {
                        result += _("New Tab");
                    } else {
                        result += tab.name;
                    }
                    result += "\n";

                    if (is_start_page) {
                        result += "orion://newtab/";
                    } else {
                        result += tab.uri;
                    }
                }
                GdkDisplay* display = gdk_display_get_default();
                GdkClipboard* clipboard = gdk_display_get_clipboard(display);
                gdk_clipboard_set_text(clipboard, result.c_str());
            });
        });
    });
}

void
bookmark_tabs(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    WindowId window_id = static_cast<WindowId>(g_variant_get_int64(parameter));
    
    MainWindow* win = MAIN_WINDOW(user_data);
    WeakRefWrapper win_weak(win);

    global_core_api->get_windows({window_id}, [window_id,win_weak](orion::GetWindowsReply reply){
        VERIFY_LOG(reply.err);
        if (reply.windows.empty()) {
            log_warning("bookmark_tabs: no such window with id %lu", window_id);
            return;
        }
        WindowDto window = reply.windows.at(0);

        GetTabIdsQuery query{};
        query.window_id = window_id;

        global_core_api->get_tab_ids(query, [win_weak,window](orion::GetTabIdsReply reply){
            VERIFY_LOG(reply.err);
            if (reply.ids.empty()) {
                log_warning("bookmark_tabs: window %lu has no tabs", window.id.value);
                return;
            }

            auto win_ptr = win_weak.lock();
            if (!win_ptr) return;
            MainWindow* win = MAIN_WINDOW(win_ptr.get());
            
            std::string folder_name;
            if (window.is_tab_group) {
                folder_name = _("Tab Group");
            } else {
                folder_name = window.name;
            }

            AddBookmarksForTabsDialog* dialog = ADD_BOOKMARKS_FOR_TABS_DIALOG(add_bookmarks_for_tabs_dialog_new());
            add_bookmarks_for_tabs_dialog_set_source_tab_ids(dialog, reply.ids);
            add_bookmarks_for_tabs_dialog_set_target_folder_name(dialog, folder_name.c_str());
            adw_dialog_present(ADW_DIALOG(dialog), GTK_WIDGET(win));
        });
    });
}

void
suspend_tabs(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    std::vector<int64_t> ids = orion::gtk::get_int64_vector_from_fixed_array_variant(parameter);
    std::vector<orion::TabId> tab_ids;
    tab_ids.reserve(ids.size());
    std::transform(ids.begin(), ids.end(), std::back_inserter(tab_ids),
        [](int64_t id){ return orion::TabId(id); }
    );

    suspend_tabs_internal(win, tab_ids);
}

void
suspend_tabs_in_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    WindowId window_id = static_cast<orion::WindowId>(g_variant_get_int64(parameter));
    WeakRefWrapper win_weak(win);

    GetTabIdsQuery query{
        .window_id = window_id,
    };

    global_core_api->get_tab_ids(query, [win_weak](GetTabIdsReply reply){
        VERIFY_LOG(reply.err);

        auto win_strong = win_weak.lock();
        if (!win_strong) return;
        MainWindow* win = MAIN_WINDOW(win_strong.get());

        suspend_tabs_internal(win, reply.ids);
    });
}

void
open_window_in_separate_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    orion::WindowId window_id = static_cast<orion::WindowId>(g_variant_get_int64(parameter));
    open_window_in_separate_window_internal(window_id);
}

[[maybe_unused]] static void
popdown_all_popovers(GtkWidget *widget)
{
    if (GTK_IS_POPOVER(widget)) {
        if (gtk_widget_get_visible(widget))
            gtk_popover_popdown(GTK_POPOVER(widget));
    }

    if (GTK_IS_WIDGET(widget)) {
        for (GtkWidget *child = gtk_widget_get_first_child(widget);
             child != NULL;
             child = gtk_widget_get_next_sibling(child)) {
            popdown_all_popovers(child);
        }
    }
}

void
open_window_in_separate_window_or_switch_to_existing(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    WindowId window_id = static_cast<WindowId>(g_variant_get_int64(parameter));
    open_window_in_separate_window_or_switch_to_existing_internal(window_id);
}

void
open_window_in_separate_window_or_switch_to_existing_and_edit(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    log_verbose("open_window_in_separate_window_or_switch_to_existing_and_edit");
    WindowId window_id = static_cast<WindowId>(g_variant_get_int64(parameter));
    open_window_in_separate_window_or_switch_to_existing_internal(window_id, [window_id](MainWindow* new_win){
        log_verbose("win callback: window_id=%lld new_win=%p", window_id.value, new_win);
        edit_window_group_internal(window_id, new_win, false);
    });
}

void
switch_to_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    TabId tab_id = static_cast<TabId>(g_variant_get_int64(parameter));
    switch_to_tab_internal(win, tab_id);
}

// This action is special because it expects the tab ID to be passed via user_data
// instead of the parameter. This is needed to work around limitations of stateful
// checked menu item actions in GTK that have to also be parameterized by a variant
// (for example int64) value.
void
switch_to_tab_in_any_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    TabId tab_id = static_cast<TabId>(void_ptr_to_int64(user_data));
    global_core_api->get_tabs({tab_id}, [tab_id](GetTabsReply reply){
        VERIFY_LOG(reply.err);

        if (reply.tabs.empty()) {
            log_warning("switch_to_tab_in_any_window: no such tab with id %lld", tab_id.value);
            return;
        }

        TabDto tab = reply.tabs.at(0);
        WindowId window_id = tab.window_id;

        open_window_in_separate_window_or_switch_to_existing_internal(window_id, [tab_id](MainWindow* new_win){
            switch_to_tab_internal(new_win, tab_id);
        });
    });
}

//-------------------------------------------------------------------------
// Float on Top
//-------------------------------------------------------------------------

#ifdef ORION_HAVE_GTK_X11
// Asks the X11 window manager to add or remove _NET_WM_STATE_ABOVE (EWMH). Returns false if
// this window is not on an X11 display.
static bool
set_x11_keep_above(GtkWindow* window, bool enable)
{
    GdkSurface* surface = gtk_native_get_surface(GTK_NATIVE(window));
    if (!surface || !GDK_IS_X11_SURFACE(surface)) return false;

    GdkDisplay* gdk_display = gdk_surface_get_display(surface);
    // GTK 4.22 marks the raw X11 accessors deprecated; there is no replacement for sending
    // an EWMH client message.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    Display* xdisplay = gdk_x11_display_get_xdisplay(gdk_display);
    Window xid = gdk_x11_surface_get_xid(surface);
#pragma GCC diagnostic pop
    Window root = DefaultRootWindow(xdisplay);

    XEvent ev{};
    ev.xclient.type = ClientMessage;
    ev.xclient.window = xid;
    ev.xclient.message_type = XInternAtom(xdisplay, "_NET_WM_STATE", False);
    ev.xclient.format = 32;
    NetWmStateData data = orion::net_wm_state_message(
        XInternAtom(xdisplay, "_NET_WM_STATE_ABOVE", False), enable);
    for (int i = 0; i < 5; ++i) ev.xclient.data.l[i] = data.l[i];

    XSendEvent(xdisplay, root, False, SubstructureRedirectMask | SubstructureNotifyMask, &ev);
    XFlush(xdisplay);
    return true;
}
#endif

void
float_on_top(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    GVariant* state = g_action_get_state(G_ACTION(self));
    bool enable = !g_variant_get_boolean(state);
    g_variant_unref(state);

#ifdef ORION_HAVE_GTK_X11
    if (set_x11_keep_above(GTK_WINDOW(win), enable)) {
        g_simple_action_set_state(self, g_variant_new_boolean(enable));
        return;
    }
#endif

    // No client API for always-on-top here (Wayland, or built without GTK X11).
    // Explain once, then grey the menu item out.
    log_info("float_on_top: not supported on this display");
    AdwDialog* dialog = adw_alert_dialog_new(
        orion::float_on_top_unsupported_heading(), orion::float_on_top_unsupported_body());
    adw_alert_dialog_add_response(ADW_ALERT_DIALOG(dialog), "ok", _("_OK"));
    adw_alert_dialog_set_default_response(ADW_ALERT_DIALOG(dialog), "ok");
    adw_alert_dialog_set_close_response(ADW_ALERT_DIALOG(dialog), "ok");
    adw_dialog_present(dialog, GTK_WIDGET(win));
    main_window_popdown_all_popovers(win);
    g_simple_action_set_enabled(self, FALSE);
}

} // namespace orion::gtk::main_window
