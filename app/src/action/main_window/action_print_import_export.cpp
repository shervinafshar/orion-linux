#define ENABLE_VERBOSE_LOGS 0

#include "action_internal.h"
#include "window/delete_csv_passwords_dialog.h"
#include "window/export_profile_data_dialog.h"
#include "window/import_csv_passwords_dialog.h"
#include "window/import_html_bookmarks_dialog.h"
#include "window/import_profile_data_dialog.h"
#include "window/profile_dialog.h"
#include <adwaita.h>
#include <common/src/defer.h>
#include <glib/gi18n.h>
#include <gtk/gtkunixprint.h>

namespace orion::gtk::main_window {

#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
static WebKitWebView*
current_web_view(MainWindow* win)
{
    OrionWebviewTabContent* content = orion_webview_tab_view_get_current_tab_content(
        main_window_get_webview_tab_view(win));
    if (!content) return nullptr;
    // Print what the user sees, which is the reader mode view while reader mode is on.
    return orion_webview_tab_content_get_displayed_webview(content);
}

struct FilePrinterSearch {
    std::string name;
};

// GTK localizes the name of its file printer ("Print to File"), and WebKit finds
// the printer by exact name, so ask GTK for the real name instead of hard-coding it.
// The file backend is the only virtual printer that takes PDF.
// shortcut: GtkPrinter is deprecated since GTK 4.10 and has no replacement for this, drop once WebKitGTK offers one.
static std::string
find_file_printer_name()
{
    FilePrinterSearch search;
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    gtk_enumerate_printers([](GtkPrinter* printer, gpointer data) -> gboolean {
        if (!gtk_printer_is_virtual(printer) || !gtk_printer_accepts_pdf(printer)) return FALSE;
        static_cast<FilePrinterSearch*>(data)->name = gtk_printer_get_name(printer);
        return TRUE; // stop
    }, &search, nullptr, TRUE);
    G_GNUC_END_IGNORE_DEPRECATIONS
    return search.name;
}

static void
on_print_operation_failed(WebKitPrintOperation* operation, GError* error, gpointer)
{
    orion::log_error("print failed: %s", error ? error->message : "unknown error");
}
#endif // defined(ENABLE_WEBKIT) && ENABLE_WEBKIT

static void
on_export_as_pdf_ready(GObject* source_object, GAsyncResult* result, gpointer data)
{
	orion::log_info("on_export_as_pdf_ready()");

    // data is a heap-allocated weak ref to the web view to export
    auto* web_view_weak = static_cast<orion::gtk::WeakRefWrapper*>(data);
    defer([web_view_weak]{ delete web_view_weak; });

	GError* error_ptr = NULL;

	GFile* file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source_object), result, &error_ptr);

	if (error_ptr != NULL) {
		if (error_ptr->code == GTK_DIALOG_ERROR_DISMISSED) {
			orion::log_info("on_export_as_pdf_ready: user dismissed the dialog by clicking Cancel button");
		} else {
		    orion::log_error("on_export_as_pdf_ready: failed to save file: %s (GError code %d)", error_ptr->message, error_ptr->code);
        }
		g_error_free(error_ptr);
	}

	if (file == NULL) return;
    defer([file]{ g_object_unref(file); });
    orion::log_info("on_export_as_pdf_ready: %s", g_file_peek_path(file));

#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
    auto web_view_strong = web_view_weak->lock();
    if (!web_view_strong) return;

    // Print silently to GTK's file printer with PDF output.
    std::string printer_name = find_file_printer_name();
    if (printer_name.empty()) {
        orion::log_error("on_export_as_pdf_ready: GTK has no file printer, trying the English name");
        printer_name = "Print to File";
    }
    char* uri = g_file_get_uri(file);
    GtkPrintSettings* settings = gtk_print_settings_new();
    gtk_print_settings_set_printer(settings, printer_name.c_str());
    gtk_print_settings_set(settings, GTK_PRINT_SETTINGS_OUTPUT_URI, uri);
    gtk_print_settings_set(settings, GTK_PRINT_SETTINGS_OUTPUT_FILE_FORMAT, "pdf");
    g_free(uri);

    WebKitPrintOperation* operation = webkit_print_operation_new(WEBKIT_WEB_VIEW(web_view_strong.get()));
    webkit_print_operation_set_print_settings(operation, settings);
    g_signal_connect(operation, "failed", G_CALLBACK(on_print_operation_failed), NULL);
    webkit_print_operation_print(operation);
    g_object_unref(operation);
    g_object_unref(settings);
