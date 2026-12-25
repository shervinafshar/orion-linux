#define ENABLE_VERBOSE_LOGS 0

#include "action_internal.h"
#include "window/customize_toolbar_dialog.h"
#include "window/import_from_url_dialog.h"
#include "window/summary_unavailable_dialog.h"
#include <adwaita.h>
#include <common/src/defer.h>
#include <rfl.hpp>

namespace orion::gtk::main_window {

enum class AdjacentTabGroupDirection { previous, next };

void
go_to_adjacent_tab_group(MainWindow* win, AdjacentTabGroupDirection direction)
{
    orion::ProfileId profile_id = main_window_get_current_profile_id(win);
    orion::WindowId window_id = main_window_get_window_id(win);
    orion::gtk::WeakRefWrapper weak_win(win);

    global_core_api->get_window_ids({.profile_id=profile_id},
        [window_id,direction,weak_win](orion::GetWindowIdsReply reply){

        VERIFY_LOG(reply.err);
        auto win_ref = weak_win.lock();
        if(!win_ref) return;
        MainWindow* win = MAIN_WINDOW(win_ref.get());

        if (reply.ids.size() <= 1) return; // No other windows to switch to
        auto it = std::find(reply.ids.begin(), reply.ids.end(), window_id);
        if (it == reply.ids.end()) {
            orion::log_error("Current window ID not found in the list of window IDs");
            return;
        }
        auto current_index = static_cast<size_t>(std::distance(reply.ids.begin(), it));
        if (current_index >= reply.ids.size()) {
            orion::log_error("Current index is out of bounds");
            return;
        }
        size_t target_index;
        if (direction == AdjacentTabGroupDirection::next) {
            target_index = (current_index + 1) % reply.ids.size();
        } else {
            target_index = (current_index == 0) ? reply.ids.size() - 1 : current_index - 1;
        }
        if (target_index == current_index || target_index >= reply.ids.size()) {
            orion::log_warning("Target index is out of bounds or the same as current index");
            return;
        }
        
        main_window_switch_to_window_id_in_place(win, reply.ids.at(target_index));
    });
}

void
go_to_previous_tab_group(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    go_to_adjacent_tab_group(win, AdjacentTabGroupDirection::previous);
}

void
go_to_next_tab_group(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    go_to_adjacent_tab_group(win, AdjacentTabGroupDirection::next);
}

void
pin_current_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    AdwTabView* view = orion_webview_tab_view_get_actual_view(main_window_get_webview_tab_view(win));
    AdwTabPage* page = adw_tab_view_get_selected_page(view);
    OrionWebviewTabContainer* container = ORION_WEBVIEW_TAB_CONTAINER(adw_tab_page_get_child(page));
    orion::UpdateTabQuery query{};
    query.id = orion_webview_tab_container_get_id(container);
    query.window_id = main_window_get_window_id(win);
    query.is_pinned = !adw_tab_page_get_pinned(page);
    query.update_is_pinned = true;
    global_core_api->update_tab(query, [](orion::Error err){VERIFY_LOG(err);});
}

void
suspend_current_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    TabId tab_id = main_window_get_current_tab_id(win);
    suspend_tabs_internal(win, {tab_id});
}

//-------------------------------------------------------------------------
// Toolbar
//-------------------------------------------------------------------------

void
use_mini_toolbar(GSimpleAction* action, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ProfileId profile_id = main_window_get_current_profile_id(win);

    GVariant* state = g_action_get_state(G_ACTION(action));
    defer([state]{ g_variant_unref(state); });

    global_core_api->set_setting(
        profile_id,
        orion::settings::tabs::use_mini_toolbar,
        !g_variant_get_boolean(state),
        [](orion::SetSettingReply<bool> reply){
            VERIFY_LOG(reply.err);
        });
}

void
toolbar_item_style(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    const char* parameter_string = g_variant_get_string(parameter, NULL);
    char* end;
    int val = strtol(parameter_string, &end, 10);
    if((size_t)(end-parameter_string)!=strlen(parameter_string))
    {
        orion::log_debug("programming error: toolbar_item_style action got passed a bad string: \"%s\"", parameter_string);
        return;
    }
    orion::settings::ToolbarItemStyle style = orion::settings::ToolbarItemStyle(val);
    orion::ProfileId profile_id = main_window_get_current_profile_id(win);
    global_core_api->set_setting(profile_id, orion::settings::appearance::toolbar_item_style, style,
        [](orion::SetSettingReply<orion::settings::ToolbarItemStyle> reply){
            VERIFY_LOG(reply.err);
        });
}

void
reset_toolbar(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ProfileId profile_id = main_window_get_current_profile_id(win);

    // Reset both Standard and Compact Tab layout
    orion::ResetToolbarItemsQuery query{
        .profile_id = profile_id,
        .is_compact_tab_layout = false,
        .in_toolbar = true,
        .in_overflow_menu = true, // reset overflow menu items too
    };

    global_core_api->reset_toolbar_items(query, [profile_id](orion::Error err){
        VERIFY_LOG(err);

        orion::log_debug("reset_toolbar: tab_layout=standard");

        orion::ResetToolbarItemsQuery query{
            .profile_id = profile_id,
            .is_compact_tab_layout = true,
            .in_toolbar = true,
            .in_overflow_menu = true, // reset overflow menu items too
        };

        global_core_api->reset_toolbar_items(query, [](orion::Error err){
            VERIFY_LOG(err);

            orion::log_debug("reset_toolbar: tab_layout=compact");
        });
    });
}

