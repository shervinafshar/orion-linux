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
#include "window/add_bookmark_dialog.h"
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

namespace orion::gtk::main_window {

//-------------------------------------------------------------------------
// Tabs
//-------------------------------------------------------------------------

static void
bookmark_tab_internal(MainWindow* win, TabId tab_id, TabType type)
{
    WeakRefWrapper win_weak(win);

    global_core_api->get_tabs({tab_id}, [win_weak,type](GetTabsReply reply){
        VERIFY_LOG(reply.err);
        if (reply.tabs.empty()) return;
        TabDto tab = reply.tabs.at(0);

        global_core_api->get_descendant_tab_ids(tab.id, [win_weak,tab,type](GetDescendantTabIdsReply reply){
            VERIFY_LOG(reply.err);

            auto win_strong = win_weak.lock();
            if (!win_strong) return;
            MainWindow* win = MAIN_WINDOW(win_strong.get());

            if (type == TabType::normal) {
                adw_dialog_present(add_bookmark_dialog_new_init_from_tab_dto(tab), GTK_WIDGET(win));
            } else if (type == TabType::tree) {
                std::vector<TabId> tab_ids_to_bookmark;
                tab_ids_to_bookmark.push_back(tab.id);
                for (TabId descendant_id : reply.descendant_tab_ids) {
                    tab_ids_to_bookmark.push_back(descendant_id);
                }

                std::string folder_name = _("Saved Tabs");

                AddBookmarksForTabsDialog* dialog = ADD_BOOKMARKS_FOR_TABS_DIALOG(add_bookmarks_for_tabs_dialog_new());
                add_bookmarks_for_tabs_dialog_set_source_tab_ids(dialog, tab_ids_to_bookmark);
                add_bookmarks_for_tabs_dialog_set_target_folder_name(dialog, folder_name.c_str());
                adw_dialog_present(ADW_DIALOG(dialog), GTK_WIDGET(win));
            } else {
                log_error("bookmark_tab_internal: unknown TabType %lld", static_cast<int64_t>(type));
            }
        });
    });
}

void
bookmark_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    TabId id{g_variant_get_int64(parameter)};
    bookmark_tab_internal(win, id, TabType::normal);
}

// Tab menu "Add to Favorites": the tab's page joins the Bookmarks Bar (sidebar favourite tiles)
void
add_tab_to_favorites(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    TabId id{g_variant_get_int64(parameter)};
    ProfileId profile_id = main_window_get_current_profile_id(win);

    global_core_api->get_tabs({id}, [profile_id](GetTabsReply reply){
        VERIFY_LOG(reply.err);
        if (reply.err || reply.tabs.empty()) return;
        const TabDto& tab = reply.tabs.at(0);
        orion::favorites::add(profile_id, tab.name, tab.uri);
    });
}

// Tile menu "Remove from Favorites": parameter is the id of the bookmark the tile shows
void
remove_favorite_bookmark(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    BookmarkId id{g_variant_get_int64(parameter)};
    if (id == BookmarkId(0)) return;
    global_core_api->delete_bookmarks({id}, [](Error err) { VERIFY_LOG(err); });
}

// Tab menu "Remove from Favorites": parameter is the page URL; removes every favourite covering it
void
remove_from_favorites(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    const gchar* url = g_variant_get_string(parameter, NULL);
    if (!url || !*url) return;
    orion::favorites::remove(main_window_get_current_profile_id(win), url);
}

void
bookmark_tab_tree(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    TabId id{g_variant_get_int64(parameter)};
    bookmark_tab_internal(win, id, TabType::tree);
}

void
duplicate_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    orion::TabId id = orion::TabId(g_variant_get_int64(parameter));
    orion::DuplicateTabQuery query{};
    query.id = id;
    global_core_api->duplicate_tab(query, [](orion::DuplicateTabReply reply){VERIFY_LOG(reply.err);});
}