#endif // defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
}

void
export_as_pdf(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
    WebKitWebView* web_view = current_web_view(win);
    if (!web_view) return;

	auto file_dialog = gtk_file_dialog_new();
    const char* title = webkit_web_view_get_title(web_view);
    std::string name = (title && *title) ? title : "page";
    for (char& c : name) {
        if (c == '/' || c == '\\') c = '-';
    }
    name += ".pdf";
    gtk_file_dialog_set_initial_name(file_dialog, name.c_str());

	gtk_file_dialog_save(file_dialog, GTK_WINDOW(win), NULL, on_export_as_pdf_ready,
        new orion::gtk::WeakRefWrapper(web_view));
	g_object_unref(file_dialog);
#endif // defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
}

static void
import_bookmarks_html_contents_ready_cb(GObject* source_object, GAsyncResult* result, gpointer data)
{
    orion::log_debug("import_bookmarks_html_contents_ready_cb");

    ImportHtmlBookmarksDialog* dialog = IMPORT_HTML_BOOKMARKS_DIALOG(data);
    bool should_close_dialog = true;

    // Setup deferred dialog close in case of an error
    defer([dialog,&should_close_dialog]{
        if (should_close_dialog) {
            adw_dialog_close(ADW_DIALOG(dialog));
        }
    });

    GtkRoot* root = gtk_widget_get_root(GTK_WIDGET(dialog));
    if (!root) {
        orion::log_error("import_bookmarks_html_contents_ready_cb: failed to get root for the dialog");
        return;
    }

    MainWindow* win = MAIN_WINDOW(root);
    ProfileId profile_id = main_window_get_current_profile_id(win);

    GError* error = NULL;
    char* contents = NULL;
    gsize length = 0;

    g_file_load_contents_finish(
        G_FILE(source_object),
        result,
        &contents, // contents_out
        &length, // length_out
        NULL, // etag_out
        &error
    );

    if (error) {
        defer([error]{ g_error_free(error); });
        log_error("import_bookmarks_html_contents_ready_cb: failed to read file contents: %s (GError code %d)",
            error->message, error->code
        );
        return;
    }

    defer([contents]{ g_free(contents); });

    std::string html(contents);

    auto now = std::chrono::system_clock::now();
    auto today = std::chrono::floor<std::chrono::days>(now);
    
    // name prefix for the imported bookmark folder
    std::string name_prefix = std::format("{} {:%F}", _("Imported"), today);

    // No error encountered, avoid closing the dialog immediately in defer above
    should_close_dialog = false; 
    orion::gtk::WeakRefWrapper dialog_weak(dialog);

    global_core_api->import_bookmarks_from_html(
        profile_id,
        html,
        name_prefix,
        [dialog_weak](int num_imported, orion::Error err){
            auto dialog_strong = dialog_weak.lock();
            if (!dialog_strong) return;
            ImportHtmlBookmarksDialog* dialog = IMPORT_HTML_BOOKMARKS_DIALOG(dialog_strong.get());

            import_html_bookmarks_dialog_set_result(dialog, num_imported, err);

            VERIFY_LOG(err);
        }
    );
}

static void
import_bookmarks_html_file_ready_cb(GObject* source_object, GAsyncResult* result, gpointer data)
{
	orion::log_debug("import_bookmarks_html_file_ready_cb");
    MainWindow* win = MAIN_WINDOW(data);

	GError* error = NULL;

	GFile* file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source_object), result, &error);

	if (error) {
        defer([error]{ g_error_free(error); });
		if (error->code == GTK_DIALOG_ERROR_DISMISSED) {
			orion::log_debug("import_bookmarks_html_file_ready_cb: user dismissed the dialog by clicking Cancel button");
		} else {
		    orion::log_error(
                "import_bookmarks_html_file_ready_cb: failed to open file: %s (GError code %d)",
                error->message, error->code
            );
        }
        return;
	}

    defer([file]{ g_object_unref(file); });

	if (!file) return;

    std::string path = g_file_peek_path(file);
    orion::log_debug("import_bookmarks_html_file_ready_cb: %s", path.c_str());

    // Modal dialog
    AdwDialog* dialog = import_html_bookmarks_dialog_new();
    adw_dialog_present(dialog, GTK_WIDGET(win));

    g_file_load_contents_async(
        file,
        NULL, // cancellable
        import_bookmarks_html_contents_ready_cb,
        dialog // user_data
    );
}