void
move_toolbar_item_to_overflow_menu(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    auto id = static_cast<orion::ToolbarItemId>(g_variant_get_int64(parameter));
    orion::UpdateToolbarItemQuery query{
        .id = id,
        .in_overflow_menu = true,
        .update_in_overflow_menu = true,
    };
    global_core_api->update_toolbar_item(query, [](orion::Error err){
        VERIFY_LOG(err);
    });
}

void
remove_toolbar_item(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    auto id = static_cast<orion::ToolbarItemId>(g_variant_get_int64(parameter));
    global_core_api->delete_toolbar_items({id}, [id](orion::Error err){
        VERIFY_LOG(err);
        orion::log_debug("remove_toolbar_item: id=%lld", id.value);
    });
}

//-------------------------------------------------------------------------
// More Tools menu
//-------------------------------------------------------------------------

namespace {
    struct ImportButtonContextData {
        orion::ProgrammableButtonId id{};
        orion::ProfileId profile_id{};
        // char* buffer;
        // gssize buffer_size;
    };
};

static void
load_contents_cb(GObject* source, GAsyncResult* res, gpointer data)
{
    ImportButtonContextData* context_data = static_cast<ImportButtonContextData*>(data);
    defer([context_data]{ delete context_data; });
    
    char* contents = NULL;
    gsize length = 0;
    GError* err = NULL;
    if(!g_file_load_contents_finish(G_FILE(source), res, &contents, &length, NULL, &err))
    {
        orion::log_error("%s", err->message);
        g_error_free(err);
        return;
    }
    defer([contents]{ g_free(contents); });

    auto result = rfl::json::read<orion::ProgrammableButtonDto>(contents);
    if(!result.has_value()) {
        return;
    }
    
    if (context_data->id.value == 0) {
        // Create new button
        orion::ProgrammableButtonDto& dto = result.value();

        orion::CreateProgrammableButtonQuery query{
            .id = context_data->id,
            .profile_id = context_data->profile_id,
            .title = dto.title,
            .icon_string = dto.icon_string,
            .action_type = dto.action_type,
            .action_string = dto.action_string,
            .keyboard_shortcut = dto.keyboard_shortcut,
            // Add to the end of the toolbar, this can be improved in the future mimicking Mac behavior
            .next_item_id = ToolbarItemId{0},
            .in_overflow_menu = false,
        };

        global_core_api->create_programmable_button(query, [](orion::Error err){ VERIFY_LOG(err); });
    } else {
        // Update existing button
        orion::ProgrammableButtonDto& dto = result.value();

        orion::UpdateProgrammableButtonQuery query{};
        query.id = context_data->id;

        query.update_title = true;
        query.title = dto.title;
        query.update_icon_string = true;
        query.icon_string = dto.icon_string;
        query.update_action_type = true;
        query.action_type = dto.action_type;
        query.update_action_string = true;
        query.action_string = dto.action_string;
        query.update_keyboard_shortcut = true;
        query.keyboard_shortcut = dto.keyboard_shortcut;

        global_core_api->update_programmable_button(query, [](orion::Error err){ VERIFY_LOG(err); });
    }
}

static void
on_import_button_from_url_dialog_finished(
    ImportFromUrlDialog* dialog, const gchar* url, ImportButtonContextData* context_data)
{
    if(url)
    {
        GFile* file = g_file_new_for_uri(url);
        // Create a copy to avoid lifetime issues
        ImportButtonContextData* new_context_data = new ImportButtonContextData{
            .id = context_data->id,
            .profile_id = context_data->profile_id,
        };
        g_file_load_contents_async(file, NULL, load_contents_cb, new_context_data);
    }
}

void
import_button_from_url_impl(MainWindow* win, orion::ProgrammableButtonId button_id)
{
    orion::ProfileId profile_id = main_window_get_current_profile_id(win);
    AdwDialog* dialog = import_from_url_dialog_new();
    ImportButtonContextData* context_data = new ImportButtonContextData{
        .id = button_id,
        .profile_id = profile_id
    };
    g_signal_connect_data(dialog, "finished", G_CALLBACK(on_import_button_from_url_dialog_finished), context_data,
        [](gpointer data, GClosure* closure){
            delete static_cast<ImportButtonContextData*>(data);
        }, G_CONNECT_DEFAULT);

    adw_dialog_present(dialog, GTK_WIDGET(win));
}

void
import_button_from_url(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    // Popdown ProgrammableButtonPopover (if any)
    main_window_popdown_all_popovers(MAIN_WINDOW(user_data));
    import_button_from_url_impl(MAIN_WINDOW(user_data), orion::ProgrammableButtonId(g_variant_get_int64(parameter)));
}

