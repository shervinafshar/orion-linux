#define ENABLE_VERBOSE_LOGS 0

#include "action_internal.h"
#include "data_item/bookmarks_columnview_item.h"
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
#include "window/add_bookmark_dialog.h"
#include "window/add_search_engine_dialog.h"
#include "window/bookmarks_dialog.h"
#include "window/edit_bookmark_dialog.h"
#include "window/edit_password_dialog.h"
#include "window/import_from_extension_dialog.h"
#include "window/main_window/main_window.h"
#include "window/orion_webview_tabview_widgets/scripts/orion_internals_scripts.h"
#include "window/settings_dialog.h"
#include <adwaita.h>
#include <common/src/log.h>
#include <common/src/ptr_util.h>
#include <common/src/string_util.h>
#include <common/src/time_util.h>
#include <common/src/uuid.h>
#include <core/downloader.h>
#include <core/settings.h>
#include <glib/gi18n.h>

namespace orion::gtk::main_window {

//-------------------------------------------------------------------------
// Data
//-------------------------------------------------------------------------

void
reading_list_entry_delete(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    global_core_api->delete_reading_list_entries({orion::ReadingListEntryId(g_variant_get_int64(parameter))},
        [](orion::Error err){VERIFY_LOG(err);});
}

void
reading_list_entry_mark_as_read(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    orion::UpdateReadingListEntryQuery query{};
    query.id = orion::ReadingListEntryId(g_variant_get_int64(parameter));
    query.is_unread = false;
    query.update_is_unread = true;
    global_core_api->update_reading_list_entry(query, [](orion::Error err){VERIFY_LOG(err);});
}

void
reading_list_entry_mark_as_unread(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    orion::UpdateReadingListEntryQuery query{};
    query.id = orion::ReadingListEntryId(g_variant_get_int64(parameter));
    query.is_unread = true;
    query.update_is_unread = true;
    global_core_api->update_reading_list_entry(query, [](orion::Error err){VERIFY_LOG(err);});
}

//-------------------------------------------------------------------------
// Other
//-------------------------------------------------------------------------

void
profiles_button_style(GSimpleAction* action, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ProfileId profile_id = main_window_get_current_profile_id(win);

    std::string str = g_variant_get_string(parameter, NULL);
    int64_t value{};
    VERIFY_LOG(orion::str::try_parse_int64(str, &value));

    orion::settings::ProfilesButtonStyle style = static_cast<orion::settings::ProfilesButtonStyle>(value);
    
    global_core_api->set_setting(
        profile_id,
        orion::settings::appearance::profiles_button_style,
        style,
        [](orion::SetSettingReply<orion::settings::ProfilesButtonStyle> reply){
            VERIFY_LOG(reply.err);
        });
}

static bool
try_close_bookmarks_dialog(MainWindow* win)
{   
    std::vector<GtkWidget*> dialogs = orion::gtk::get_descendants_by_name(
        GTK_WIDGET(win), "bookmarks-dialog"
    );

    bool found = false;

    for (GtkWidget* dialog : dialogs) {
        if (!BOOKMARKS_IS_DIALOG(dialog)) {
            continue;
        }
        adw_dialog_close(ADW_DIALOG(dialog));
        found = true;
    }
    return found;
}

void
install_from_firefox_store(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
    orion_webview_tab_view_new_tab_with_uri(view, "https://addons.mozilla.org/en-US/firefox/");
    try_close_bookmarks_dialog(win);
}

void
install_from_chrome_store(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
    orion_webview_tab_view_new_tab_with_uri(view, "https://chromewebstore.google.com/");
    try_close_bookmarks_dialog(win);
}

void
edit_bookmark(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    //TODO: figure out whether there are different needs for this action elsewhere
    GtkListItem* listitem = GTK_LIST_ITEM(main_window_get_last_right_clicked_widget(win));
    gpointer thing = g_object_ref(gtk_list_item_get_item(listitem));
    while((GTK_IS_TREE_LIST_ROW(thing)))
    {
        defer([thing]{ g_object_unref(thing); });
        thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
    }
    defer([thing]{ g_object_unref(thing); });
    BookmarksColumnviewItem* item = BOOKMARKS_COLUMNVIEW_ITEM(thing);
    adw_dialog_present(edit_bookmark_dialog_new_for_id(bookmarks_columnview_item_get_id(item).bookmark_id), GTK_WIDGET(win));
}

void
edit_bookmark_folder(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    //TODO: figure out whether there are different needs for this action elsewhere
    GtkListItem* listitem = GTK_LIST_ITEM(main_window_get_last_right_clicked_widget(win));
    gpointer thing = g_object_ref(gtk_list_item_get_item(listitem));
    while((GTK_IS_TREE_LIST_ROW(thing)))
    {
        defer([thing]{ g_object_unref(thing); });
        thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
    }
    defer([thing]{ g_object_unref(thing); });
    BookmarksColumnviewItem* item = BOOKMARKS_COLUMNVIEW_ITEM(thing);
    AdwDialog* dialog = bookmarks_dialog_new();
    bookmarks_dialog_sidebar_select(BOOKMARKS_DIALOG(dialog), 1);
    bookmarks_dialog_set_selected_bookmark_folder(BOOKMARKS_DIALOG(dialog), bookmarks_columnview_item_get_id(item).folder_id);
    adw_dialog_present(dialog, GTK_WIDGET(win));
}

void
open_bookmark(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    const char* address = g_variant_get_string(parameter, NULL);
    main_window_load_bookmark(win, address);
}

void
add_bookmark(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    adw_dialog_present(add_bookmark_dialog_new_init_from_current_page(win), GTK_WIDGET(win));
}

void
add_bookmark_folder(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    orion::CreateBookmarkFolderQuery query{};
    query.profile_id = main_window_get_current_profile_id(win);
    query.name = _("Untitled");
    global_core_api->create_bookmark_folder(query, [](orion::CreateBookmarkFolderReply reply){VERIFY_LOG(reply.err);});
    gtk_widget_activate_action(GTK_WIDGET(win), "sidebar_type", "s", "bookmarks");
    main_window_set_show_sidebar_setting(win, FALSE);
}

static void
import_passwords_from_browser_on_response(AdwAlertDialog* self, gchar* response, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    import_passwords_csv_file_internal(win, false /* show_passwords_button */);
}

void
import_passwords_from_browser(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    //adw_dialog_present(import_from_browser_dialog_new(), GTK_WIDGET(win));

    AdwDialog* dialog = adw_alert_dialog_new(
        _("Use Import From CSV file"),
        _("Export your passwords from the other browser as a CSV file"
            " and import them into Orion using Import From CSV file action.")
    );

    adw_alert_dialog_add_response(ADW_ALERT_DIALOG(dialog), "ok", _("OK"));
    adw_alert_dialog_set_default_response(ADW_ALERT_DIALOG(dialog), "ok");
    adw_alert_dialog_set_response_appearance(ADW_ALERT_DIALOG(dialog), "ok", ADW_RESPONSE_SUGGESTED);
    g_signal_connect(dialog, "response", G_CALLBACK(import_passwords_from_browser_on_response), win);
    adw_dialog_present(dialog, GTK_WIDGET(win));
}

void
import_passwords_from_extension(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    adw_dialog_present(import_from_extension_dialog_new(), GTK_WIDGET(win));
}

void
extension_permissions(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    if (!MAIN_IS_WINDOW(win)) {
        log_warning("extension_permissions: not main window");
    }

    settings_dialog_present(win, 8);
}

void
do_not_update_extension(GSimpleAction* action, GVariant* parameter, gpointer user_data)
{
}

void
copy_website(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    clipboard_copy(self, parameter, win);
}

void
copy_username(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    clipboard_copy(self, parameter, win);
}

void
copy_password(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    clipboard_copy(self, parameter, win);
}

void
edit_password(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    PasswordItemId id = PasswordItemId(g_variant_get_int64(parameter));
    WeakRefWrapper win_weak(win);

    global_core_api->get_password_items({id}, [id,win_weak](GetPasswordItemsReply reply){
        VERIFY_LOG(reply.err);
        if (reply.items.empty()) {
            log_warning("edit_password: no such password item with id %lld", id.value);
            return;
        }
        PasswordItemDto item = reply.items.at(0);

        auto win_strong = win_weak.lock();
        if (!win_strong) return;
        MainWindow* win = MAIN_WINDOW(win_strong.get());

        EditPasswordDialog* dialog = APP_EDIT_PASSWORD_DIALOG(edit_password_dialog_new());

        edit_password_dialog_set_id(dialog, id);
        edit_password_dialog_set_url(dialog, item.url.c_str());
        edit_password_dialog_set_username(dialog, item.username.c_str());
        edit_password_dialog_set_password(dialog, item.password.c_str());
        edit_password_dialog_set_verification_key(dialog, item.verification_key.c_str());
        edit_password_dialog_set_verification_code(dialog, item.verification_code.c_str());

        adw_dialog_present(ADW_DIALOG(dialog), GTK_WIDGET(win));
    });
}

void
edit_search_engine(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    SearchEngineId id = SearchEngineId(g_variant_get_int64(parameter));
    WeakRefWrapper win_weak(MAIN_WINDOW(user_data));

    global_core_api->get_search_engines({id}, [id,win_weak](GetSearchEnginesReply reply){
        VERIFY_LOG(reply.err);
        if (reply.search_engines.empty()) {
            log_warning("edit_search_engine: no such search engine with id %lld", id.value);
            return;
        }
        const SearchEngineDto& engine = reply.search_engines.at(0);

        auto win_strong = win_weak.lock();
        if (!win_strong) return;
        MainWindow* win = MAIN_WINDOW(win_strong.get());

        AddSearchEngineDialog* dialog = ADD_SEARCH_ENGINE_DIALOG(add_search_engine_dialog_new(engine));
        adw_dialog_present(ADW_DIALOG(dialog), GTK_WIDGET(win));
    });
}

void
open_uri_in_current_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    gsize len;
    const gchar* uri_str = g_variant_get_string(parameter, &len);
    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
    auto uri = Uri::parse_strict(uri_str);
    orion_webview_tab_view_load_uri(view, uri);
}