static void
move_tab_to_window_internal(MainWindow* win, TabId tab_id, WindowId target_window_id, TabType type)
{
    global_core_api->get_tabs({tab_id}, [tab_id, target_window_id, type](GetTabsReply reply){
        VERIFY_LOG(reply.err);

        if(!reply.tabs.size())
        {
            return;
        }
        WindowId source_window_id = reply.tabs.at(0).window_id;

        MoveTabQuery query{};
        query.tab_id = tab_id;
        query.parent_tab_id = TabId(0);
        query.after_tab_id = TabId(0);
        query.target_window_id = target_window_id;
        query.is_nested_tabs_operation = type == TabType::tree;
        global_core_api->move_tab(query, [source_window_id](Error err){
            VERIFY_LOG(err);

            global_core_api->get_windows({source_window_id}, [](GetWindowsReply reply){
                VERIFY_LOG(reply.err);
                if (reply.windows.empty()) return;
                const WindowDto& source_window = reply.windows.at(0);
                if (source_window.num_tabs > 0) return;
                if (source_window.is_tab_group) {
                    // the source window is unsaved tab group and this was its last tab, close the tab group
                    std::vector<UiWindowId> ui_window_ids = global_core_api->get_ui_windows_by_window_id(source_window.id);
                    for (UiWindowId ui_window_id : ui_window_ids) {
                        MainWindow* main_win = MAIN_WINDOW(ui_window_id.value);
                        main_window_close(main_win);
                    }
                } else {
                    // the source window is saved window, create Start Page tab in it
                    CreateTabQuery query{
                        .window_id = source_window.id,
                        .uri = "orion://newtab/",
                    };
                    global_core_api->create_tab(query, [](CreateTabReply reply){
                        VERIFY_LOG(reply.err);
                    });
                }
            });
        });
    });
}

void
move_tab_to_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    TabId tab_id{};
    WindowId target_window_id{};
    g_variant_get(parameter, "(xx)", &tab_id.value, &target_window_id.value);

    move_tab_to_window_internal(win, tab_id, target_window_id, TabType::normal);
}

void
move_tab_tree_to_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    TabId tab_id{};
    WindowId target_window_id{};
    g_variant_get(parameter, "(xx)", &tab_id.value, &target_window_id.value);

    move_tab_to_window_internal(win, tab_id, target_window_id, TabType::tree);
}

static void
move_tab_to_new_window_internal(TabId tab_id, ProfileId profile_id, TabType tab_type)
{
    global_core_api->get_tabs({tab_id}, [tab_id,profile_id,tab_type](GetTabsReply reply){
        VERIFY_LOG(reply.err);
        if (reply.tabs.empty()) {
            log_warning("move_tab_to_new_window_internal: tab %lld not found",
                tab_id.value
            );
            return;
        }
        const orion::TabDto& tab = reply.tabs.at(0);
        if (tab.is_pinned) {
            log_warning("move_tab_to_new_window_internal: tab %lld is pinned, cannot move to new window",
                tab_id.value
            );
            return;
        }

        global_core_api->get_windows({tab.window_id}, [tab,profile_id,tab_id,tab_type](GetWindowsReply reply){
            VERIFY_LOG(reply.err);
            if (reply.windows.empty()) {
                log_warning("move_tab_to_new_window_internal: source window %lld not found",
                    tab.window_id.value
                );
                return;
            }
            const orion::WindowDto& source_window = reply.windows.at(0);

            // The newly created window must be private if the tab is being moved from a private window
            CreateWindowQuery query{
                .profile_id = profile_id,
                .icon_name = "window-flat-symbolic",
                .is_tab_group = true,
                .is_private = source_window.is_private,
            };

            orion::PrivateMode private_mode = source_window.is_private
                ? orion::PrivateMode::yes
                : orion::PrivateMode::no;

            global_core_api->create_window(query, [tab_id,profile_id,tab_type,private_mode](CreateWindowReply reply){

                VERIFY_LOG(reply.err);

                WindowId new_window_id = reply.id;

                MoveTabQuery query{};
                query.tab_id = tab_id;
                query.after_tab_id = TabId(0);
                query.parent_tab_id = TabId(0);
                query.target_window_id = new_window_id;
                query.is_nested_tabs_operation = tab_type == TabType::tree;
                global_core_api->move_tab(query, [new_window_id,profile_id,private_mode](Error err){
                    VERIFY_LOG(err);

                    MainWindow* win = main_window_new(
                        g_application_get_default(), profile_id, new_window_id, private_mode);
                    gtk_window_present(GTK_WINDOW(win));
                });
            });
        });
    });
}

void
move_tab_to_new_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    TabId tab_id = static_cast<TabId>(g_variant_get_int64(parameter));
    ProfileId profile_id = main_window_get_current_profile_id(win);

    move_tab_to_new_window_internal(tab_id, profile_id, TabType::normal);
}

