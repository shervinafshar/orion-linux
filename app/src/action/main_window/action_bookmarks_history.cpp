#define ENABLE_VERBOSE_LOGS 0

#include "action_internal.h"
#include "data_item/bookmarks_columnview_item.h"
#include "data_item/history_columnview_item.h"
#include "data_item/reading_list_columnview_item.h"
#include "util/data_util.h"
#include "window/add_bookmark_dialog.h"
#include "window/editable_cell_widget/orion_editable_cell_entry.h"
#include <adwaita.h>
#include <common/src/defer.h>
#include <glib/gi18n.h>

namespace orion::gtk::main_window {

//-------------------------------------------------------------------------
// Bookmarks dialog
//-------------------------------------------------------------------------

void
bookmarks_open_in_new_tabs(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);

    GtkSelectionModel* selection = GTK_SELECTION_MODEL(main_window_get_context_menu_data(win)->user_data);
    GtkBitset* selection_bitset = gtk_selection_model_get_selection(selection);
    uint64_t bitset_size = gtk_bitset_get_size(selection_bitset);
    std::vector<BookmarkFolderId> folder_ids;
    std::vector<BookmarkFolderId> excluded_parents;
    std::vector<BookmarkId> bookmark_ids;
    if(bitset_size > 0)
    {
        for(uint64_t i = 0; i<bitset_size; i++)
        {
            uint64_t item_index = gtk_bitset_get_nth(selection_bitset, i);
            gpointer thing = g_list_model_get_item(G_LIST_MODEL(selection), item_index);
            while((GTK_IS_TREE_LIST_ROW(thing)))
            {
                defer( [thing]{g_object_unref(thing); });
                thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
            }
            defer( [thing]{g_object_unref(thing); });
            BookmarksColumnviewItem* item = BOOKMARKS_COLUMNVIEW_ITEM(thing);
            if(bookmarks_columnview_item_get_item_type(item) == BookmarksColumnviewItemType::bookmark)
            {
                auto parent_folder_id = bookmarks_columnview_item_get_parent_folder_id(item);
                auto search_it = std::find_if(excluded_parents.cbegin(), excluded_parents.cend(),
                    [parent_folder_id](orion::BookmarkFolderId a){return a==parent_folder_id;});
                if(search_it==excluded_parents.cend())
                {
                    bookmark_ids.push_back(bookmarks_columnview_item_get_id(item).bookmark_id);
                }
            }
            else
            {
                //NOTE: requires that the bitset be top to bottom
                auto parent_folder_id = bookmarks_columnview_item_get_parent_folder_id(item);
                auto search_it = std::find_if(excluded_parents.cbegin(), excluded_parents.cend(),
                    [parent_folder_id](orion::BookmarkFolderId a){return a==parent_folder_id;});
                if(search_it==excluded_parents.cend())
                {
                    folder_ids.push_back(bookmarks_columnview_item_get_id(item).folder_id);
                }
                excluded_parents.push_back(bookmarks_columnview_item_get_id(item).folder_id);
            }
        }
    }
    else
    {
        GtkListItem* listitem = GTK_LIST_ITEM(main_window_get_last_right_clicked_widget(win));

        gpointer thing = g_object_ref(gtk_list_item_get_item(listitem));
        while((GTK_IS_TREE_LIST_ROW(thing)))
        {
            defer([thing]{ g_object_unref(thing); });
            thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
        }
        defer([thing]{ g_object_unref(thing); });
        BookmarksColumnviewItem* item = BOOKMARKS_COLUMNVIEW_ITEM(thing);

        if(bookmarks_columnview_item_get_item_type(item) == BookmarksColumnviewItemType::bookmark)
        {
            bookmark_ids.push_back(bookmarks_columnview_item_get_id(item).bookmark_id);
        }
        else
        {
            folder_ids.push_back(bookmarks_columnview_item_get_id(item).folder_id);
        }
    }
    gtk_bitset_unref(selection_bitset);
    for(auto folder_id : folder_ids)
    {
        orion_webview_tab_view_load_bookmark_folder(view, folder_id);
    }
    for(auto bookmark_id : bookmark_ids)
    {
        orion_webview_tab_view_load_bookmark(view, bookmark_id);
    }
}

