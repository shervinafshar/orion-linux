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
#include "window/main_window/js_sidebar/js_sidebar.h"
#include "window/main_window/main_window.h"
#include "window/orion_webview_tabview_widgets/scripts/orion_internals_scripts.h"
#include "window/page_tweaks_popover.h"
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

std::string
insert_title_or_uri_at_placeholders(const gchar* original_string, const std::string& uri, const std::string& title)
{
    std::stringstream output_stream;
    for(const gchar* p = original_string; *p != '\0'; p++)
    {
        if(*p == '%')
        {
            switch(*(p+1))
            {
                case 'u':
                    output_stream << uri;
                    p++;
                    break;
                case 't':
                    output_stream << title;
                    p++;
                    break;
                default:
                    output_stream << "%";
                    break;
            }
        }
        else
        {
            output_stream << *p;
        }
    }
    return output_stream.str();
}

void
open_uri_with_placeholders_in_current_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    gsize len;
    const gchar* uri_str = g_variant_get_string(parameter, &len);

    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
    orion::Uri current_uri = orion_webview_tab_view_get_uri(view);
    std::string title = orion_webview_tab_view_get_title(view);

    auto uri = Uri::parse_strict(insert_title_or_uri_at_placeholders(uri_str, current_uri.uri(), title).c_str());
    orion_webview_tab_view_load_uri(view, uri);
}

void
open_uri_with_placeholders_in_new_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    gsize len;
    const gchar* uri_str = g_variant_get_string(parameter, &len);

    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
    orion::Uri current_uri = orion_webview_tab_view_get_uri(view);
    std::string title = orion_webview_tab_view_get_title(view);
    std::string uri = insert_title_or_uri_at_placeholders(uri_str, current_uri.uri(), title);

    orion_webview_tab_view_new_tab_with_uri(view, uri.c_str(), {
        .focus_address_entry = false,
        .autoselect = true,
        .ignore_when_opening_setting = false,
    });
}

void
open_uri_with_placeholders_in_new_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    const gchar* uri_str = g_variant_get_string(parameter, NULL);

    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
    orion::Uri current_uri = orion_webview_tab_view_get_uri(view);
    std::string title = orion_webview_tab_view_get_title(view);

    open_uri_in_new_window_internal(insert_title_or_uri_at_placeholders(uri_str, current_uri.uri(), title), win);
}

void
open_uri_with_placeholders_in_background(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    const gchar* uri_str = g_variant_get_string(parameter, NULL);

    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
    orion::Uri current_uri = orion_webview_tab_view_get_uri(view);
    std::string title = orion_webview_tab_view_get_title(view);
    std::string uri = insert_title_or_uri_at_placeholders(uri_str, current_uri.uri(), title);

    orion_webview_tab_view_new_tab_with_uri(view, uri.c_str(), {
        .focus_address_entry = false,
        .autoselect = false,
        .ignore_when_opening_setting = true,
    });
}

void
open_uri_with_placeholders_in_preview_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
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

    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
    orion::Uri current_uri = orion_webview_tab_view_get_uri(view);
    std::string title = orion_webview_tab_view_get_title(view);
    std::string uri = insert_title_or_uri_at_placeholders(uri_c_str, current_uri.uri(), title);

    open_uri_in_preview_window_internal(uri, x, y, win);
}


void
clipboard_copy(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    GdkDisplay* display = gdk_display_get_default();
    GdkClipboard* clipboard = gdk_display_get_clipboard(display);
    gdk_clipboard_set_text(clipboard, g_variant_get_string(parameter, NULL));
}

// Copy Link with Highlight: the page address with a text fragment
// (#:~:text=...) for the selected text, so the link opens scrolled to it and
// highlights it. Long selections use the start,end form.
static const char* copy_link_with_highlight_script = R"JS(
(() => {
  const text = window.getSelection().toString().trim().replace(/\s+/g, ' ');
  if (!text) return '';
  const enc = (t) => encodeURIComponent(t).replace(/-/g, '%2D').replace(/,/g, '%2C').replace(/&/g, '%26');
  const words = text.split(' ');
  const fragment = (text.length > 300 && words.length > 10)
    ? enc(words.slice(0, 5).join(' ')) + ',' + enc(words.slice(-5).join(' '))
    : enc(text);
  return location.href.split('#')[0] + '#:~:text=' + fragment;
})()
)JS";