void
move_tab_tree_to_new_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    TabId tab_id = static_cast<TabId>(g_variant_get_int64(parameter));
    ProfileId profile_id = main_window_get_current_profile_id(win);

    move_tab_to_new_window_internal(tab_id, profile_id, TabType::tree);
}

static void
move_tab_to_new_in_place_window_internal(
    TabId tab_id, ProfileId profile_id, MainWindow* win, TabType tab_type)
{
    WeakRefWrapper win_weak(win);
    
    global_core_api->get_tabs({tab_id}, [tab_id,profile_id,win_weak,tab_type](GetTabsReply reply){
        VERIFY_LOG(reply.err);
        if (reply.tabs.empty()) {
            log_warning("move_tab_to_new_in_place_window_internal: tab %lld not found",
                tab_id.value
            );
            return;
        }
        const orion::TabDto& tab = reply.tabs.at(0);
        if (tab.is_pinned) {
            log_warning("move_tab_to_new_in_place_window_internal: tab %lld is pinned, cannot move to new window", 
                tab_id.value
            );
            return;
        }

        global_core_api->get_windows({tab.window_id}, [tab,profile_id,win_weak,tab_id,tab_type](GetWindowsReply reply){
            VERIFY_LOG(reply.err);
            if (reply.windows.empty()) {
                log_warning("move_tab_to_new_in_place_window_internal: source window %lld not found",
                    tab.window_id.value
                );
                return;
            }
            const orion::WindowDto& source_window = reply.windows.at(0);

            profile::find_unique_window_name(
                profile_id,
                orion::PrivateMode::no,
                [profile_id,tab_id,win_weak,tab_type,source_window](std::string unique_name){

                // The newly created window must be private if the tab is being moved from a private window
                CreateWindowQuery query{
                    .profile_id = profile_id,
                    .name = unique_name,
                    .icon_name = "window-flat-symbolic",
                    .is_tab_group = false, // saved tab group
                    .is_private = source_window.is_private,
                };

                global_core_api->create_window(query, [tab_id,profile_id,win_weak,tab_type](CreateWindowReply reply){
                    VERIFY_LOG(reply.err);

                    WindowId new_window_id = reply.id;

                    MoveTabQuery query{};
                    query.tab_id = tab_id;
                    query.after_tab_id = TabId(0);
                    query.parent_tab_id = TabId(0);
                    query.target_window_id = new_window_id;
                    query.is_nested_tabs_operation = tab_type == TabType::tree;
                    global_core_api->move_tab(query, [new_window_id, win_weak](Error err){
                        VERIFY_LOG(err);

                        auto win_strong = win_weak.lock();
                        if (!win_strong) return;
                        MainWindow* win = MAIN_WINDOW(win_strong.get());
                        
                        // switch to the new tab group in the same UI window
                        main_window_switch_to_window_id_in_place(win, new_window_id);
                    });
                });
            });
        });
    });
}

// Creates a new Saved Tab Group (saved window) and moves the tab to it.
void
move_tab_to_new_in_place_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    TabId tab_id = static_cast<TabId>(g_variant_get_int64(parameter));
    ProfileId profile_id = main_window_get_current_profile_id(win);

    move_tab_to_new_in_place_window_internal(tab_id, profile_id, win, TabType::normal);
}

void
move_tab_tree_to_new_in_place_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    TabId tab_id = static_cast<TabId>(g_variant_get_int64(parameter));
    ProfileId profile_id = main_window_get_current_profile_id(win);

    move_tab_to_new_in_place_window_internal(tab_id, profile_id, win, TabType::tree);
}

static void
move_tab_to_window_in_another_profile(
    TabId tab_id, WindowId target_window_id, ProfileId target_profile_id, TabType type)
{
    MoveTabQuery query{};
    query.tab_id = tab_id;
    query.target_window_id = target_window_id;
    query.is_nested_tabs_operation = type == TabType::tree;
    query.after_tab_id = TabId(0);
    query.parent_tab_id = TabId(0);

    global_core_api->move_tab(query, [target_window_id, tab_id](Error err){
        VERIFY_LOG(err);

        // Call to orion_webview_tab_container_set_last_active_time should not be needed here
        UpdateWindowQuery query{
            .id = target_window_id,
            .selected_tab_id = tab_id,
            .update_selected_tab_id = true,
        };

        global_core_api->update_window(query, [target_window_id](Error err){
            VERIFY_LOG(err);
            
            open_window_in_separate_window_or_switch_to_existing_internal(target_window_id);
        });
    });
}

