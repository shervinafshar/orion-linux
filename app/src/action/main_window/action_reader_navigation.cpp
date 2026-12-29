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
#include "util/picture_in_picture.h"
#include "util/ref_util.h"
#include "util/text_util.h"
#include "window/add_bookmarks_for_tabs_dialog.h"
#include "window/bookmarks_dialog.h"
#include "window/clear_history_dialog.h"
#include "window/editable_cell_widget/orion_editable_cell_entry.h"
#include "window/main_window/main_window.h"
#include "window/orion_webview_tabview_widgets/scripts/orion_internals_scripts.h"
#include <adwaita.h>
#include <common/src/defer.h>
#include <common/src/log.h>
#include <common/src/ptr_util.h>
#include <common/src/string_util.h>
#include <common/src/time_util.h>
#include <common/src/uuid.h>
#include <core/downloader.h>
#include <core/settings.h>

namespace orion::gtk::main_window {

// Reader Mode


void
reader_mode_font_size_index(GSimpleAction* action, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);

    int64_t val = g_variant_get_int64(parameter);
    val = std::clamp(val, 0l, 11l);

    global_core_api->set_setting(
        main_window_get_current_profile_id(win),
        orion::settings::reader_mode::font_size_index,
        val,
        [](orion::SetSettingReply<int64_t> reply){
            VERIFY_LOG(reply.err);
        }
    );
}

void
reader_mode_background_type(GSimpleAction* action, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);

    auto val = static_cast<orion::settings::ReaderModeBackgroundType>(g_variant_get_int64(parameter));

    global_core_api->set_setting(
        main_window_get_current_profile_id(win),
        orion::settings::reader_mode::background_type,
        val,
        [](orion::SetSettingReply<orion::settings::ReaderModeBackgroundType> reply){
            VERIFY_LOG(reply.err);
        }
    );
}

void
reader_mode_font_name(GSimpleAction* action, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);

    int64_t val = g_variant_get_int64(parameter);

    global_core_api->set_setting(
        main_window_get_current_profile_id(win),
        orion::settings::reader_mode::font_name,
        orion::settings::Font(val),
        [](orion::SetSettingReply<orion::settings::Font> reply){
            VERIFY_LOG(reply.err);
        }
    );
}

void
reader_mode_document_width(GSimpleAction* action, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);

    int64_t val = g_variant_get_int64(parameter);

    global_core_api->set_setting(
        main_window_get_current_profile_id(win),
        orion::settings::reader_mode::font_size_index,
        val,
        [](orion::SetSettingReply<int64_t> reply){
            VERIFY_LOG(reply.err);
        }
    );
}

void
reader_mode_text_alignment(GSimpleAction* action, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);

    auto val = static_cast<orion::settings::TextAlignment>(g_variant_get_int64(parameter));

    global_core_api->set_setting(
        main_window_get_current_profile_id(win),
        orion::settings::reader_mode::text_alignment,
        val,
        [](orion::SetSettingReply<orion::settings::TextAlignment> reply){
            VERIFY_LOG(reply.err);
        }
    );
}

void
reader_mode_border_shadow_enabled(GSimpleAction* action, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);

    auto val = static_cast<orion::settings::ReaderModeBorderShadowEnabled>(g_variant_get_int64(parameter));

    global_core_api->set_setting(
        main_window_get_current_profile_id(win),
        orion::settings::reader_mode::border_shadow_enabled,
        val,
        [](orion::SetSettingReply<orion::settings::ReaderModeBorderShadowEnabled> reply){
            VERIFY_LOG(reply.err);
        }
    );
}


void
toggle_focus_mode(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ProfileId profile_id = main_window_get_current_profile_id(win);

    GVariant* state = g_action_get_state(G_ACTION(self));
    defer([state]{ g_variant_unref(state); });
    gboolean is_focus_mode = g_variant_get_boolean(state);

    UpdateWindowQuery query{
        .id = main_window_get_window_id(win),
        .is_focus_mode = !is_focus_mode,
        .update_is_focus_mode = true,
    };

    global_core_api->update_window(query, [](Error err){
        VERIFY_LOG(err);
    });
}