void
bookmarks_open_in_new_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    GtkSelectionModel* selection = GTK_SELECTION_MODEL(main_window_get_context_menu_data(win)->user_data);
    GtkBitset* selection_bitset = gtk_selection_model_get_selection(selection);
    uint64_t bitset_size = gtk_bitset_get_size(selection_bitset);
    auto folder_ids = std::make_shared<std::vector<BookmarkFolderId>>();
    std::vector<BookmarkFolderId> excluded_parents;
    auto bookmark_ids = std::make_shared<std::vector<BookmarkId>>();
    if(bitset_size > 0)
    {
        for(uint64_t i = 0; i<bitset_size; i++)
        {
            uint64_t item_index = gtk_bitset_get_nth(selection_bitset, i);
            gpointer thing = g_list_model_get_item(G_LIST_MODEL(selection), item_index);
            while((GTK_IS_TREE_LIST_ROW(thing)))
            {
                defer( [thing]{g_object_unref(thing); });
                thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
            }
            defer( [thing]{g_object_unref(thing); });
            BookmarksColumnviewItem* item = BOOKMARKS_COLUMNVIEW_ITEM(thing);
            if(bookmarks_columnview_item_get_item_type(item) == BookmarksColumnviewItemType::bookmark)
            {
                auto parent_folder_id = bookmarks_columnview_item_get_parent_folder_id(item);
                auto search_it = std::find_if(excluded_parents.cbegin(), excluded_parents.cend(),
                    [parent_folder_id](orion::BookmarkFolderId a){return a==parent_folder_id;});
                if(search_it==excluded_parents.cend())
                {
                    bookmark_ids->push_back(bookmarks_columnview_item_get_id(item).bookmark_id);
                }
            }
            else
            {
                //NOTE: requires that the bitset be top to bottom
                auto parent_folder_id = bookmarks_columnview_item_get_parent_folder_id(item);
                auto search_it = std::find_if(excluded_parents.cbegin(), excluded_parents.cend(),
                    [parent_folder_id](orion::BookmarkFolderId a){return a==parent_folder_id;});
                if(search_it==excluded_parents.cend())
                {
                    folder_ids->push_back(bookmarks_columnview_item_get_id(item).folder_id);
                }
                excluded_parents.push_back(bookmarks_columnview_item_get_id(item).folder_id);
            }
        }
    }
    else
    {
        GtkListItem* listitem = GTK_LIST_ITEM(main_window_get_last_right_clicked_widget(win));

        gpointer thing = g_object_ref(gtk_list_item_get_item(listitem));
        while((GTK_IS_TREE_LIST_ROW(thing)))
        {
            defer([thing]{ g_object_unref(thing); });
            thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
        }
        defer([thing]{ g_object_unref(thing); });
        BookmarksColumnviewItem* item = BOOKMARKS_COLUMNVIEW_ITEM(thing);

        if(bookmarks_columnview_item_get_item_type(item) == BookmarksColumnviewItemType::bookmark)
        {
            bookmark_ids->push_back(bookmarks_columnview_item_get_id(item).bookmark_id);
        }
        else
        {
            folder_ids->push_back(bookmarks_columnview_item_get_id(item).folder_id);
        }
    }
    gtk_bitset_unref(selection_bitset);

    // The bookmark should always be opened in a new non-private window even if the current window is private
    orion::CreateWindowQuery query{};
    orion::ProfileId profile_id = main_window_get_current_profile_id(win);
    query.profile_id = profile_id;
    query.icon_name = "window-flat-symbolic";
    query.is_tab_group = true; // this is never a saved window

    global_core_api->create_window(query, [folder_ids, bookmark_ids, profile_id](orion::CreateWindowReply reply){
        VERIFY_LOG(reply.err);
        MainWindow* win = main_window_new_from_backend(
            g_application_get_default(), profile_id, reply.id, orion::PrivateMode::no, // never private
            [folder_ids, bookmark_ids](MainWindow* win){

            OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
            for(auto folder_id : *folder_ids)
            {
                orion_webview_tab_view_load_bookmark_folder(view, folder_id);
            }
            for(auto bookmark_id : *bookmark_ids)
            {
                orion_webview_tab_view_load_bookmark(view, bookmark_id);
            }
        });
        orion::log_debug("new window id: %ld", reply.id.value);
        gtk_window_present(GTK_WINDOW(win));
    });
}

void
bookmarks_rename_bookmark(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    //relies on the exact structure of the widgets inside the columnview, plus things outside the public api

    GtkColumnViewCell* cell = GTK_COLUMN_VIEW_CELL(main_window_get_last_right_clicked_widget(MAIN_WINDOW(win)));
    orion::log_debug(g_type_name(G_OBJECT_TYPE(cell)));
    
    GtkWidget* row_widget = orion::gtk::widget_get_column_view_row_widget(gtk_column_view_cell_get_child(cell));
    orion::log_debug(g_type_name(G_OBJECT_TYPE(row_widget)));

    GtkWidget* cell_widget = gtk_widget_get_first_child(row_widget);
    orion::log_debug(g_type_name(G_OBJECT_TYPE(cell_widget)));

    GtkWidget* tree_expander = gtk_widget_get_first_child(cell_widget);
    orion::log_debug(g_type_name(G_OBJECT_TYPE(tree_expander)));

    GtkWidget* box = gtk_widget_get_last_child(tree_expander);
    orion::log_debug(g_type_name(G_OBJECT_TYPE(box)));


    OrionEditableCellEntry* entry = ORION_EDITABLE_CELL_ENTRY(gtk_widget_get_last_child(box));
    orion_editable_cell_entry_set_editable(entry,true);
    gtk_widget_grab_focus(GTK_WIDGET(entry));
}