static void
move_tab_to_profile_internal(TabId tab_id, ProfileId target_profile_id, TabType type)
{
    global_core_api->get_profiles({target_profile_id},
        [tab_id,target_profile_id,type](GetProfilesReply reply){
            VERIFY_LOG(reply.err);
            if (reply.profiles.empty()) {
                log_warning("move_tab_to_profile: target profile %lld not found", target_profile_id.value);
                return;
            }
            const orion::ProfileDto& target_profile = reply.profiles.at(0);
            
            global_core_api->get_window_ids({.profile_id=target_profile_id},
                [tab_id,target_profile,type](GetWindowIdsReply reply){
                    VERIFY_LOG(reply.err);

                    // The tab should always be moved to a normal non-private window even if its source window
                    // is private

                    if (reply.ids.empty()) {
                        // No windows in the target profile yet
                        CreateWindowQuery query{
                            .profile_id = target_profile.id,
                            .icon_name = "window-flat-symbolic",
                            .is_tab_group = true,
                        };

                        global_core_api->create_window(query,
                            [tab_id,target_profile,type](CreateWindowReply reply){
                                VERIFY_LOG(reply.err);
                                WindowId target_window_id = reply.id;
                                move_tab_to_window_in_another_profile(tab_id, target_window_id, target_profile.id, type);
                            });
                        return;
                    }

                    WindowId target_window_id = target_profile.selected_window_id;

                    // fall back to the first window if the selected window is not available
                    if (target_window_id.value == 0 || std::find(reply.ids.begin(), reply.ids.end(), target_window_id) == reply.ids.end()) {
                        target_window_id = reply.ids.at(0);
                    }

                    move_tab_to_window_in_another_profile(tab_id, target_window_id, target_profile.id, type);
                });
        });
}

void
move_tab_to_profile(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    TabId tab_id{};
    ProfileId target_profile_id{};
    g_variant_get(parameter, "(xx)", &tab_id.value, &target_profile_id.value);

    move_tab_to_profile_internal(tab_id, target_profile_id, TabType::normal);
}

void
move_tab_tree_to_profile(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    TabId tab_id{};
    ProfileId target_profile_id{};
    g_variant_get(parameter, "(xx)", &tab_id.value, &target_profile_id.value);

    move_tab_to_profile_internal(tab_id, target_profile_id, TabType::tree);
}

void
pin_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    orion::TabId id = orion::TabId(g_variant_get_int64(parameter));
    orion::WindowId window_id = main_window_get_window_id(win);

    orion::UpdateTabQuery query{};
    query.id = id;
    global_core_api->get_tabs({id}, [window_id](orion::GetTabsReply reply){
        VERIFY_LOG(reply.err);
        if(reply.tabs.size()<1) return;

        orion::TabDto& tab = reply.tabs.at(0);
        orion::UpdateTabQuery query{};
        query.id = tab.id;
        query.window_id = window_id;
        query.is_pinned = !tab.is_pinned;
        query.update_is_pinned = true;
        
        global_core_api->update_tab(query, [](orion::Error err){VERIFY_LOG(err);});
    });
}

void
reload_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    orion::TabId id = orion::TabId(g_variant_get_int64(parameter));
    main_window_reload_tab_by_tab_id(win, id);
}

void
duplicate_current_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    AdwTabView* view = orion_webview_tab_view_get_actual_view(main_window_get_webview_tab_view(win));
    AdwTabPage* page = adw_tab_view_get_selected_page(view);
    OrionWebviewTabContainer* container = ORION_WEBVIEW_TAB_CONTAINER(adw_tab_page_get_child(page));
    orion::TabId tab_id = orion_webview_tab_container_get_id(container);

    orion::DuplicateTabQuery query{};
    query.id = tab_id;
    global_core_api->duplicate_tab(query, [](orion::DuplicateTabReply reply){VERIFY_LOG(reply.err);});
}

void
suspend_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    TabId tab_id = TabId(g_variant_get_int64(parameter));
    suspend_tabs_internal(win, {tab_id});
}