void
import_bookmarks_html_file(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
	auto file_dialog = gtk_file_dialog_new();
	gtk_file_dialog_open(file_dialog, GTK_WINDOW(win), NULL, import_bookmarks_html_file_ready_cb, win);
	g_object_unref(file_dialog);
}

namespace {
    struct FileReadData {
        ProfileId profile_id;
        GtkWidget* parent{};
        std::string csv_file_path;
        bool show_open_passwords_button{};
    };
}

static void
on_import_passwords_csv_file_read(GObject* object, GAsyncResult* result, gpointer user_data)
{
    FileReadData* read_data = static_cast<FileReadData*>(user_data);
    defer([read_data]{ delete read_data; });
    
    ProfileId profile_id = read_data->profile_id;
    GtkWidget* parent = read_data->parent;
    std::string csv_file_path = read_data->csv_file_path;
    bool show_open_passwords_button = read_data->show_open_passwords_button;

    GError* error = NULL;
    gchar* contents = NULL;
    gsize length = 0;

    gboolean success = g_file_load_contents_finish(
        G_FILE(object),
        result,
        &contents,
        &length,
        NULL, // etag_out
        &error
    );
    defer([contents]{ g_free(contents); });
    if (error) {
        defer([error]{ g_error_free(error); });
        log_error("on_import_passwords_csv_file_read: failed to read file contents (GError code %d)", error->code);
        return;
    }
    log_info("on_import_passwords_csv_file_read: read %zu bytes, success: %d", length, success);

    WeakRefWrapper parent_weak(parent);

    std::string csv_text(contents, length);
    ImportPasswordItemsFromCsvQuery query{
        .profile_id = profile_id,
        .csv_text = csv_text,
    };

    global_core_api->import_password_items_from_csv(query,
        [parent_weak,csv_file_path,show_open_passwords_button](ImportPasswordItemsFromCsvReply reply){
            VERIFY_LOG(reply.err);

            auto parent_strong = parent_weak.lock();
            if (!parent_strong) return;
            GtkWidget* parent = GTK_WIDGET(parent_strong.get());

            log_info("on_import_passwords_csv_file_read: imported=%zu not_imported=%zu",
                reply.imported.size(), reply.not_imported.size()
            );

            if (reply.not_imported.empty()) {
                uint n_imported = static_cast<uint>(reply.imported.size());
                AdwDialog* dialog = delete_csv_passwords_dialog_new_for_import_result(n_imported, csv_file_path.c_str());
                adw_dialog_present(dialog, parent);
            } else {
                // some items were not imported, show the dialog with details
                ImportCsvPasswordsDialogOptions options{
                    .n_imported = static_cast<uint>(reply.imported.size()),
                    .not_imported_items = reply.not_imported,
                    .show_open_passwords_button = show_open_passwords_button,
                };
                AdwDialog* dialog = import_csv_passwords_dialog_new_for_import_result(options);
                adw_dialog_present(dialog, parent);
            }
        });
}

struct FileChosenData {
    MainWindow* main_window;
    bool show_open_passwords_button;
};

static void
on_import_passwords_csv_file_chosen(GObject* object, GAsyncResult* result, gpointer user_data)
{
    FileChosenData* data = static_cast<FileChosenData*>(user_data);
    defer([data]{ delete data; });

    MainWindow* main_window = data->main_window;
    bool show_open_passwords_button = data->show_open_passwords_button;

	GError* error = NULL;
	GFile* file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(object), result, &error);
	if (error) {
        defer([error]{ g_error_free(error); });
		if (error->code == GTK_DIALOG_ERROR_DISMISSED) {
			log_info("on_import_passwords_csv_file_chosen: user dismissed the dialog by clicking Cancel button");
		}
		log_error("on_import_passwords_csv_file_chosen: failed to open file (GError code %d)", error->code);
        return;
	}
    defer([file]{ g_object_unref(file); });
    
    FileReadData* read_data = new FileReadData{
        .profile_id = main_window_get_current_profile_id(main_window),
        .parent = GTK_WIDGET(main_window),
        .csv_file_path = g_file_peek_path(file),
        .show_open_passwords_button = show_open_passwords_button,
    };
    
    g_file_load_contents_async(
        file,
        NULL, // cancellable
        on_import_passwords_csv_file_read,
        read_data // user_data
    );
}