void
import_button_from_url_create(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    import_button_from_url_impl(MAIN_WINDOW(user_data), orion::ProgrammableButtonId(0)); // empty ID for new button
}

static void
open_cb(GObject* source, GAsyncResult* res, gpointer data)
{
    ImportButtonContextData* context_data = static_cast<ImportButtonContextData*>(data);

    GError* err = NULL;
    GFile* file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), res, &err);
    if(!file)
    {
        orion::log_error("%s", err->message);
        g_error_free(err);
        delete context_data;
        return;
    }
    defer([file]{ g_object_unref(file); });

    g_file_load_contents_async(file, NULL, load_contents_cb, context_data);
}

static void
import_button_from_file_impl(MainWindow* win, orion::ProgrammableButtonId button_id)
{
    orion::ProfileId profile_id = main_window_get_current_profile_id(win);
    GtkFileDialog* dialog = gtk_file_dialog_new();

    GtkFileFilter* filter = gtk_file_filter_new();
    gtk_file_filter_add_suffix(filter, "json");
    gtk_file_dialog_set_default_filter(dialog, filter);
    g_object_unref(filter);

    ImportButtonContextData* data = new ImportButtonContextData({
        .id = button_id,
        .profile_id = profile_id,
    });

    gtk_file_dialog_open(dialog, GTK_WINDOW(win), NULL, open_cb, data);
}

void
import_button_from_file(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    // Popdown ProgrammableButtonPopover (if any)
    main_window_popdown_all_popovers(MAIN_WINDOW(user_data));
    import_button_from_file_impl(MAIN_WINDOW(user_data), orion::ProgrammableButtonId(g_variant_get_int64(parameter)));
}

void
import_button_from_file_create(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    import_button_from_file_impl(MAIN_WINDOW(user_data), orion::ProgrammableButtonId(0)); // empty ID for new button
}

static void
write_cb(GObject* source, GAsyncResult* res, gpointer data)
{
    std::string* string = static_cast<std::string*>(data);
    defer([string]{ delete string; });

    GError* err = NULL;
    if(!g_file_replace_contents_finish(G_FILE(source), res, NULL, &err))
    {
        orion::log_error("%s", err->message);
        g_error_free(err);
    }
}

static void
export_button_to_file_dialog_finished(GObject* source, GAsyncResult* res, gpointer data)
{
    std::string* string = static_cast<std::string*>(data);

    GError* err = NULL;
    GFile* file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), res, &err);
    if(err)
    {
        orion::log_error("%s", err->message);
        g_error_free(err);
        delete string;
        return;
    }
    defer([file]{ g_object_unref(file); });

    g_file_replace_contents_async(file, string->c_str(), string->length(), NULL, FALSE,
        G_FILE_CREATE_REPLACE_DESTINATION, NULL, write_cb, string);
}

void
export_button_to_file(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    // Popdown ProgrammableButtonPopover (if any)
    main_window_popdown_all_popovers(MAIN_WINDOW(user_data));
    orion::gtk::WeakRefWrapper win_weak(user_data);

    orion::GetProgrammableButtonsQuery query;
    query.ids = {orion::ProgrammableButtonId(g_variant_get_int64(parameter))};

    global_core_api->get_programmable_buttons(query, [win_weak](orion::GetProgrammableButtonsReply reply){
        VERIFY_LOG(reply.err);
        
        if(reply.items.empty()) return;
        std::string* string = new std::string(rfl::json::write(reply.items.at(0)));

        GtkFileDialog* dialog = gtk_file_dialog_new();
        std::string title = "button"; //TODO: quite likely add this field to it all

        GFile* file = g_file_new_build_filename(g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD), (title+".json").c_str(), NULL);
        gtk_file_dialog_set_initial_file(dialog, file);
        g_object_unref(file);
        auto win_strong = win_weak.lock();
        gtk_file_dialog_save(dialog, GTK_WINDOW(win_strong.get()), NULL, export_button_to_file_dialog_finished, string);
        g_object_unref(dialog);
    });
}

void
customize_menu(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    orion::ProfileId profile_id = main_window_get_current_profile_id(win);
    orion::gtk::WeakRefWrapper win_weak(win);

    global_core_api->get_setting(profile_id, orion::settings::tabs::tab_layout,
    [win_weak](orion::GetSettingReply<orion::settings::TabLayout> reply){
        VERIFY_LOG(reply.err);
        bool is_compact_tab_layout = (reply.value == orion::settings::TabLayout::compact);
        auto win_strong = win_weak.lock();
        if (!win_strong) return;
        MainWindow* win = MAIN_WINDOW(win_strong.get());
        adw_dialog_present(customize_toolbar_dialog_new(is_compact_tab_layout), GTK_WIDGET(win));
    });
}

void
edit_programmable_button(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_on_edit_programmable_button(win, orion::ProgrammableButtonId(g_variant_get_int64(parameter)));
}

void
summarize_page(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    adw_dialog_present(summary_unavailable_dialog_new(), GTK_WIDGET(win));
}


} // namespace orion::gtk::main_window