static void
suspend_tab_tree_internal(TabId tab_id, MainWindow* win)
{
    WeakRefWrapper win_weak(win);

    global_core_api->get_descendant_tab_ids(tab_id, [tab_id,win_weak](GetDescendantTabIdsReply reply){
        VERIFY_LOG(reply.err);

        std::vector<TabId> tab_ids_to_suspend;
        tab_ids_to_suspend.push_back(tab_id);
        for (TabId descendant_id : reply.descendant_tab_ids) {
            tab_ids_to_suspend.push_back(descendant_id);
        }

        auto win_strong = win_weak.lock();
        if (!win_strong) return;
        MainWindow* win = MAIN_WINDOW(win_strong.get());
        
        suspend_tabs_internal(win, tab_ids_to_suspend);
    });
}

void
suspend_tab_tree(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    TabId tab_id = TabId(g_variant_get_int64(parameter));
    suspend_tab_tree_internal(tab_id, win);
}

void
suspend_current_tab_tree(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    TabId tab_id = main_window_get_current_tab_id(win);
    suspend_tab_tree_internal(tab_id, win);
}

void
suspend_other_tabs(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    orion::TabId tab_id = orion::TabId(g_variant_get_int64(parameter));
    orion::GetOtherTabIdsQuery query{
        .exclude_tab_id = tab_id,
    };
    orion::gtk::WeakRefWrapper win_weak(win);

    global_core_api->get_other_tab_ids(query, [win_weak](orion::GetOtherTabIdsReply reply){
        VERIFY_LOG(reply.err);
        if (reply.other_tab_ids.empty()) return;

        auto win_strong = win_weak.lock();
        if (!win_strong) return;
        MainWindow* win = MAIN_WINDOW(win_strong.get());

        suspend_tabs_internal(win, reply.other_tab_ids);
    });
}

// In Low Power Mode, tabs that are inactive for this long will automatically be suspended
const int64_t SUSPEND_THRESHOLD_SECONDS = 5 * 60; // 5 minutes

void
suspend_non_active_non_pinned_tabs(MainWindow* win, bool only_inactive_for_some_time)
{
    // main_window_get_current_tab_id() may not return a valid tab id here, call core API
    orion::WindowId win_id = main_window_get_window_id(win);
    orion::gtk::WeakRefWrapper win_weak(win);

    global_core_api->get_windows({win_id}, [win_id,win_weak,only_inactive_for_some_time](orion::GetWindowsReply reply){
        VERIFY_LOG(reply.err);
        if (reply.windows.empty()) {
            orion::log_warning("suspend_non_active_non_pinned_tabs: window %lld not found", win_id.value);
            return;
        }
        const orion::WindowDto& window = reply.windows.at(0);
        if (window.selected_tab_id.value == 0) {
            orion::log_verbose("suspend_non_active_non_pinned_tabs: window %lld has no selected tab", win_id.value);
            return;
        }

        orion::TabId active_tab_id = window.selected_tab_id;
        orion::GetOtherTabIdsQuery query{
            .exclude_tab_id = active_tab_id,
            .exclude_pinned_tabs = true,
            .exclude_suspended_tabs = true,
        };

        global_core_api->get_other_tab_ids(query, [win_weak,only_inactive_for_some_time](orion::GetOtherTabIdsReply reply){
            VERIFY_LOG(reply.err);
            if (reply.other_tab_ids.empty()) return;

            auto win_strong = win_weak.lock();
            if (!win_strong) return;
            MainWindow* win = MAIN_WINDOW(win_strong.get());

            std::vector<orion::TabId> suspend_ids;

            for (const orion::TabId& tab_id : reply.other_tab_ids) {
                if (only_inactive_for_some_time) {
                    OrionWebviewTabContainer* container = main_window_get_orion_webview_tab_container_by_tab_id(win, tab_id);
                    if (!container) continue;
                    orion::UnixTimeUtc64 last_active_time = orion_webview_tab_container_get_last_active_time(container);
                    int64_t age_seconds = orion::tm::duration_seconds(orion::tm::unix_time_utc64_now(), last_active_time);
                    if (age_seconds > SUSPEND_THRESHOLD_SECONDS) {
                        suspend_ids.push_back(tab_id);
                    }
                } else {
                    suspend_ids.push_back(tab_id);
                }
            }

            if (!suspend_ids.empty()) {
                orion::log_debug(
                    "suspend_non_active_non_pinned_tabs: suspending %zu tabs, only_inactive_for_some_time=%d",
                    suspend_ids.size(), only_inactive_for_some_time
                );
                suspend_tabs_internal(win, suspend_ids);
            }
        });
    });
}