void
import_passwords_csv_file_internal(MainWindow* main_window, bool show_passwords_button)
{
    FileChosenData* data = new FileChosenData{
        .main_window = main_window,
        .show_open_passwords_button = show_passwords_button,
    };

	GtkFileDialog* file_dialog = gtk_file_dialog_new();

	gtk_file_dialog_open(
        file_dialog,
        GTK_WINDOW(main_window),
        NULL, // cancellable
        on_import_passwords_csv_file_chosen,
        data // user_data
    );
	defer([file_dialog]{ g_object_unref(file_dialog); });
}

void
import_passwords_csv_file_main_menu(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    import_passwords_csv_file_internal(MAIN_WINDOW(user_data), /* show_passwords_button */ true);
}

void
import_passwords_csv_file(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    import_passwords_csv_file_internal(MAIN_WINDOW(user_data), /* show_passwords_button */ false);
}

static void
present_import_profile_data_dialog(MainWindow* main_window, const std::string& source_directory, orion::ProfileId profile_id)
{
    AdwDialog* dialog = import_profile_data_dialog_new_for_file_name(source_directory.c_str(), profile_id);
    adw_dialog_present(dialog, GTK_WIDGET(main_window));
}

static void
present_create_import_profile_dialog(MainWindow* main_window, const std::string& source_directory)
{
    orion::gtk::WeakRefWrapper main_window_weak(main_window);
    AdwDialog* dialog = profile_dialog_new_import([main_window_weak, source_directory](orion::CreateProfileReply reply){
        if (reply.err) {
            VERIFY_LOG(reply.err);
            return;
        }

        auto main_window_ref = main_window_weak.lock();
        if (!main_window_ref) {
            return;
        }

        MainWindow* main_window = MAIN_WINDOW(main_window_ref.get());
        present_import_profile_data_dialog(main_window, source_directory, reply.id);
    });
    adw_dialog_present(dialog, GTK_WIDGET(main_window));
}

static void
on_import_profile_data_directory_chosen(GObject* object, GAsyncResult* result, gpointer user_data)
{
    MainWindow* main_window = MAIN_WINDOW(user_data);

    GError* error = NULL;
    GFile* file = gtk_file_dialog_select_folder_finish(GTK_FILE_DIALOG(object), result, &error);
    if (error) {
        defer([error]{ g_error_free(error); });
        if (error->code == GTK_DIALOG_ERROR_DISMISSED) {
            log_info("on_import_profile_data_directory_chosen: user dismissed the dialog by clicking Cancel button");
            return;
        }
        log_error("on_import_profile_data_directory_chosen: failed to select folder: %s (GError code %d)",
            error->message, error->code
        );
        return;
    }
    defer([file]{ g_object_unref(file); });

    gchar* source_directory = g_file_get_path(file);
    if (!source_directory) {
        source_directory = g_file_get_parse_name(file);
    }
    defer([source_directory]{ g_free(source_directory); });

    if (!source_directory || source_directory[0] == '\0') {
        log_error("on_import_profile_data_directory_chosen: failed to read selected folder path");
        return;
    }

    log_info("on_import_profile_data_directory_chosen: %s", source_directory);
    present_create_import_profile_dialog(main_window, source_directory);
}

void
import_profile_data(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    GtkFileDialog* file_dialog = gtk_file_dialog_new();
    gtk_file_dialog_select_folder(
        file_dialog,
        GTK_WINDOW(win),
        NULL, // cancellable
        on_import_profile_data_directory_chosen,
        win // user_data
    );
    defer([file_dialog]{ g_object_unref(file_dialog); });
}