void
bookmarks_add_bookmark(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    //is reliant on passing through a columnview cell as the last right clicked "widget"
    GtkWidget* widget = main_window_get_last_right_clicked_widget(win);
    if(GTK_IS_LIST_ITEM(widget))
    {
        GtkListItem* listitem = GTK_LIST_ITEM(widget);
        gpointer thing = g_object_ref(gtk_list_item_get_item(listitem));
        while((GTK_IS_TREE_LIST_ROW(thing)))
        {
            defer([thing]{ g_object_unref(thing); });
            thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
        }
        defer([thing]{ g_object_unref(thing); });
        BookmarksColumnviewItem* item = BOOKMARKS_COLUMNVIEW_ITEM(thing);
        AddBookmarkDialog* dialog = ADD_BOOKMARK_DIALOG(add_bookmark_dialog_new_init_from_current_page(win));

        if(bookmarks_columnview_item_get_item_type(item) == BookmarksColumnviewItemType::folder ||
        bookmarks_columnview_item_get_item_type(item) == BookmarksColumnviewItemType::folder_internal)
        {
            add_bookmark_dialog_set_bookmark_folder_id(dialog, bookmarks_columnview_item_get_id(item).folder_id);
        }

        adw_dialog_present(ADW_DIALOG(dialog), GTK_WIDGET(win));
    }
    else if(GTK_IS_LIST_VIEW(widget))
    {
        orion::BookmarkFolderId* folder_id = static_cast<orion::BookmarkFolderId*>(g_object_get_data(G_OBJECT(widget), "bookmarks-bar-folder-id"));
        if(folder_id)
        {
            AddBookmarkDialog* dialog = ADD_BOOKMARK_DIALOG(add_bookmark_dialog_new_init_from_current_page(win));
            add_bookmark_dialog_set_bookmark_folder_id(dialog, *folder_id);
            adw_dialog_present(ADW_DIALOG(dialog), GTK_WIDGET(win));
        }
    }
}

void
bookmarks_add_folder(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    //TODO: translate the name untitled for the added folder

    gpointer data = main_window_get_last_right_clicked_widget(win);



    //is reliant on passing through a columnview cell as the last right clicked "widget"
    //need to check whether I even get this data, if not, blank area was clicked

    //only gets passed if right clicking on an item in the columnview
    if(GTK_IS_LIST_ITEM(data))
    {
        GtkListItem* listitem = GTK_LIST_ITEM(data);
        gpointer thing = g_object_ref(gtk_list_item_get_item(listitem));
        while((GTK_IS_TREE_LIST_ROW(thing)))
        {
            defer([thing]{ g_object_unref(thing); });
            thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
        }
        defer([thing]{ g_object_unref(thing); });
        BookmarksColumnviewItem* item = BOOKMARKS_COLUMNVIEW_ITEM(thing);

        if(bookmarks_columnview_item_get_item_type(item) == BookmarksColumnviewItemType::folder ||
        bookmarks_columnview_item_get_item_type(item) == BookmarksColumnviewItemType::folder_internal)
        {
            orion::CreateBookmarkFolderQuery query{};
            query.profile_id = main_window_get_current_profile_id(win);
            query.name = _("Untitled");
            query.parent_folder_id = bookmarks_columnview_item_get_id(item).folder_id;

            global_core_api->create_bookmark_folder(query, [](orion::CreateBookmarkFolderReply reply) {
                VERIFY_LOG(reply.err);
                orion::log_debug("bookmarks_add_folder(): created bookmark folder");
            });
        }
        else
        {
            orion::CreateBookmarkFolderQuery query{};
            query.profile_id = main_window_get_current_profile_id(win);
            query.name = _("Untitled");
            query.parent_folder_id = bookmarks_columnview_item_get_parent_folder_id(item);

            GListModel* list_store = G_LIST_MODEL(bookmarks_columnview_item_get_folder_list_store(item));
            int n_items = g_list_model_get_n_items(list_store);
            double seq_num;
            if(n_items>1)
            {
                int i = 0;
                
                //searches for the index of our item, should always be found since it always originates from the columnview
                for(; i<n_items; i++)
                {
                    gpointer tmp_item = g_list_model_get_item(list_store, i);
                    defer( [tmp_item]{g_object_unref(tmp_item); });
                    if(tmp_item == item)
                    {
                        break;
                    }
                }

                if(i == n_items)
                {
                    //fallback in case item is not found
                    gpointer last_item = g_list_model_get_item(list_store, n_items-1);
                    defer( [last_item]{g_object_unref(last_item);});
                    seq_num = bookmarks_columnview_item_get_sequence_number(last_item)+1;
                }
                else if(i == n_items-1)
                {
                    seq_num = bookmarks_columnview_item_get_sequence_number(item)+1;
                }
                else
                {
                    BookmarksColumnviewItem* item_b = BOOKMARKS_COLUMNVIEW_ITEM(g_list_model_get_item(list_store, i+1));
                    defer( [item_b]{ g_object_unref(item_b); });
                    double seq_num_a = bookmarks_columnview_item_get_sequence_number(item);
                    double seq_num_b = bookmarks_columnview_item_get_sequence_number(item_b);
                    seq_num = (seq_num_a + seq_num_b)/2.0;
                }
            }
            else
            {
                seq_num = bookmarks_columnview_item_get_sequence_number(item)+1;
            }
            query.seq_num = seq_num; // this should create the folder between Bookmarks Bar and Favorites folders

            global_core_api->create_bookmark_folder(query, [](orion::CreateBookmarkFolderReply reply) {
                VERIFY_LOG(reply.err);
                orion::log_debug("bookmarks_add_folder(): created bookmark folder");
            });
        }  
    }
    
    //will be triggered if clicked in blank area, needs to find the sequence number so should be passed the treelistmodel
    else if(GTK_IS_COLUMN_VIEW(data))
    {
        orion::CreateBookmarkFolderQuery query{};
        query.profile_id = main_window_get_current_profile_id(win);
        query.name = _("Untitled");
        global_core_api->create_bookmark_folder(query, [](orion::CreateBookmarkFolderReply reply) {
            VERIFY_LOG(reply.err);
            orion::log_debug("bookmarks_add_folder(): created bookmark folder");
        });
    }
    else if(GTK_IS_LIST_VIEW(data))
    {
        orion::BookmarkFolderId* folder_id = (orion::BookmarkFolderId*)g_object_get_data(G_OBJECT(data), "bookmarks-bar-folder-id");
        if(folder_id)
        {
            orion::CreateBookmarkFolderQuery query{};
            query.profile_id = main_window_get_current_profile_id(win);
            query.name = _("Untitled");
            query.parent_folder_id = *folder_id;
            global_core_api->create_bookmark_folder(query, [](orion::CreateBookmarkFolderReply reply){VERIFY_LOG(reply.err);});
        }
    }
}