void
close_tab_tracking_recent(TabId tab_id, ProfileId profile_id, WindowId window_id, std::function<void(Error)> done_cb)
{
    close_tab_tracking_recent_internal(tab_id, profile_id, window_id, TabType::normal, std::move(done_cb));
}

void
close_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    TabId id{g_variant_get_int64(parameter)};
    // Prefer UI close path if the tab exists in this window's tab view so
    // the same last-tab logic runs (new tab or close window). Otherwise
    // fall back to backend deletion.
    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
    AdwTabPage* page = orion_webview_tab_view_get_page_with_tab_id(view, id);
    if (page) {
        adw_tab_view_close_page(orion_webview_tab_view_get_actual_view(view), page);
        return;
    }
    ProfileId profile_id = main_window_get_current_profile_id(win);
    WindowId window_id = main_window_get_window_id(win);
    close_tab_tracking_recent_internal(id, profile_id, window_id, TabType::normal);
}

void
close_tab_tree(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    TabId id{g_variant_get_int64(parameter)};
    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
    AdwTabPage* page = orion_webview_tab_view_get_page_with_tab_id(view, id);
    if (page) {
        adw_tab_view_close_page(orion_webview_tab_view_get_actual_view(view), page);
        return;
    }
    ProfileId profile_id = main_window_get_current_profile_id(win);
    WindowId window_id = main_window_get_window_id(win);
    close_tab_tracking_recent_internal(id, profile_id, window_id, TabType::tree);
}

void
close_tabs_below(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    TabId id = TabId(g_variant_get_int64(parameter));
    GetOtherTabIdsQuery query{
        .exclude_tab_id = id,
    };
    global_core_api->get_other_tab_ids(query, [](GetOtherTabIdsReply reply){
        VERIFY_LOG(reply.err);
        global_core_api->delete_tabs(reply.after_tab_ids, [](Error err){VERIFY_LOG(err);});
    });
}

static void
close_tabs_above_internal(TabId tab_id)
{
    GetOtherTabIdsQuery query{
        .exclude_tab_id = tab_id,
    };
    global_core_api->get_other_tab_ids(query, [](GetOtherTabIdsReply reply){
        VERIFY_LOG(reply.err);
        global_core_api->delete_tabs(reply.before_tab_ids, [](Error err){VERIFY_LOG(err);});
    });
}

void
close_tabs_above(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    TabId tab_id = TabId(g_variant_get_int64(parameter));
    close_tabs_above_internal(tab_id);
}

void
close_tabs_above_current_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    TabId tab_id = main_window_get_current_tab_id(win);
    close_tabs_above_internal(tab_id);
}

static void
mute_tab_internal(MainWindow* win, TabId tab_id)
{
    OrionWebviewTabContainer* container = main_window_get_orion_webview_tab_container_by_tab_id(win, tab_id);
    if(!container) return;
    orion_webview_tab_container_set_is_muted(container, !orion_webview_tab_container_get_is_muted(container));
}

static void
mute_other_tabs_internal(MainWindow* win, TabId tab_id)
{
    // if any other tab is audibly playing and unmuted, mute everything that plays;
    // otherwise (everything that plays is already muted) unmute everything that plays instead
    OtherTabsAudioState audio_state = main_window_get_other_tabs_audio_state(win, tab_id);
    gboolean should_mute = audio_state.any_playing_unmuted || !audio_state.any_playing;

    AdwTabView* tab_view = orion_webview_tab_view_get_actual_view(main_window_get_webview_tab_view(win));
    int n_pages = adw_tab_view_get_n_pages(tab_view);
    for(int i = 0; i < n_pages; i++)
    {
        AdwTabPage* page = adw_tab_view_get_nth_page(tab_view, i);
        OrionWebviewTabContainer* container = ORION_WEBVIEW_TAB_CONTAINER(adw_tab_page_get_child(page));
        // only touch tabs that are actually producing audio, so silent tabs never
        // pick up a stray muted state (which would otherwise surface their audio icon)
        if(orion_webview_tab_container_get_id(container).value != tab_id.value
            && orion_webview_tab_container_get_is_playing_audio(container))
        {
            orion_webview_tab_container_set_is_muted(container, should_mute);
        }
    }
}