// This handler is used when Escape accelerator is triggered
void
stop(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);

    if (main_window_get_find_bar_visible(win))
    {
        main_window_hide_find_bar(win);
        return;
    }

    main_window_stop_loading_current_tab(win);

    // When AdwTabOverview is open and user presses Escape, we want to close it
    main_window_hide_tab_overview(win);
    // forced to put this here because the global accel consumes all Escape keypresses seemingly
    // seems like gtk_application_set_accels_for_action just puts a capture phase GtkShortcutController on every GtkApplicationWindow
    // TODO: part this whole callback out 
    OrionWebviewTabView* tab_view = main_window_get_webview_tab_view(win);
    if(tab_view && gtk_widget_get_focus_child(GTK_WIDGET(tab_view)))
    {
        orion_webview_tab_view_exit_reader_mode(tab_view);
    }
}

void
reload_this_page(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    orion::TabId tab_id = main_window_get_current_tab_id(win);
    main_window_reload_tab_by_tab_id(win, tab_id);
}

void
reload_current_page_bypass_cache(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_reload_current_tab_bypass_cache(win);
}

void
reload_all_tabs_in_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_reload_all_tabs(win);
}

void
show_picture_in_picture_video(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
    MainWindow* win = MAIN_WINDOW(user_data);
    OrionWebviewTabContent* content = main_window_get_current_tab_content(win);
    if (!content) return;
    WebKitWebView* view = orion_webview_tab_content_get_webview(content);
    if (!view) return;
    webkit_web_view_evaluate_javascript(view, orion::pip_toggle_script(), -1, NULL, NULL, NULL,
        [](GObject* source, GAsyncResult* result, gpointer data) {
            std::unique_ptr<orion::gtk::WeakRefWrapper> win_weak(static_cast<orion::gtk::WeakRefWrapper*>(data));
            GError* err = NULL;
            JSCValue* value = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(source), result, &err);
            if (err) {
                orion::log_warning("picture in picture: %s", err->message);
                g_error_free(err);
                return;
            }
            if (!value) return;
            defer([value]{ g_object_unref(value); });
            std::string text;
            if (jsc_value_is_string(value)) {
                gchar* str = jsc_value_to_string(value);
                text = str ? str : "";
                g_free(str);
            }
            const char* body = nullptr;
            switch (orion::parse_pip_result(text)) {
            case orion::PipResult::Entered:
            case orion::PipResult::Exited:
                return;
            case orion::PipResult::NoVideo:
                body = _("This page has no video to show in Picture in Picture.");
                break;
            case orion::PipResult::Unsupported:
                body = _("This version of WebKit does not support Picture in Picture.");
                break;
            case orion::PipResult::Unknown:
                orion::log_warning("picture in picture: unexpected result '%s'", text.c_str());
                return;
            }
            auto win_ref = win_weak->lock();
            GtkWidget* win_widget = win_ref ? GTK_WIDGET(win_ref.get()) : nullptr;
            if (!win_widget) return;
            AdwDialog* dialog = adw_alert_dialog_new(_("Picture in Picture"), body);
            adw_alert_dialog_add_response(ADW_ALERT_DIALOG(dialog), "ok", _("_OK"));
            adw_alert_dialog_set_default_response(ADW_ALERT_DIALOG(dialog), "ok");
            adw_alert_dialog_set_close_response(ADW_ALERT_DIALOG(dialog), "ok");
            adw_dialog_present(dialog, win_widget);
        }, new orion::gtk::WeakRefWrapper(win));
#endif
}

void
reset_zoom(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_reset_zoom(win);
}

void
show_blocked_popups(GSimpleAction* action, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    OrionWebviewTabContent* content = orion_webview_tab_view_get_current_tab_content(
        main_window_get_webview_tab_view(win));
    if (!content) return;

#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
    std::vector<std::string> urls = orion_webview_tab_content_get_blocked_popup_urls(content);
    if (urls.empty()) return;

    orion_webview_tab_content_clear_blocked_popups(content);
    main_window_update_popup_blocked_button(win, 0);

    for (const auto& url : urls)
        open_uri_in_new_window_internal(url, win);
#endif // defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
}

void
zoom_in(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_zoom_in(win);
}

void
zoom_out(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_zoom_out(win);
}

void
toggle_full_screen(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    orion::log_debug("toggle_full_screen: action triggered from menu (or by F11)");
    if (main_window_get_is_webkit_fullscreen(win)) {
        orion::log_debug("toggle_full_screen: webkit fullscreen is active, nothing to do");
        return;
    }
    gboolean borderless = main_window_get_is_borderless(win);
    main_window_set_is_borderless(win, !borderless, FALSE);
}

//-------------------------------------------------------------------------
// Main Menu: History
//-------------------------------------------------------------------------