void
bookmarks_delete_bookmark(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    std::vector<orion::gtk::GObjectPtr>& selected_items = main_window_get_context_menu_data(win)->selected_items;
    std::vector<BookmarkFolderId> folder_ids;
    std::vector<BookmarkId> bookmark_ids;
    if(!selected_items.empty())
    {
        for(orion::gtk::GObjectPtr& item_ptr : selected_items)
        {
            gpointer thing = g_object_ref(item_ptr.get());
            while((GTK_IS_TREE_LIST_ROW(thing)))
            {
                defer([thing]{ g_object_unref(thing); });
                thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
            }
            defer([thing]{ g_object_unref(thing); });
            BookmarksColumnviewItem* item = BOOKMARKS_COLUMNVIEW_ITEM(thing);
            if(bookmarks_columnview_item_get_item_type(item) == BookmarksColumnviewItemType::bookmark)
            {
                bookmark_ids.push_back(bookmarks_columnview_item_get_id(item).bookmark_id);
            }
            else if(!bookmarks_columnview_item_get_is_internal(item))
            {
                folder_ids.push_back(bookmarks_columnview_item_get_id(item).folder_id);
                //TODO: recursively delete all internal items?
            }
        }
    }
    else
    {
        GtkListItem* listitem = GTK_LIST_ITEM(main_window_get_last_right_clicked_widget(win));
        gpointer thing = g_object_ref(gtk_list_item_get_item(listitem));
        while((GTK_IS_TREE_LIST_ROW(thing)))
        {
            defer([thing]{ g_object_unref(thing); });
            thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
        }
        defer([thing]{ g_object_unref(thing); });
        BookmarksColumnviewItem* item = BOOKMARKS_COLUMNVIEW_ITEM(thing);

        if(bookmarks_columnview_item_get_item_type(item) == BookmarksColumnviewItemType::bookmark)
        {
            bookmark_ids.push_back(bookmarks_columnview_item_get_id(item).bookmark_id);
        }
        else if(!bookmarks_columnview_item_get_is_internal(item))
        {
            folder_ids.push_back(bookmarks_columnview_item_get_id(item).folder_id);
        }
    }
    delete_bookmark_folders(folder_ids);
    delete_bookmarks(bookmark_ids);
}

void
bookmarks_copy_bookmarks(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    //NOTE: entirely ignoring selection because mac version does that
    //if you want better, copy code over from bookmarks_open_in_new_window
    orion::CopyBookmarksQuery* query = new orion::CopyBookmarksQuery{};

    GtkListItem* listitem = GTK_LIST_ITEM(main_window_get_last_right_clicked_widget(win));

    gpointer thing = g_object_ref(gtk_list_item_get_item(listitem));
    while((GTK_IS_TREE_LIST_ROW(thing)))
    {
        defer([thing]{ g_object_unref(thing); });
        thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
    }
    defer([thing]{ g_object_unref(thing); });
    BookmarksColumnviewItem* item = BOOKMARKS_COLUMNVIEW_ITEM(thing);

    if(bookmarks_columnview_item_get_item_type(item) == BookmarksColumnviewItemType::bookmark)
    {
        query->source_bookmark_ids.push_back(bookmarks_columnview_item_get_id(item).bookmark_id);
    }
    else
    {
        query->source_folder_ids.push_back(bookmarks_columnview_item_get_id(item).folder_id);
    }
    OrionApp* app = ORION_APP(g_application_get_default());
    orion_app_set_clipboard_data(app, query, orion::clipboard_data_type::bookmarks_copy_query);
}

void
bookmarks_paste_bookmarks(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    //NOTE: entirely ignoring selection because mac version does that
    //if you want better, copy code over from bookmarks_open_in_new_window
    
    OrionApp* app = ORION_APP(g_application_get_default());
    if(orion_app_get_clipboard_data_type(app)!=orion::clipboard_data_type::bookmarks_copy_query) return;

    const orion::CopyBookmarksQuery* clipboard_data = static_cast<const orion::CopyBookmarksQuery*>(orion_app_get_clipboard_data(app));
    orion::CopyBookmarksQuery query(*clipboard_data);

    GtkListItem* listitem = GTK_LIST_ITEM(main_window_get_last_right_clicked_widget(win));

    gpointer thing = g_object_ref(gtk_list_item_get_item(listitem));
    while((GTK_IS_TREE_LIST_ROW(thing)))
    {
        defer([thing]{ g_object_unref(thing); });
        thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
    }
    defer([thing]{ g_object_unref(thing); });
    BookmarksColumnviewItem* item = BOOKMARKS_COLUMNVIEW_ITEM(thing);

    if(bookmarks_columnview_item_get_item_type(item) == BookmarksColumnviewItemType::bookmark)
    {
        query.target_bookmark_id = bookmarks_columnview_item_get_id(item).bookmark_id;
    }
    else
    {
        query.target_folder_id = bookmarks_columnview_item_get_id(item).folder_id;
    }
    global_core_api->copy_bookmarks(query, [](orion::CopyBookmarksReply reply){VERIFY_LOG(reply.err);});
}