static void
on_export_profile_data_file_chosen(GObject* object, GAsyncResult* result, gpointer user_data)
{
    MainWindow* main_window = MAIN_WINDOW(user_data);

    GError* error = NULL;
    GFile* file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(object), result, &error);
    if (error) {
        defer([error]{ g_error_free(error); });
        if (error->code == GTK_DIALOG_ERROR_DISMISSED) {
            log_info("on_export_profile_data_file_chosen: user dismissed the dialog by clicking Cancel button");
            return;
        }
        log_error("on_export_profile_data_file_chosen: failed to save file: %s (GError code %d)",
            error->message, error->code
        );
        return;
    }
    defer([file]{ g_object_unref(file); });

    gchar* file_name = g_file_get_path(file);
    if (!file_name) {
        file_name = g_file_get_parse_name(file);
    }
    defer([file_name]{ g_free(file_name); });

    if (!file_name) {
        log_error("on_export_profile_data_file_chosen: failed to read file path from selected file");
        return;
    }

    log_info("on_export_profile_data_file_chosen: %s", file_name);

    AdwDialog* dialog = export_profile_data_dialog_new_for_file_name(
        file_name, main_window_get_current_profile_id(main_window)
    );
    adw_dialog_present(dialog, GTK_WIDGET(main_window));
}

void
export_profile_data(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
	GtkFileDialog* file_dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_initial_name(file_dialog, "profile");
	gtk_file_dialog_save(
        file_dialog,
        GTK_WINDOW(win),
        NULL, // cancellable
        on_export_profile_data_file_chosen,
        win // user_data
    );
	defer([file_dialog]{ g_object_unref(file_dialog); });
}

static void
export_bookmarks_write_ready_cb(GObject* object, GAsyncResult* result, gpointer data)
{
    GError* error = NULL;
    gboolean success = g_file_replace_contents_finish(
        G_FILE(object),
        result,
        NULL, // new_etag
        &error
    );
    if (error) {
        defer([error]{ g_error_free(error); });
        orion::log_error("export_bookmarks_file_dialog_save_cb: error writing HTML to file: %s", error->message);
        return;
    }
    orion::log_debug("export_bookmarks_file_dialog_save_cb: write HTML to file result: %d", success);
}

static void
export_bookmarks_file_dialog_save_cb(GObject* source_object, GAsyncResult* result, gpointer data)
{
    orion::log_debug("export_bookmarks_file_dialog_save_cb");
    MainWindow* win = MAIN_WINDOW(data);
    ProfileId profile_id = main_window_get_current_profile_id(win);

    GError* error = NULL;

    GFile* file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source_object), result, &error);

    if (error) {
        defer([error]{ g_error_free(error); });
        if (error->code == GTK_DIALOG_ERROR_DISMISSED) {
            orion::log_debug("export_bookmarks_file_dialog_save_cb: user dismissed the dialog by clicking Cancel button");
        } else {
            orion::log_error(
                "export_bookmarks_file_dialog_save_cb: failed to save file: %s (GError code %d)",
                error->message, error->code
            );
        }
        return;
    }

    defer([file]{ g_object_unref(file); });
    if (!file) return;

    std::string path = g_file_peek_path(file);
    orion::log_info("export_bookmarks_file_dialog_save_cb: %s", path.c_str());

    global_core_api->export_bookmarks_to_html(
        profile_id,
        [profile_id,path](const std::string& html, orion::Error err){
            VERIFY_LOG(err);
            //printf("%s\n", html.c_str());
            GFile* file = g_file_new_for_path(path.c_str());
            defer([file]{ g_object_unref(file); });

            GBytes* contents = g_bytes_new(html.c_str(), html.size());
            defer([contents]{ g_bytes_unref(contents); });

            // Note that if we use g_file_replace_contents_async instead, then we have to make sure
            // that contents buffer is kept alive until the finish callback is called. So calling
            // g_file_replace_contents_bytes_async is more convenient.

            g_file_replace_contents_bytes_async(
                file,
                contents,
                NULL, // etag
                FALSE, // make_backup
                G_FILE_CREATE_REPLACE_DESTINATION,
                NULL, // cancellable
                export_bookmarks_write_ready_cb, // callback
                NULL // user_data
            );
        }
    );
}