void
show_history(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    AdwDialog* bookmarks_dialog = bookmarks_dialog_new();
	bookmarks_dialog_sidebar_select(BOOKMARKS_DIALOG(bookmarks_dialog), 0);
	adw_dialog_present(bookmarks_dialog, GTK_WIDGET(win));
}

void
clear_history(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
	adw_dialog_present(clear_history_dialog_new(), GTK_WIDGET(win));
}

void
back(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    OrionWebviewTabView* tab_view = main_window_get_webview_tab_view(win);
    orion_webview_tab_view_go_back(tab_view);
}

void
forward(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    OrionWebviewTabView* tab_view = main_window_get_webview_tab_view(win);
    orion_webview_tab_view_go_forward(tab_view);
}

void
go_back_forward_relative_index(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    OrionWebviewTabView* tab_view = main_window_get_webview_tab_view(win);
    orion_webview_tab_view_go_back_forward_relative_index(tab_view, g_variant_get_int64(parameter));
}

// Opens the homepage in the current tab.
void
home(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ProfileId profile_id = main_window_get_current_profile_id(win);
    WeakRefWrapper win_weak(win);

    global_core_api->get_setting(
        profile_id,
        settings::general::homepage,
        [win_weak](GetSettingReply<std::string> reply){
            VERIFY_LOG(reply.err);
            std::string homepage_uri = reply.value;
            if (homepage_uri.empty()) {
                homepage_uri = "orion://newtab/"; // fall back to Start Page
            }

            auto win_strong = win_weak.lock();
            if (!win_strong) return;
            MainWindow* win = MAIN_WINDOW(win_strong.get());

            OrionWebviewTabView* tab_view = main_window_get_webview_tab_view(win);
            AdwTabView* adw_tab_view = orion_webview_tab_view_get_actual_view(tab_view);
            AdwTabPage* page = adw_tab_view_get_selected_page(adw_tab_view);
            if (!page) {
                log_warning("home: no selected tab page");
                return;
            }
            OrionWebviewTabContainer* container = ORION_WEBVIEW_TAB_CONTAINER(adw_tab_page_get_child(page));
            OrionWebviewTabContent* content = orion_webview_tab_container_get_content(container);
            if(content)
            {
                Uri uri = Uri::parse(homepage_uri.c_str());
                orion_webview_tab_content_load_uri(content, uri);
            }
        }
    );
}

void
reopen_last_closed_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ProfileId profile_id = main_window_get_current_profile_id(win);
    WeakRefWrapper win_weak(win);
    GetRecentlyClosedTabIdsQuery query{
        .profile_id = profile_id,
        .window_id = std::nullopt, // do not filter by window
    };

    global_core_api->get_recently_closed_tab_ids(query, [win_weak](GetRecentlyClosedTabIdsReply reply){
        VERIFY_LOG(reply.err);
        if (reply.ids.empty()) {
            log_info("reopen_last_closed_tab: no recently closed tabs yet");
            return;
        }

        auto win_strong = win_weak.lock();
        if (!win_strong) return;
        MainWindow* win = MAIN_WINDOW(win_strong.get());

        RecentlyClosedTabId tab_id = reply.ids.front();
        open_recently_closed_tab_internal(win, tab_id);
    });
}

void
reopen_last_closed_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ProfileId profile_id = main_window_get_current_profile_id(win);
    WeakRefWrapper win_weak(win);

    global_core_api->get_recently_closed_window_ids(profile_id, [win_weak](GetRecentlyClosedWindowIdsReply reply){
        VERIFY_LOG(reply.err);
        if (reply.ids.empty()) {
            log_info("reopen_last_closed_window: no recently closed windows yet");
            return;
        }

        auto win_strong = win_weak.lock();
        if (!win_strong) return;
        MainWindow* win = MAIN_WINDOW(win_strong.get());

        RecentlyClosedWindowId window_id = reply.ids.front();
        open_recently_closed_window_internal(win, window_id);
    });
}

void
reopen_all_windows_from_last_session(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ProfileId profile_id = main_window_get_current_profile_id(win);
    WeakRefWrapper win_weak(win);

    orion::profile::reopen_last_session_windows(profile_id, [win_weak](size_t reopened){
        if (reopened > 0) {
            log_info("reopen_all_windows_from_last_session: reopened %zu windows", reopened);
            return;
        }

        auto win_strong = win_weak.lock();
        if (!win_strong) return;
        MainWindow* win = MAIN_WINDOW(win_strong.get());

        AdwDialog* dialog = adw_alert_dialog_new(
            _("No Windows to Reopen"),
            _("There are no windows from the last session that are not already open."));
        adw_alert_dialog_add_response(ADW_ALERT_DIALOG(dialog), "ok", _("_OK"));
        adw_alert_dialog_set_default_response(ADW_ALERT_DIALOG(dialog), "ok");
        adw_dialog_present(dialog, GTK_WIDGET(win));
    });
}