//TODO: rename to open_history_etries_in_new_tab
void
open_history_address_in_new_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    GtkSelectionModel* selection = GTK_SELECTION_MODEL(main_window_get_context_menu_data(win)->user_data);
    GtkBitset* selection_bitset = gtk_selection_model_get_selection(selection);
    defer([selection_bitset]{ gtk_bitset_unref(selection_bitset); });
    uint64_t bitset_size = gtk_bitset_get_size(selection_bitset);
    std::vector<std::string> addresses;
    if(bitset_size > 0)
    {
        for(uint64_t i = 0; i<bitset_size; i++)
        {
            uint64_t item_index = gtk_bitset_get_nth(selection_bitset, i);
            gpointer thing = g_list_model_get_item(G_LIST_MODEL(selection), item_index);
            while((GTK_IS_TREE_LIST_ROW(thing)))
            {
                defer( [thing]{g_object_unref(thing); });
                thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
            }
            defer( [thing]{g_object_unref(thing); });
            HistoryColumnviewItem* item = HISTORY_COLUMNVIEW_ITEM(thing);
            if(history_columnview_item_get_item_type(item) == HistoryColumnviewItemType::address)
            {
                addresses.push_back(history_columnview_item_get_address(item)->str);
            }
            else
            {
                //NOTE: inoring as mac version also ignores
            }
        }
    }
    else
    {
        GtkColumnViewCell* cell = GTK_COLUMN_VIEW_CELL(main_window_get_last_right_clicked_widget(win));
        gpointer thing = g_object_ref(gtk_column_view_cell_get_item(cell));
        while((GTK_IS_TREE_LIST_ROW(thing)))
        {
            defer([thing]{ g_object_unref(thing); });
            thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
        }
        defer([thing]{ g_object_unref(thing); });
        HistoryColumnviewItem* item = HISTORY_COLUMNVIEW_ITEM(thing);
        if(history_columnview_item_get_item_type(item) == HistoryColumnviewItemType::address)
        {
            addresses.push_back(history_columnview_item_get_address(item)->str);
        }
        else
        {
            orion::log_error("open_history_address_in_new_tab reached while right clicking a day row");
            return;
        }
    }

    for(std::string address : addresses)
    {
        orion_webview_tab_view_new_tab_with_uri(main_window_get_webview_tab_view(win), address.c_str());
    }
}

void
open_history_address_in_new_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    GtkSelectionModel* selection = GTK_SELECTION_MODEL(main_window_get_context_menu_data(win)->user_data);
    GtkBitset* selection_bitset = gtk_selection_model_get_selection(selection);
    uint64_t bitset_size = gtk_bitset_get_size(selection_bitset);
    std::vector<std::string> addresses;
    if(bitset_size > 0)
    {
        for(uint64_t i = 0; i<bitset_size; i++)
        {
            uint64_t item_index = gtk_bitset_get_nth(selection_bitset, i);
            gpointer thing = g_list_model_get_item(G_LIST_MODEL(selection), item_index);
            while((GTK_IS_TREE_LIST_ROW(thing)))
            {
                defer( [thing]{g_object_unref(thing); });
                thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
            }
            defer( [thing]{g_object_unref(thing); });
            HistoryColumnviewItem* item = HISTORY_COLUMNVIEW_ITEM(thing);
            if(history_columnview_item_get_item_type(item) == HistoryColumnviewItemType::address)
            {
                addresses.push_back(history_columnview_item_get_address(item)->str);
            }
            else
            {
                //NOTE: inoring as mac version also ignores
            }
        }
    }
    else
    {
        GtkColumnViewCell* cell = GTK_COLUMN_VIEW_CELL(main_window_get_last_right_clicked_widget(win));
        gpointer thing = g_object_ref(gtk_column_view_cell_get_item(cell));
        while((GTK_IS_TREE_LIST_ROW(thing)))
        {
            defer([thing]{ g_object_unref(thing); });
            thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
        }
        defer([thing]{ g_object_unref(thing); });
        HistoryColumnviewItem* item = HISTORY_COLUMNVIEW_ITEM(thing);
        if(history_columnview_item_get_item_type(item) == HistoryColumnviewItemType::address)
        {
            addresses.push_back(history_columnview_item_get_address(item)->str);
        }
        else
        {
            orion::log_debug("programming error: open_history_address_in_new_tab reached while right clicking a day row");
            return;
        }
    }
    orion::ProfileId profile_id = main_window_get_current_profile_id(win); 

    // The bookmark should always be opened in a new non-private window even if the current window is private
    orion::CreateWindowQuery query{};
    query.profile_id = profile_id;

    global_core_api->create_window(query, [addresses = std::move(addresses), profile_id](orion::CreateWindowReply reply){
        VERIFY_LOG(reply.err);
        for(std::string address : addresses)
        {
            orion::CreateTabQuery query{};
            query.window_id = reply.id;
            query.uri = address;
            global_core_api->create_tab(query, [](orion::CreateTabReply reply){VERIFY_LOG(reply.err);});
        }
        orion::profile::open_window(profile_id, reply.id, orion::PrivateMode::no); // never private
    });
    gtk_bitset_unref(selection_bitset);
}