void
export_bookmarks(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
	GtkFileDialog* file_dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_initial_name(file_dialog, "orion-linux-bookmarks.html");
    defer([file_dialog] { g_object_unref(file_dialog); });
	gtk_file_dialog_save(file_dialog, GTK_WINDOW(win), NULL, export_bookmarks_file_dialog_save_cb, win);
}

static void
on_passwords_export_csv_bytes_written(GObject* object, GAsyncResult* result, gpointer user_data)
{
    GFile* file = G_FILE(object); // do not unref here
    GError* error = nullptr;
    gboolean success = g_file_replace_contents_finish(
        file,
        result,
        NULL, // new_etag
        &error
    );
    if (error) {
        defer([error]{ g_error_free(error); });
        orion::log_error("on_passwords_export_csv_bytes_written: failed to write CSV file (GError code %d)", error->code);
        return;
    }
    orion::log_debug("on_passwords_export_csv_bytes_written: write CSV bytes to file result: %d", success);
}

static void
on_passwords_export_finished(GObject* object, GAsyncResult* result, gpointer user_data)
{
    GtkWindow* parent = GTK_WINDOW(user_data);
    GtkFileDialog* dialog = GTK_FILE_DIALOG(object);
    GError* error = nullptr;
    GFile* file = gtk_file_dialog_save_finish(dialog, result, &error);
    if (error) {
        defer([error]{ g_error_free(error); });
        orion::log_error("on_passwords_export_finished: failed to save passwords export file (GError code %d)", error->code);
        return;
    }
    // do not unref file in this scope, it is needed in callbacks

    MainWindow* main_window = MAIN_WINDOW(gtk_widget_get_root(GTK_WIDGET(parent)));
    orion::ProfileId profile_id = main_window_get_current_profile_id(main_window);

    orion::GetPasswordItemIdsQuery query{
        .profile_id = profile_id,
    };
    global_core_api->get_password_item_ids(query, [file](orion::GetPasswordItemIdsReply reply){
        VERIFY_LOG_ERR_DEFER(reply.err, g_object_unref(file)); // defer unref only on error

        global_core_api->get_password_items_csv_export(reply.ids, [file](orion::GetPasswordItemsCsvExportReply reply){
            defer([file]{ g_object_unref(file); }); // defer unref unconditionally
            VERIFY_LOG(reply.err);

            // csv_bytes must be unreffed after the async operation is done
            GBytes* csv_bytes = g_bytes_new(
                reply.csv_text.data(),
                reply.csv_text.size()
            );
            defer([csv_bytes]{ g_bytes_unref(csv_bytes); });

            // Write content asynchronously
            g_file_replace_contents_bytes_async(
                file,
                csv_bytes,
                nullptr, /* etag */
                FALSE,   /* make_backup */
                G_FILE_CREATE_REPLACE_DESTINATION,
                nullptr, /* cancellable */
                on_passwords_export_csv_bytes_written, /* callback */
                nullptr  /* user_data */
            );
        });
    });
}

void
export_passwords(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
	GtkWindow* parent = GTK_WINDOW(MAIN_WINDOW(user_data));
    GtkFileDialog* file_dialog = gtk_file_dialog_new();
    defer([file_dialog]{ g_object_unref(file_dialog); });

    gtk_file_dialog_set_initial_name(file_dialog, "passwords.csv");

    gtk_file_dialog_save(
        file_dialog,
        parent,
        NULL, /* cancellable */
        on_passwords_export_finished,
        parent /* user_data */
    );
}

void
page_setup(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
	// TODO: use GtkPrintOperation maybe? Page Setup on Mac is a system dialog
}

void
print(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
    WebKitWebView* web_view = current_web_view(win);
    if (!web_view) return;

    // Same path as window.print(): WebKit renders the page into the GTK
    // print dialog the user confirms.
    WebKitPrintOperation* operation = webkit_print_operation_new(web_view);
    g_signal_connect(operation, "failed", G_CALLBACK(on_print_operation_failed), NULL);
    webkit_print_operation_run_dialog(operation, GTK_WINDOW(win));
    g_object_unref(operation);
#endif // defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
}


} // namespace orion::gtk::main_window