//-------------------------------------------------------------------------
// Main Menu: Bookmarks
//-------------------------------------------------------------------------

void
show_bookmarks(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
	AdwDialog* bookmarks_dialog = bookmarks_dialog_new();
	bookmarks_dialog_sidebar_select(BOOKMARKS_DIALOG(bookmarks_dialog), 1);
	adw_dialog_present(bookmarks_dialog, GTK_WIDGET(win));
}

void
show_reading_list(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    AdwDialog* dialog = bookmarks_dialog_new();
    bookmarks_dialog_sidebar_select(BOOKMARKS_DIALOG(dialog), 2);
    adw_dialog_present(dialog, GTK_WIDGET(win));
}

void
add_bookmarks_for_tabs(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    WindowId window_id = main_window_get_window_id(win);
    GetTabIdsQuery query{};
    query.window_id = window_id;
    orion::gtk::WeakRefWrapper win_weak(win);
    global_core_api->get_tab_ids(query, [win_weak](GetTabIdsReply reply){
        VERIFY_LOG(reply.err);

        auto win_ptr = win_weak.lock();
        if (!win_ptr) return;
        MainWindow* win = MAIN_WINDOW(win_ptr.get());

        // properly init add bookmarks dialog
        AddBookmarksForTabsDialog* dialog = ADD_BOOKMARKS_FOR_TABS_DIALOG(add_bookmarks_for_tabs_dialog_new());
        add_bookmarks_for_tabs_dialog_set_source_tab_ids(dialog, reply.ids);
        adw_dialog_present(ADW_DIALOG(dialog), GTK_WIDGET(win));
    });
}

void
add_to_reading_list(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
    
    Uri current_uri = orion_webview_tab_view_get_uri(view);
    if(current_uri.uri().length()>0)
    {
        orion::CreateReadingListEntryQuery query{};
        GDateTime* now = g_date_time_new_now_utc();
        query.added_on = orion::UnixTimeUtc64(g_date_time_to_unix(now));
        g_date_time_unref(now);
        std::string uri = orion_webview_tab_view_get_uri(view).uri();
        query.address = uri;
        //TODO: icon
        //query.icon_name
        query.profile_id = main_window_get_current_profile_id(win);
        //TODO: not sure what this even is
        //query.referrer
        const char* title = orion_webview_tab_view_get_title(view);
        if(title != NULL)
        {
            if(strlen(title)>0)
            {
                query.title = orion_webview_tab_view_get_title(view);
            }
        }
        
        global_core_api->create_reading_list_entry(query, [uri](orion::CreateReadingListEntryReply reply){
            VERIFY_LOG(reply.err);
            orion::ReadingListEntryId* id = new orion::ReadingListEntryId(reply.id);
            orion::gtk::execute_with_uri_description<orion::ReadingListEntryId>([](const char* desc, orion::ReadingListEntryId* id){
                if(desc)
                {
                    if(g_utf8_validate(desc, -1, NULL))
                    {
                        const int max_utf8_str_len = 80;
                        //NOTE: max len chosen to not fill database with unnecessarily long data,
                        //refer to g_utf8_strncpy for documentation about the size of the allocated char*
                        char* shrunk_desc = g_new(char, max_utf8_str_len*4+1);
                        g_utf8_strncpy(shrunk_desc, desc, max_utf8_str_len);

                        orion::UpdateReadingListEntryQuery query{};
                        query.id = *id;
                        query.description = shrunk_desc;
                        query.update_description = true;
                        global_core_api->update_reading_list_entry(query, [](orion::Error err){VERIFY_LOG(err);});

                        g_free(shrunk_desc);
                    }
                }
                delete id;
            }, uri.c_str(), id);
        });
    }
}

//-------------------------------------------------------------------------
// Main Menu: Tools
//-------------------------------------------------------------------------

void
passwords(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    AdwDialog* dialog = bookmarks_dialog_new();
	adw_dialog_present(dialog, GTK_WIDGET(win));
	bookmarks_dialog_sidebar_select(BOOKMARKS_DIALOG(dialog), 3);
}


} // namespace orion::gtk::main_window