void
copy_link_with_highlight(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    OrionWebviewTabContent* content = main_window_get_current_tab_content(win);
    if (!content) return;
    WebKitWebView* view = orion_webview_tab_content_get_webview(content);
    if (!view) return;
    webkit_web_view_evaluate_javascript(view, copy_link_with_highlight_script, -1, NULL, NULL, NULL,
        [](GObject* source, GAsyncResult* result, gpointer) {
            GError* err = NULL;
            JSCValue* value = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(source), result, &err);
            if (err) {
                orion::log_warning("copy link with highlight: %s", err->message);
                g_error_free(err);
                return;
            }
            defer([value]{ g_object_unref(value); });
            if (!jsc_value_is_string(value)) return;
            gchar* link = jsc_value_to_string(value);
            defer([link]{ g_free(link); });
            if (!link || !*link) return;
            gdk_clipboard_set_text(gdk_display_get_clipboard(gdk_display_get_default()), link);
        }, NULL);
}

void
reading_list_open_entry_new_tab_mark_read(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    orion::UpdateReadingListEntryQuery query{};
    query.id = orion::ReadingListEntryId(g_variant_get_int64(parameter));
    query.is_unread = false;
    query.update_is_unread = true;
    global_core_api->update_reading_list_entry(query, [](orion::Error err){VERIFY_LOG(err);});

    std::vector<orion::ReadingListEntryId> vec{
    orion::ReadingListEntryId(g_variant_get_int64(parameter))
    };

    orion::gtk::WeakRefWrapper weak_win(win);
    global_core_api->get_reading_list_entries(vec, [weak_win](orion::GetReadingListEntriesReply reply){
        VERIFY_LOG(reply.err);
        if(reply.entries.size() != 1) return;

        auto ptr = weak_win.lock();
        if(!ptr) return;
        MainWindow* win = MAIN_WINDOW(ptr.get()); 

        orion::ReadingListEntryDto item = reply.entries.at(0);
        OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
        orion_webview_tab_view_new_tab_with_uri(view, item.address.c_str());

    });
}

void
reading_list_open_entry_new_window_mark_read(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    orion::UpdateReadingListEntryQuery query{};
    query.id = orion::ReadingListEntryId(g_variant_get_int64(parameter));
    query.is_unread = false;
    query.update_is_unread = true;
    global_core_api->update_reading_list_entry(query, [](orion::Error err){VERIFY_LOG(err);});

    std::vector<orion::ReadingListEntryId> vec{
    orion::ReadingListEntryId(g_variant_get_int64(parameter))
    };

    orion::gtk::WeakRefWrapper weak_win(win);
    global_core_api->get_reading_list_entries(vec, [weak_win](orion::GetReadingListEntriesReply reply){
        VERIFY_LOG(reply.err);
        if(reply.entries.size() != 1) return;

        auto ptr = weak_win.lock();
        if(!ptr) return;
        MainWindow* win = MAIN_WINDOW(ptr.get()); 

        orion::ReadingListEntryDto item = reply.entries.at(0);

        orion::ProfileId profile_id = main_window_get_current_profile_id(win);

        // The reading list entry should always be opened in a new non-private window even
        // if the current window is private
        orion::CreateWindowQuery query{};
        query.icon_name = "window-flat-symbolic";
        query.profile_id = profile_id;
        query.is_tab_group = true; // this is never a saved window

        global_core_api->create_window(query, [address = std::move(item.address), profile_id](orion::CreateWindowReply reply){
            VERIFY_LOG(reply.err);
            orion::WindowId window_id = reply.id;
            orion::CreateTabQuery query{};
            query.uri = address;
            query.window_id = window_id;
            global_core_api->create_tab(query, [profile_id, window_id](orion::CreateTabReply reply){
                VERIFY_LOG(reply.err);
                MainWindow* new_win = main_window_new_from_backend(
                    g_application_get_default(), profile_id, window_id, orion::PrivateMode::no); // never private
                gtk_window_present(GTK_WINDOW(new_win));
            });
        });

    });
}