void
open_history_address_in_current_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    const char* address = g_variant_get_string(parameter, NULL);
    main_window_load_bookmark(win, address);
}

// output format example: "2025-09-17 08:00:51"
static std::string
format_history_entry_timestamp(UnixTimeUtc64 timestamp)
{
    GDateTime* date_time = g_date_time_new_from_unix_utc(timestamp.value);
    defer([date_time]{ g_date_time_unref(date_time); });

    GDateTime* local_time = g_date_time_to_local(date_time);
    defer([local_time]{ g_date_time_unref(local_time); });

    gchar* formatted = g_date_time_format(local_time, "%Y-%m-%d %H:%M:%S");
    defer([formatted]{ g_free(formatted); });

    return std::string(formatted);
}

void
copy_history_address(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    GtkSelectionModel* selection = GTK_SELECTION_MODEL(main_window_get_context_menu_data(win)->user_data);
    GtkBitset* selection_bitset = gtk_selection_model_get_selection(selection);
    defer([selection_bitset]{ gtk_bitset_unref(selection_bitset); });
    uint64_t bitset_size = gtk_bitset_get_size(selection_bitset);
    std::vector<HistoryColumnviewItem*> items;
    if(bitset_size > 0)
    {
        for(uint64_t i = 0; i<bitset_size; i++)
        {
            uint64_t item_index = gtk_bitset_get_nth(selection_bitset, i);
            gpointer thing = g_list_model_get_item(G_LIST_MODEL(selection), item_index);
            while((GTK_IS_TREE_LIST_ROW(thing)))
            {
                defer( [thing]{g_object_unref(thing); });
                thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
            }
            defer( [thing]{g_object_unref(thing); });
            HistoryColumnviewItem* item = HISTORY_COLUMNVIEW_ITEM(thing);
            if(history_columnview_item_get_item_type(item) == HistoryColumnviewItemType::address)
            {
                items.push_back(item);
            }
            else
            {
                //NOTE: inoring as mac version also ignores
            }
        }
    }
    else
    {
        GtkColumnViewCell* cell = GTK_COLUMN_VIEW_CELL(main_window_get_last_right_clicked_widget(win));
        gpointer thing = g_object_ref(gtk_column_view_cell_get_item(cell));
        while((GTK_IS_TREE_LIST_ROW(thing)))
        {
            defer([thing]{ g_object_unref(thing); });
            thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
        }
        defer([thing]{ g_object_unref(thing); });
        HistoryColumnviewItem* item = HISTORY_COLUMNVIEW_ITEM(thing);
        if(history_columnview_item_get_item_type(item) == HistoryColumnviewItemType::address)
        {
            items.push_back(item);
            //TODO: potentially better manage lifetime
        }
        else
        {
            orion::log_debug("programming error: copy_history_address while right clicking a day row");
            return;
        }
    }

    std::string result;
    for(size_t i = 0; i<items.size(); i++)
    {
        HistoryColumnviewItem* item = items.at(i);
        result += format_history_entry_timestamp(orion::UnixTimeUtc64(g_date_time_to_unix(history_columnview_item_get_date(item))))
        + " " + history_columnview_item_get_website(item)->str + " " + history_columnview_item_get_address(item)->str;
        if(i<(items.size()-1))
        {
            result += "\n";
        }
    }

    GdkDisplay* display = gdk_display_get_default();
    GdkClipboard* clipboard = gdk_display_get_clipboard(display);
    gdk_clipboard_set_text(clipboard, result.c_str());
}