void
open_uri_in_new_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    gsize len;
    const gchar* uri = g_variant_get_string(parameter, &len);
    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
    // Links opened from a tab (Ctrl/middle click, "Open Link in New Tab")
    // stay in that tab's container.
    OrionWebviewTabContent* current = main_window_get_current_tab_content(win);
    orion_webview_tab_view_new_tab_with_uri(view, uri, {
        .container_id = current ? orion_webview_tab_content_get_container_id(current) : 0,
    });
}

void
open_uri_in_new_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    std::string uri = g_variant_get_string(parameter, NULL);
    open_uri_in_new_window_internal(uri, win);
}

void
open_uri_in_new_private_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    std::string uri = g_variant_get_string(parameter, NULL);
    ProfileId profile_id = main_window_get_current_profile_id(win);
    orion::profile::open_new_window_with_uri(profile_id, profile::FocusMode::no, orion::PrivateMode::yes, uri);
}

void
open_uri_in_preview_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    const char* uri_c_str;
    gdouble x, y;
    g_variant_get(parameter, "(&sdd)", &uri_c_str, &x, &y);

    if(!uri_c_str)
    {
        orion::log_error("got null string for opening in preview window");
        return;
    }

    std::string uri = uri_c_str;
    open_uri_in_preview_window_internal(uri, x, y, win);
}


} // namespace orion::gtk::main_window