void
new_saved_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    // Saved Tab Group is never private
    orion::CreateWindowQuery query{
        .profile_id = main_window_get_current_profile_id(win),
        .template_name = _("Tab Group"),
        .icon_name = "window-flat-symbolic",
    };

    orion::gtk::WeakRefWrapper win_weak(win);

    global_core_api->create_window(query, [win_weak](orion::CreateWindowReply reply){
        VERIFY_LOG(reply.err);

        orion::CreateTabQuery query{
            .window_id = reply.id,
            .name = _("Start Page"),
            .uri = "orion://newtab/",
        };

        global_core_api->create_tab(query, [window_id=reply.id,win_weak](orion::CreateTabReply reply){
            VERIFY_LOG(reply.err);

            // Call to orion_webview_tab_container_set_last_active_time should not be needed here
            orion::UpdateWindowQuery query{
                .id = window_id,
                .selected_tab_id = reply.id,
                .update_selected_tab_id = true,
            };

            global_core_api->update_window(query, [win_weak,window_id](orion::Error err){
                VERIFY_LOG(err);

                // no need to unsuspend the tab here because new tabs are never suspended

                auto win_ptr = win_weak.lock();
                if (!win_ptr) return;
                MainWindow* main_window = MAIN_WINDOW(win_ptr.get());

                main_window_switch_to_window_id_in_place(main_window, window_id);
                edit_window_group_internal(window_id, main_window, true);
            });
        });
    });
}

static void
switch_to_bookmark_by_ctrl_num(MainWindow* win, int num)
{
    ProfileId profile_id = main_window_get_current_profile_id(win);
    WeakRefWrapper win_weak(win);

    global_core_api->get_bookmark_folder_id_by_type(profile_id, BookmarkFolderType::bookmarks_bar, 
        [win_weak,num](orion::GetBookmarkFolderIdByTypeReply reply){
            VERIFY_LOG(reply.err);

            auto win_strong = win_weak.lock();
            if (!win_strong) return;
            MainWindow* win = MAIN_WINDOW(win_strong.get());

            GetBookmarkIdsQuery query{
                .profile_id = main_window_get_current_profile_id(win),
                .parent_folder_id = reply.folder_id,
            };
            global_core_api->get_bookmark_ids(query, [num,win_weak](GetBookmarkIdsReply reply){
                VERIFY_LOG(reply.err);

                const std::vector<BookmarkId>& bookmark_ids = reply.ids;

                if (bookmark_ids.empty()) {
                    return;
                }

                size_t bookmark_index = static_cast<int64_t>(num) - 1;
                if (bookmark_index >= bookmark_ids.size()) {
                    bookmark_index = bookmark_ids.size() - 1;
                }

                BookmarkId bookmark_id = reply.ids.at(bookmark_index);

                GetBookmarksQuery query{
                    .ids = {bookmark_id},
                };

                global_core_api->get_bookmarks(query, [win_weak,bookmark_id](GetBookmarksReply reply){
                    VERIFY_LOG(reply.err);
                    if (reply.bookmarks.empty()) {
                        log_warning("switch_to_bookmark_by_ctrl_num: no such bookmark with id %lld", bookmark_id.value);
                        return;
                    }
                    auto win_strong = win_weak.lock();
                    if (!win_strong) return;
                    MainWindow* win = MAIN_WINDOW(win_strong.get());

                    BookmarkDto bookmark = reply.bookmarks.at(0);
                    main_window_load_bookmark(win, bookmark.address.c_str());
                });
            });
        });
}

static void
switch_to_tab_by_ctrl_num(MainWindow* win, int num)
{
    WindowId window_id = main_window_get_window_id(win);
    GetTabIdsQuery query{
        .window_id = window_id,
    };
    WeakRefWrapper win_weak(win);

    global_core_api->get_tab_ids(query, [num,win_weak](GetTabIdsReply reply){
        VERIFY_LOG(reply.err);

        auto win_strong = win_weak.lock();
        if (!win_strong) return;
        MainWindow* win = MAIN_WINDOW(win_strong.get());

        const std::vector<TabId>& tab_ids = reply.ids;

        if (tab_ids.empty()) {
            return;
        }

        size_t tab_index = static_cast<int64_t>(num) - 1;
        if (tab_index >= tab_ids.size()) {
            tab_index = tab_ids.size() - 1;
        }

        TabId tab_id = reply.ids.at(tab_index);
        switch_to_tab_internal(win, tab_id);
    });
}