void
history_columnview_delete(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    //TODO: redo
    GtkSelectionModel* selection = GTK_SELECTION_MODEL(main_window_get_context_menu_data(win)->user_data);
    GtkBitset* selection_bitset = gtk_selection_model_get_selection(selection);
    uint64_t bitset_size = gtk_bitset_get_size(selection_bitset);
    std::vector<HistoryEntryId> ids;
    if(bitset_size > 0)
    {
        for(uint64_t i = 0; i<bitset_size; i++)
        {
            uint64_t item_index = gtk_bitset_get_nth(selection_bitset, i);
            gpointer thing = g_list_model_get_item(G_LIST_MODEL(selection), item_index);
            while((GTK_IS_TREE_LIST_ROW(thing)))
            {
                defer( [thing]{g_object_unref(thing); });
                thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
            }
            defer( [thing]{g_object_unref(thing); });
            HistoryColumnviewItem* item = HISTORY_COLUMNVIEW_ITEM(thing);
            if(history_columnview_item_get_item_type(item) == HistoryColumnviewItemType::address)
            {
                ids.push_back(history_columnview_item_get_id(item));
            }
            else
            {
                GDateTime* time = history_columnview_item_get_date(item);
                orion::GetHistoryEntryIdsQuery query;
                query.profile_id = main_window_get_current_profile_id(win);
                query.visited_after = static_cast<orion::UnixTimeUtc64>(g_date_time_to_unix(time));
                query.visited_before = static_cast<orion::UnixTimeUtc64>(g_date_time_to_unix(g_date_time_add_days(time, 1)));
                global_core_api->get_history_entry_ids(query, [](orion::GetHistoryEntryIdsReply reply){
                    VERIFY_LOG(reply.err);
                    global_core_api->delete_history_entries(reply.ids, [](orion::Error err){VERIFY_LOG(err);});
                });
            }
        }
    }
    else
    {
        GtkColumnViewCell* cell = GTK_COLUMN_VIEW_CELL(main_window_get_last_right_clicked_widget(win));
        gpointer thing = g_object_ref(gtk_column_view_cell_get_item(cell));
        while((GTK_IS_TREE_LIST_ROW(thing)))
        {
            defer([thing]{ g_object_unref(thing); });
            thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
        }
        defer([thing]{ g_object_unref(thing); });
        HistoryColumnviewItem* item = HISTORY_COLUMNVIEW_ITEM(thing);
        if(history_columnview_item_get_item_type(item) == HistoryColumnviewItemType::address)
        {
            ids.push_back(history_columnview_item_get_id(item));
        }
        else
        {
            GDateTime* time = history_columnview_item_get_date(item);
            orion::GetHistoryEntryIdsQuery query;
            query.profile_id = main_window_get_current_profile_id(win);
            query.visited_after = static_cast<orion::UnixTimeUtc64>(g_date_time_to_unix(time));
            query.visited_before = static_cast<orion::UnixTimeUtc64>(g_date_time_to_unix(g_date_time_add_days(time, 1)));
            global_core_api->get_history_entry_ids(query, [](orion::GetHistoryEntryIdsReply reply){
                VERIFY_LOG(reply.err);
                global_core_api->delete_history_entries(reply.ids, [](orion::Error err){VERIFY_LOG(err);});
            });
        }
    }
    global_core_api->delete_history_entries(ids, [](orion::Error err){VERIFY_LOG(err);});
    gtk_bitset_unref(selection_bitset);
}

void
reading_list_columnview_delete(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    GtkSelectionModel* selection = GTK_SELECTION_MODEL(main_window_get_context_menu_data(win)->user_data);
    GtkBitset* selection_bitset = gtk_selection_model_get_selection(selection);
    uint64_t bitset_size = gtk_bitset_get_size(selection_bitset);
    std::vector<ReadingListEntryId> ids;
    if(bitset_size > 0)
    {
        for(uint64_t i = 0; i<bitset_size; i++)
        {
            uint64_t item_index = gtk_bitset_get_nth(selection_bitset, i);
            gpointer thing = g_list_model_get_item(G_LIST_MODEL(selection), item_index);
            while((GTK_IS_TREE_LIST_ROW(thing)))
            {
                defer( [thing]{g_object_unref(thing); });
                thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
            }
            defer( [thing]{g_object_unref(thing); });
            ReadingListColumnviewItem* item = READING_LIST_COLUMNVIEW_ITEM(thing);
            if(reading_list_columnview_item_get_item_type(item) == ReadingListColumnviewItemType::address)
            {
                ids.push_back(reading_list_columnview_item_get_id(item));
            }
            else
            {
                GDateTime* time = reading_list_columnview_item_get_date(item);
                orion::GetReadingListEntryIdsQuery query;
                query.profile_id = main_window_get_current_profile_id(win);
                query.added_after = static_cast<orion::UnixTimeUtc64>(g_date_time_to_unix(time));
                query.added_before = static_cast<orion::UnixTimeUtc64>(g_date_time_to_unix(g_date_time_add_days(time, 1)));
                global_core_api->get_reading_list_entry_ids(query, [](orion::GetReadingListEntryIdsReply reply){
                    VERIFY_LOG(reply.err);
                    global_core_api->delete_reading_list_entries(reply.ids, [](orion::Error err){VERIFY_LOG(err);});
                });
            }
        }
    }
    else
    {
        GtkColumnViewCell* cell = GTK_COLUMN_VIEW_CELL(main_window_get_last_right_clicked_widget(win));
        gpointer thing = g_object_ref(gtk_column_view_cell_get_item(cell));
        while((GTK_IS_TREE_LIST_ROW(thing)))
        {
            defer([thing]{ g_object_unref(thing); });
            thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
        }
        defer([thing]{ g_object_unref(thing); });
        ReadingListColumnviewItem* item = READING_LIST_COLUMNVIEW_ITEM(thing);
        if(reading_list_columnview_item_get_item_type(item) == ReadingListColumnviewItemType::address)
        {
            ids.push_back(reading_list_columnview_item_get_id(item));
        }
        else
        {
            GDateTime* time = reading_list_columnview_item_get_date(item);
            orion::GetReadingListEntryIdsQuery query;
            query.profile_id = main_window_get_current_profile_id(win);
            query.added_after = static_cast<orion::UnixTimeUtc64>(g_date_time_to_unix(time));
            query.added_before = static_cast<orion::UnixTimeUtc64>(g_date_time_to_unix(g_date_time_add_days(time, 1)));
            global_core_api->get_reading_list_entry_ids(query, [](orion::GetReadingListEntryIdsReply reply){
                VERIFY_LOG(reply.err);
                global_core_api->delete_reading_list_entries(reply.ids, [](orion::Error err){VERIFY_LOG(err);});
            });
        }
    }
    gtk_bitset_unref(selection_bitset);
    global_core_api->delete_reading_list_entries(ids, [](orion::Error err){VERIFY_LOG(err);});
}

