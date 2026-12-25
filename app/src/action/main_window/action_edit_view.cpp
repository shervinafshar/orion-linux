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
#include "window/bookmarks_dialog.h"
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

namespace orion::gtk::main_window {

void
manage_profiles(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    auto dialog = bookmarks_dialog_new();
    bookmarks_dialog_sidebar_select(BOOKMARKS_DIALOG(dialog), 5);
    adw_dialog_present(dialog, GTK_WIDGET(win));
}

//-------------------------------------------------------------------------
// Main Menu: Edit
//-------------------------------------------------------------------------

void
undo_tab_close(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ChangeUndoRedoTabStepQuery query{
        .window_id = main_window_get_window_id(win),
        .is_undo = true,
    };
    global_core_api->change_undo_redo_tab_step(query, [](ChangeUndoRedoTabStepReply reply){
        VERIFY_LOG(reply.err);
    });
}

void
redo_tab_close(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ChangeUndoRedoTabStepQuery query{
        .window_id = main_window_get_window_id(win),
        .is_undo = false,
    };
    global_core_api->change_undo_redo_tab_step(query, [](ChangeUndoRedoTabStepReply reply){
        VERIFY_LOG(reply.err);
    });
}

void
cut(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
}

void
copy(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
}

static orion::Uri
get_current_page_uri(MainWindow* win)
{
    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
    orion::Uri uri = orion_webview_tab_view_get_uri(view);
    return uri;
}

static std::string
get_current_page_title(MainWindow* win)
{
    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
    const char* title = orion_webview_tab_view_get_title(view);
    return title ? std::string(title) : std::string();
}

void
copy_page_url(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    orion::Uri uri = get_current_page_uri(win);
    
    GdkDisplay* display = gdk_display_get_default();
    GdkClipboard* clipboard = gdk_display_get_clipboard(display);
    gdk_clipboard_set_text(clipboard, uri.uri().c_str());
}

void
copy_url_as_markdown(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    orion::Uri uri = get_current_page_uri(win);
    std::string title = get_current_page_title(win);
    std::string markdown = std::format("[{}]({})", title, uri.uri());

    GdkDisplay* display = gdk_display_get_default();
    GdkClipboard* clipboard = gdk_display_get_clipboard(display);
    gdk_clipboard_set_text(clipboard, markdown.c_str());
}

void
paste_and_go(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    GdkDisplay* display = gdk_display_get_default();
    GdkClipboard* clipboard = gdk_display_get_clipboard(display);

    gdk_clipboard_read_text_async(
        clipboard, nullptr, [](GObject* source_object, GAsyncResult* res, gpointer user_data) {
            GdkClipboard* clipboard = GDK_CLIPBOARD(source_object);
            char* text = gdk_clipboard_read_text_finish(clipboard, res, nullptr);
            defer([text] { g_free(text); });
            if (text) {
                MainWindow* win = MAIN_WINDOW(user_data);
                auto content = main_window_get_current_tab_content(win);
                orion::Uri uri = orion::Uri::parse(text);
                orion_webview_tab_content_load_uri(content, uri);
            }
        }, user_data);
}

void
paste(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
}

void
paste_and_match_style(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
}

void
select_all(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
}

void
find(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_show_find_bar(win);
}

void
find_next(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    if (!main_window_get_find_bar_visible(win))
    {
        main_window_show_find_bar(win);
        return;
    }
    OrionWebviewTabContent* content = main_window_get_current_tab_content(win);
    if (content) orion_webview_tab_content_find_next(content);
}

void
find_previous(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    if (!main_window_get_find_bar_visible(win))
    {
        main_window_show_find_bar(win);
        return;
    }
    OrionWebviewTabContent* content = main_window_get_current_tab_content(win);
    if (content) orion_webview_tab_content_find_previous(content);
}

void
find_ignore_case(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    GVariant* state = g_action_get_state(G_ACTION(self));
    gboolean new_state = !g_variant_get_boolean(state);
    g_variant_unref(state);
    g_simple_action_set_state(self, g_variant_new_boolean(new_state));

    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_refresh_find_search(win);
}

void
find_wrap_around(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    GVariant* state = g_action_get_state(G_ACTION(self));
    gboolean new_state = !g_variant_get_boolean(state);
    g_variant_unref(state);
    g_simple_action_set_state(self, g_variant_new_boolean(new_state));

    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_refresh_find_search(win);
}

void
find_match_mode(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    const char* selected = g_variant_get_string(parameter, NULL);
    g_simple_action_set_state(self, g_variant_new_string(selected));

    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_refresh_find_search(win);
}

void
use_selection_for_find(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    OrionWebviewTabContent* content = main_window_get_current_tab_content(win);
    if (!content) return;

    WeakRefWrapper win_weak(win);
    orion_webview_tab_content_get_selected_text(content, [win_weak](std::string text){
        auto win_strong = win_weak.lock();
        if (!win_strong) return;
        if (text.empty()) return;

        main_window_show_find_bar_with_text(MAIN_WINDOW(win_strong.get()), text);
    });
}

void
jump_to_selection(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    OrionWebviewTabContent* content = main_window_get_current_tab_content(win);
    if (!content) return;

    orion_webview_tab_content_scroll_to_selection(content);
}

void
show_spelling_and_grammar(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
	// TODO: Mac has a system dialog for this
}

void
check_document_now(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
	// TODO: Mac-specific
}

void
check_spelling_while_typing(GSimpleAction* action, GVariant* parameter, gpointer user_data)
{
}

void
check_grammar_with_spelling(GSimpleAction* action, GVariant* parameter, gpointer user_data)
{    
}

void
correct_spelling_automatically(GSimpleAction* action, GVariant* parameter, gpointer user_data)
{
}

void
smart_copy_paste(GSimpleAction* action, GVariant* parameter, gpointer user_data) {}

void
smart_quotes(GSimpleAction* action, GVariant* parameter, gpointer user_data) {}

void
smart_dashes(GSimpleAction* action, GVariant* parameter, gpointer user_data) {}

void
smart_links(GSimpleAction* action, GVariant* parameter, gpointer user_data) {}

void
data_detectors(GSimpleAction* action, GVariant* parameter, gpointer user_data) {}

void
text_replacement(GSimpleAction* action, GVariant* parameter, gpointer user_data) {}

//-------------------------------------------------------------------------
// Main Menu: View
//-------------------------------------------------------------------------

void
always_show_toolbar_in_fullscreen(GSimpleAction* action, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ProfileId profile_id = main_window_get_current_profile_id(win);

    global_core_api->toggle_setting(profile_id, settings::appearance::always_show_toolbar_in_fullscreen,
        [](SetSettingReply<bool> reply){
            VERIFY_LOG(reply.err);
        }
    );
}

void
always_show_tab_bar(GSimpleAction* action, GVariant* parameter, gpointer user_data) {}

void
bookmarks_bar_visibility(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    GVariant* state = g_action_get_state(G_ACTION(self));
    global_core_api->set_setting(main_window_get_current_profile_id(win), orion::settings::appearance::show_bookmarks_bar, !g_variant_get_boolean(state),
        [](orion::SetSettingReply<bool> reply){
            VERIFY_LOG(reply.err);
        });
    g_clear_pointer(&state, g_variant_unref);
}

void
toggle_show_status_bar_on_link_hover(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ProfileId profile_id = main_window_get_current_profile_id(win);

    global_core_api->toggle_setting(profile_id, settings::appearance::show_status_bar_on_link_hover,
        [](SetSettingReply<bool> reply){
            VERIFY_LOG(reply.err);
        }
    );
}

void
toggle_sidebar(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    gboolean show_sidebar = get_boolean_action_state(G_ACTION_MAP(win), "toggle-sidebar");
    main_window_toggle_show_sidebar_setting(win);

    std::string page_name = get_string_action_state(G_ACTION_MAP(win), "sidebar-type");
    settings::SidebarPage page_type = sidebar_page_name_to_page_type(page_name);
    std::string toggle_action = sidebar_page_type_to_toggle_action(page_type);

    Sidebar* sidebar = main_window_get_sidebar(win);
    sidebar_deactivate_other_page_toggles(sidebar, toggle_action.c_str());
    orion::gtk::set_boolean_action_state(G_ACTION_MAP(win), toggle_action.c_str(), !show_sidebar);
}

static void
toggle_sidebar_page(MainWindow* win, const char* target_page, const char* action_name)
{
    toggle_action_state(G_ACTION_MAP(win), action_name);
    Sidebar* sidebar = main_window_get_sidebar(win);
    sidebar_deactivate_other_page_toggles(sidebar, action_name);

    gboolean show_sidebar = get_boolean_action_state(G_ACTION_MAP(win), "toggle-sidebar");
    std::string current_page = get_string_action_state(G_ACTION_MAP(win), "sidebar-type");

    log_debug("toggle_sidebar_page: show_sidebar=%d page=%s->%s", show_sidebar, current_page.c_str(), target_page);

    if (show_sidebar && current_page == target_page) {
        // We should hide the sidebar
        main_window_toggle_show_sidebar_setting(win);
    } else {
        // We should ensure the sidebar is shown and switch to the target page
        main_window_switch_to_sidebar_page(win, target_page);
        if (!show_sidebar) {
            main_window_toggle_show_sidebar_setting(win);
        }
    }
}

void
toggle_windows_sidebar(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    toggle_sidebar_page(win, "windows", "toggle-windows-sidebar");
}

void
toggle_vertical_tabs_sidebar(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    toggle_sidebar_page(win, "tabs", "toggle-vertical-tabs-sidebar");
}

void
toggle_bookmarks_sidebar(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    toggle_sidebar_page(win, "bookmarks", "toggle-bookmarks-sidebar");
}

void
toggle_reading_list_sidebar(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    toggle_sidebar_page(win, "reading_list", "toggle-reading-list-sidebar");
}

void
toggle_reader(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_toggle_reader(win);
}

void
exit_reader_mode(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_exit_reader_mode(win);
}

void
show_tab_overview(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_show_tab_overview(win);
}


} // namespace orion::gtk::main_window