static void
handle_ctrl_num_internal(MainWindow* win, int num)
{
    ProfileId profile_id = main_window_get_current_profile_id(win);
    WeakRefWrapper win_weak(win);

    // check use_ctrl_num_to_switch_tabs setting and act accordingly
    global_core_api->get_setting(
        profile_id,
        orion::settings::tabs::use_ctrl_1_to_9_to_switch_tabs,
        [win_weak,num](orion::GetSettingReply<bool> reply){
            VERIFY_LOG(reply.err);

            auto win_strong = win_weak.lock();
            if (!win_strong) return;
            MainWindow* win = MAIN_WINDOW(win_strong.get());

            if (reply.value) {
                switch_to_tab_by_ctrl_num(win, num);
            } else {
                switch_to_bookmark_by_ctrl_num(win, num);
            }
        });
}

void
handle_ctrl_num_1(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    handle_ctrl_num_internal(win, 1);
}

void
handle_ctrl_num_2(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    handle_ctrl_num_internal(win, 2);
}

void
handle_ctrl_num_3(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    handle_ctrl_num_internal(win, 3);
}

void
handle_ctrl_num_4(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    handle_ctrl_num_internal(win, 4);
}

void
handle_ctrl_num_5(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    handle_ctrl_num_internal(win, 5);
}

void
handle_ctrl_num_6(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    handle_ctrl_num_internal(win, 6);
}

void
handle_ctrl_num_7(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    handle_ctrl_num_internal(win, 7);
}

void
handle_ctrl_num_8(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    handle_ctrl_num_internal(win, 8);
}

void
handle_ctrl_num_9(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    // this should always switch to the last item (tab or bookmark) - use 0
    // which will underflow to SIZE_MAX in a controlled manner
    handle_ctrl_num_internal(win, 0);
}

void
select_address_entry(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    HeaderBar* header_bar = main_window_get_header_bar(win);
    GtkEntry* address_entry = header_bar_get_address_entry(header_bar);
    if(address_entry)
    {
        gtk_widget_grab_focus(GTK_WIDGET(address_entry));
    }
}

void
open_start_page(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    open_uri_in_current_tab(self, g_variant_new_string("orion://newtab/"), user_data);
}

void
show_page_tweaks(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    adw_dialog_present(page_tweaks_popover_new(), GTK_WIDGET(win));
}

void
show_privacy(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_show_privacy_popover(win);
}

void
show_kagi_privacy_pass(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    // TODO:
}

void
programmable_button_action(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);

    int64_t id_val = g_variant_get_int64(parameter);

    main_window_activate_programmable_button_action(win, orion::ProgrammableButtonId(id_val));
}

void
run_javascript_code(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);

    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
    AdwTabPage* page = orion_webview_tab_view_get_selected_page(view);
    OrionWebviewTabContainer* container = ORION_WEBVIEW_TAB_CONTAINER(adw_tab_page_get_child(page));
    OrionWebviewTabContent* content = orion_webview_tab_container_get_content(container);
    if(!content) return;

    GVariant* title_val = g_variant_get_child_value(parameter, 0);
    GVariant* script_val = g_variant_get_child_value(parameter, 1);
    GVariant* auto_open_sidebar_val = g_variant_get_child_value(parameter, 2);

    defer([title_val]{ g_variant_unref(title_val); });
    defer([script_val]{ g_variant_unref(script_val); });
    defer([auto_open_sidebar_val]{ g_variant_unref(auto_open_sidebar_val); });

    gsize script_len = 0;
    const gchar* script_c_str = g_variant_get_string(script_val, &script_len);

    gsize title_len = 0;
    const gchar* title_c_str = g_variant_get_string(title_val, &title_len);


    if(script_len)
    {
        std::string_view script_string(script_c_str, script_len);

        AdwOverlaySplitView* split_view = main_window_get_js_sidebar_split_view(MAIN_WINDOW(win));
        JsSidebar* js_sidebar = APP_JS_SIDEBAR(adw_overlay_split_view_get_sidebar(split_view));

        if(g_variant_get_boolean(auto_open_sidebar_val))
            adw_overlay_split_view_set_show_sidebar(split_view, TRUE);

        //TODO: title
        std::string script_with_epoch = orion::gtk::get_orion_internals_script(
            script_string,
            js_sidebar_start_operation(js_sidebar, title_c_str)
        );

        //we need to wrap this with a uuid setter
        orion_webview_tab_content_evaluate_javascript(
            content,
            script_with_epoch.c_str(),
            script_with_epoch.length(),
            PROGRAMMABLE_BUTTON_SCRIPT_WORLD,
            NULL,
            NULL,
            NULL,
            NULL);
    }
}

#ifndef NDEBUG
void
test_action(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
}
#endif



} // namespace orion::gtk::main_window