void
reading_list_columnview_open_in_new_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    GtkColumnViewCell* cell = GTK_COLUMN_VIEW_CELL(main_window_get_last_right_clicked_widget(win));
    gpointer thing = g_object_ref(gtk_column_view_cell_get_item(cell));
    while((GTK_IS_TREE_LIST_ROW(thing)))
    {
        defer([thing]{ g_object_unref(thing); });
        thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
    }
    defer([thing]{ g_object_unref(thing); });
    ReadingListColumnviewItem* item = READING_LIST_COLUMNVIEW_ITEM(thing);
    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
    orion_webview_tab_view_new_tab_with_uri(view, reading_list_columnview_item_get_address(item)->str);
}

void
reading_list_columnview_open_in_new_window(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    GtkColumnViewCell* cell = GTK_COLUMN_VIEW_CELL(main_window_get_last_right_clicked_widget(win));
    gpointer thing = g_object_ref(gtk_column_view_cell_get_item(cell));
    while((GTK_IS_TREE_LIST_ROW(thing)))
    {
        defer([thing]{ g_object_unref(thing); });
        thing = gtk_tree_list_row_get_item(GTK_TREE_LIST_ROW(thing));
    }
    defer([thing]{ g_object_unref(thing); });
    ReadingListColumnviewItem* item = READING_LIST_COLUMNVIEW_ITEM(thing);
    std::string address = reading_list_columnview_item_get_address(item)->str;

    orion::ProfileId profile_id = main_window_get_current_profile_id(win);

    // The reading list entry should always be opened in a new non-private window even if the current window is private
    orion::CreateWindowQuery query{};
    query.icon_name = "window-flat-symbolic";
    query.profile_id = profile_id;
    query.is_tab_group = true; // this is never a saved window

    global_core_api->create_window(query, [address, profile_id](orion::CreateWindowReply reply){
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
}

//-------------------------------------------------------------------------
// Bookmarks bar
//-------------------------------------------------------------------------

void
bookmarks_bar_rename_bookmark(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    //relies on the exact structure of the widgets inside the columnview, plus things outside the public api
    GtkListItem* listitem = GTK_LIST_ITEM(main_window_get_last_right_clicked_widget(MAIN_WINDOW(win)));
    GtkWidget* button = gtk_list_item_get_child(listitem);

    //see bookmarks_bar_listview.cpp factory_bind for the structure of widgets
    GtkBox* box;
    if(GTK_IS_BUTTON(button)) box = GTK_BOX(gtk_button_get_child(GTK_BUTTON(button)));
    else box = GTK_BOX(gtk_menu_button_get_child(GTK_MENU_BUTTON(button)));

    //first child is the icon, second (and also the last) is the entry
    OrionEditableCellEntry* entry = ORION_EDITABLE_CELL_ENTRY(gtk_widget_get_last_child(GTK_WIDGET(box)));

    //we need to make the entry (temporarily) visible even if icon_only bookmarks bar style is active,
    //in which case the entry should be hidden automatically because of bookmarks change handler
    gtk_widget_set_visible(GTK_WIDGET(entry), true);
    
    orion_editable_cell_entry_set_editable(entry,true);
    gtk_widget_grab_focus(GTK_WIDGET(entry));
}

void
bookmarks_bar_open_in_new_tabs(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    orion::BookmarkFolderId folder_id = orion::BookmarkFolderId(g_variant_get_int64(parameter));
    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
    orion_webview_tab_view_load_bookmark_folder(view, folder_id);
}

void
hide_bookmarks_bar(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    global_core_api->set_setting(main_window_get_current_profile_id(win), orion::settings::appearance::show_bookmarks_bar, false,
        [](orion::SetSettingReply<bool> reply){
            VERIFY_LOG(reply.err);
        });
}

void
bookmarks_bar_style(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    const char* parameter_string = g_variant_get_string(parameter, NULL);
    char* end;
    int val = strtol(parameter_string, &end, 10);
    if((size_t)(end-parameter_string)!=strlen(parameter_string))
    {
        orion::log_debug("programming error: bookmarks_bar_style action got passed a bad string: \"%s\"", parameter_string);
        return;
    }
    orion::settings::BookmarksBarStyle style = orion::settings::BookmarksBarStyle(val);
    global_core_api->set_setting(main_window_get_current_profile_id(win), orion::settings::appearance::bookmarks_bar_style, style,
        [](orion::SetSettingReply<orion::settings::BookmarksBarStyle> reply){
            VERIFY_LOG(reply.err);
        });
}

//-------------------------------------------------------------------------
// Window List Button
//-------------------------------------------------------------------------

void
window_list_button_style(GSimpleAction* action, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    const char* parameter_string = g_variant_get_string(parameter, NULL);
    char* end;
    int val = strtol(parameter_string, &end, 10);
    if((size_t)(end-parameter_string)!=strlen(parameter_string))
    {
        orion::log_debug("programming error: window_list_button_style action got passed a bad string: \"%s\"", parameter_string);
        return;
    }
    orion::settings::WindowListButtonStyle style = orion::settings::WindowListButtonStyle(val);
    global_core_api->set_setting(main_window_get_current_profile_id(win), orion::settings::appearance::window_list_button_style, style,
        [](orion::SetSettingReply<orion::settings::WindowListButtonStyle> reply){
            VERIFY_LOG(reply.err);
        });
}


} // namespace orion::gtk::main_window