void
mute_current_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    mute_tab_internal(win, main_window_get_current_tab_id(win));
}

void
mute_other_tabs_than_current(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    mute_other_tabs_internal(win, main_window_get_current_tab_id(win));
}

void
mute_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    mute_tab_internal(win, TabId(g_variant_get_int64(parameter)));
}

void
mute_other_tabs(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    mute_other_tabs_internal(win, TabId(g_variant_get_int64(parameter)));
}

void
close_other_tabs(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    orion::TabId id = orion::TabId(g_variant_get_int64(parameter));
    orion::GetOtherTabIdsQuery query{};
    query.exclude_tab_id = id;
    global_core_api->get_other_tab_ids(query, [](orion::GetOtherTabIdsReply reply){
        VERIFY_LOG(reply.err);
        global_core_api->delete_tabs(reply.after_tab_ids, [](orion::Error err){VERIFY_LOG(err);});
    });
}

static void
move_tab(TabDto tab, WindowId source_window_id, WindowId target_window_id)
{
    if (source_window_id == target_window_id) return; // no need to move
    orion::UpdateTabQuery query{
        .id = tab.id,
        .window_id = target_window_id,
        .update_window_id = true,
    };
    global_core_api->update_tab(query, [](orion::Error err){
        VERIFY_LOG(err);
    });
}

void
merge_all_windows(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    WindowId current_window_id = main_window_get_window_id(win);
    ProfileId profile_id = main_window_get_current_profile_id(win);
    
    global_core_api->get_window_ids({.profile_id=profile_id}, [current_window_id](GetWindowIdsReply reply){
        VERIFY_LOG(reply.err);
        
        global_core_api->get_windows(reply.ids, [current_window_id](GetWindowsReply reply){
            VERIFY_LOG(reply.err);

            for (const auto& window : reply.windows) {
                if (window.id == current_window_id) continue; // skip current window
                if (!window.is_tab_group) continue; // skip saved windows

                global_core_api->get_tab_ids({window.id}, [window,current_window_id](GetTabIdsReply reply){
                    VERIFY_LOG(reply.err);
                    
                    global_core_api->get_tabs(reply.ids, [window,current_window_id](GetTabsReply reply){
                        VERIFY_LOG(reply.err);
                        for (const auto& tab : reply.tabs) {
                            if (tab.is_pinned) continue; // skip pinned tabs
                            move_tab(tab, tab.window_id, current_window_id);
                        }
                        close_window_internal(window.id);
                    });
                });
            }
        });
    });
}

void
focus_target_window(GSimpleAction* action, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    WindowId current_window_id = main_window_get_window_id(win);
    WindowId window_id = static_cast<WindowId>(g_variant_get_int64(parameter));
    if (current_window_id == window_id) return; // nothing to do
    std::vector<UiWindowId> ui_window_ids = global_core_api->get_ui_windows_by_window_id(window_id);
    if (ui_window_ids.empty()) return; // window is not open in any UI window
    UiWindowId ui_window_id = ui_window_ids.at(0);
    MainWindow* target_win = MAIN_WINDOW(ui_window_id.value);

    main_window_focus(target_win);
}

//-------------------------------------------------------------------------
// Main Menu: DEBUG (only in debug builds)
//-------------------------------------------------------------------------

//-------------------------------------------------------------------------
// Sidebar
//-------------------------------------------------------------------------

void
sidebar_type(GSimpleAction* action, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ProfileId profile_id = main_window_get_current_profile_id(win);
    const char* selected = g_variant_get_string(parameter, NULL);
    g_simple_action_set_state(action, g_variant_new_string(selected));

    if(strcmp(selected, "tabs")==0)
    {
        // When switching to Tabs page in Sidebar, also switch to Vertical Tabs layout automatically
        global_core_api->set_setting(
            profile_id,
            orion::settings::tabs::tab_layout,
            orion::settings::TabLayout::vertical,
            [](orion::SetSettingReply<orion::settings::TabLayout> reply){
                VERIFY_LOG(reply.err);
            }
        );
    }
    //TODO: hook this into persistent settings instead
    main_window_switch_to_sidebar_page(win, selected);
}


} // namespace orion::gtk::main_window
