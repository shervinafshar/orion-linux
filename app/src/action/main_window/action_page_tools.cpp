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
#include "window/install_site_as_app_dialog.h"
#include "window/low_power_mode_dialog.h"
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
#include <filesystem>
#include <glib/gi18n.h>

namespace orion::gtk::main_window {

#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
static WebKitWebView*
screenshot_web_view(MainWindow* win)
{
    OrionWebviewTabContent* content = orion_webview_tab_view_get_current_tab_content(
        main_window_get_webview_tab_view(win));
    return content ? orion_webview_tab_content_get_webview(content) : nullptr;
}

// "<page title> 2026-12-14 at 13.05.42.png", safe as a file name.
static std::string
screenshot_file_name(const char* title)
{
    std::string name = title && *title ? title : _("Screenshot");
    for (char& c : name) {
        if (c == '/' || c == '\\' || c == ':' || static_cast<unsigned char>(c) < 0x20) c = '-';
    }
    if (name.size() > 80) name.resize(80);
    GDateTime* now = g_date_time_new_now_local();
    char* stamp = g_date_time_format(now, "%Y-%m-%d at %H.%M.%S");
    name += std::string(" ") + stamp + ".png";
    g_free(stamp);
    g_date_time_unref(now);
    return name;
}

static void
on_screenshot_save_ready(GObject* source, GAsyncResult* result, gpointer data)
{
    UNIQUE_PTR(GdkTexture, g_object_unref) texture(static_cast<GdkTexture*>(data));
    GError* error = nullptr;
    GFile* file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), result, &error);
    if (!file) {
        if (error) g_error_free(error); // cancelled
        return;
    }
    char* path = g_file_get_path(file);
    if (!path || !gdk_texture_save_to_png(texture.get(), path)) {
        orion::log_error("take_screenshot: could not write %s", path ? path : "(no local path)");
    } else {
        orion::log_info("take_screenshot: saved %s", path);
    }
    g_free(path);
    g_object_unref(file);
}

struct ScreenshotRequest {
    orion::gtk::WeakRefWrapper win;
    std::string file_name;
};

static void
on_screenshot_snapshot_ready(GObject* source, GAsyncResult* result, gpointer data)
{
    std::unique_ptr<ScreenshotRequest> request(static_cast<ScreenshotRequest*>(data));
    GError* error = nullptr;
    GdkTexture* texture = webkit_web_view_get_snapshot_finish(WEBKIT_WEB_VIEW(source), result, &error);
    if (!texture) {
        orion::log_error("take_screenshot: snapshot failed: %s", error ? error->message : "unknown error");
        if (error) g_error_free(error);
        return;
    }
    auto win = request->win.lock();
    if (!win) {
        g_object_unref(texture);
        return;
    }

    GtkFileDialog* dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, _("Save Screenshot"));
    gtk_file_dialog_set_initial_name(dialog, request->file_name.c_str());
    if (const char* pictures = g_get_user_special_dir(G_USER_DIRECTORY_PICTURES)) {
        GFile* folder = g_file_new_for_path(pictures);
        gtk_file_dialog_set_initial_folder(dialog, folder);
        g_object_unref(folder);
    }
    GtkFileFilter* filter = gtk_file_filter_new();
    gtk_file_filter_set_name(filter, _("PNG image"));
    gtk_file_filter_add_mime_type(filter, "image/png");
    gtk_file_dialog_set_default_filter(dialog, filter);
    g_object_unref(filter);
    // The texture is released in on_screenshot_save_ready.
    gtk_file_dialog_save(dialog, GTK_WINDOW(win.get()), nullptr, on_screenshot_save_ready, texture);
    g_object_unref(dialog);
}

static void
take_screenshot_internal(MainWindow* win, WebKitSnapshotRegion region)
{
    WebKitWebView* view = screenshot_web_view(win);
    if (!view) return;
    auto* request = new ScreenshotRequest{
        .win = orion::gtk::WeakRefWrapper(win),
        .file_name = screenshot_file_name(webkit_web_view_get_title(view)),
    };
    webkit_web_view_get_snapshot(view, region, WEBKIT_SNAPSHOT_OPTIONS_NONE, nullptr,
        on_screenshot_snapshot_ready, request);
}
#endif // defined(ENABLE_WEBKIT) && ENABLE_WEBKIT

void
take_screenshot(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
    take_screenshot_internal(MAIN_WINDOW(user_data), WEBKIT_SNAPSHOT_REGION_VISIBLE);
#endif
}

void
take_screenshot_entire_page(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
    take_screenshot_internal(MAIN_WINDOW(user_data), WEBKIT_SNAPSHOT_REGION_FULL_DOCUMENT);
#endif
}

void
edit_text_on_page(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    orion::TabId tab_id = main_window_get_current_tab_id(win);

    if (tab_id == orion::TabId{0}) {
        orion::log_warning("edit_text_on_page: no current tab");
        return;
    }

    OrionWebviewTabContent* content = main_window_get_orion_webview_tab_content_by_tab_id(win, tab_id);

    if (!content) {
        orion::log_warning("edit_text_on_page: no content for current tab");
        return;
    }

    bool old_value = orion_webview_tab_content_get_edit_text_on_page(content);
    orion_webview_tab_content_set_edit_text_on_page(content, !old_value);
    g_simple_action_set_state(self, g_variant_new_boolean(!old_value));
}

// Test page: https://www.html-code-generator.com/javascript/disable-copy-paste-cut-input
void
allow_copy_and_paste(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    orion::TabId tab_id = main_window_get_current_tab_id(win);

    if (tab_id == orion::TabId{0}) {
        orion::log_warning("allow_copy_and_paste: no current tab");
        return;
    }

    OrionWebviewTabContent* content = main_window_get_orion_webview_tab_content_by_tab_id(win, tab_id);

    if (!content) {
        orion::log_warning("allow_copy_and_paste: no content for current tab");
        return;
    }

    orion_webview_tab_content_force_allow_copy_and_paste(content);
}

static void
on_install_extension_file_selected(GObject* source, GAsyncResult* result, gpointer user_data)
{
    std::unique_ptr<orion::gtk::WeakRefWrapper> win_weak(
        static_cast<orion::gtk::WeakRefWrapper*>(user_data)
    );
    GError* error = nullptr;
    GFile* file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), result, &error);
    if(!file) {
        if(error && error->code != GTK_DIALOG_ERROR_DISMISSED) {
            orion::log_error("Failed to select extension package: %s", error->message);
        }
        if(error) {
            g_error_free(error);
        }
        return;
    }
    defer([file]{ g_object_unref(file); });

    auto win_ref = win_weak->lock();
    if(!win_ref) {
        return;
    }

    gchar* file_path = g_file_get_path(file);
    if(!file_path) {
        orion::log_error("Selected extension package is not a local file");
        return;
    }
    defer([file_path]{ g_free(file_path); });

    std::filesystem::path path(file_path);
    std::string extension = path.extension().string();
    orion::str::to_lower(&extension);

    orion::ExtensionType type = orion::ExtensionType::not_set;
    if(extension == ".xpi") {
        type = orion::ExtensionType::firefox;
    } else if(extension == ".crx" || extension == ".zip") {
        type = orion::ExtensionType::chrome;
    }
    if(type == orion::ExtensionType::not_set) {
        orion::log_error("Unsupported extension package: %s", file_path);
        return;
    }

    MainWindow* win = MAIN_WINDOW(win_ref.get());
    orion::InstallExtensionQuery query{};
    query.profile_id = main_window_get_current_profile_id(win);
    query.sku = orion::ExtensionSku(orion::generate_uuid_v4("file:" + path.string()));
    query.type = type;
    query.file_path = path.string();
    query.name = path.stem().string();

    global_core_api->install_extension(std::move(query), [path](orion::InstallExtensionReply reply) {
        if(reply.err) {
            orion::log_error("Failed to install extension from %s", path.string().c_str());
            VERIFY_LOG(reply.err);
            return;
        }
        orion::log_debug(
            "Installed extension {%s} from %s",
            reply.id.value.c_str(),
            path.string().c_str()
        );
    });
}

void
install_from_disk(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
	GtkFileDialog* file_dialog = gtk_file_dialog_new();
    GtkFileFilter* filter = gtk_file_filter_new();
    gtk_file_filter_set_name(filter, _("Chrome and Firefox extensions"));
    gtk_file_filter_add_suffix(filter, "crx");
    gtk_file_filter_add_suffix(filter, "xpi");
    gtk_file_filter_add_suffix(filter, "zip");
    gtk_file_dialog_set_default_filter(file_dialog, filter);
    g_object_unref(filter);

	gtk_file_dialog_open(
        file_dialog,
        GTK_WINDOW(win),
        nullptr,
        on_install_extension_file_selected,
        new orion::gtk::WeakRefWrapper(win)
    );
	g_object_unref(file_dialog);
}

// Open the Notes page (orion://notes/), or switch to it when it is open.
void
notes(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
    AdwTabView* tab_view = orion_webview_tab_view_get_actual_view(view);
    int n = adw_tab_view_get_n_pages(tab_view);
    for (int i = 0; i < n; ++i) {
        AdwTabPage* page = adw_tab_view_get_nth_page(tab_view, i);
        OrionWebviewTabContainer* container = ORION_WEBVIEW_TAB_CONTAINER(adw_tab_page_get_child(page));
        if (orion_webview_tab_container_get_uri(container).uri() == "orion://notes/") {
            adw_tab_view_set_selected_page(tab_view, page);
            return;
        }
    }
    orion_webview_tab_view_new_tab_with_uri(view, "orion://notes/", {
        .autoselect = true,
        .ignore_when_opening_setting = true,
    });
}

void
enable_compatibility_mode(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    ProfileId profile_id = main_window_get_current_profile_id(win);
    std::string website = main_window_get_current_website(win);
    orion::gtk::WeakRefWrapper win_weak(win);

    global_core_api->toggle_setting(
        profile_id,
        WEBSITE_SETTING(enable_compatibility_mode, website),
        [website,profile_id,win_weak](orion::SetSettingReply<bool> reply){
            VERIFY_LOG(reply.err);
            orion::log_debug(
                "enable_compatibility_mode toggled: new_value=%d website=%s",
                reply.new_value, website.c_str()
            );

            auto win_strong = win_weak.lock();
            if (!win_strong) return;
            MainWindow* win = MAIN_WINDOW(win_strong.get());

            orion::set_enable_compatibility_mode(win, website, reply.new_value);
        }
    );
}

void
install_site_as_app(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
	adw_dialog_present(install_site_as_app_dialog_new(), GTK_WIDGET(win));
}

void
low_power_mode(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    orion::ProfileId profile_id = main_window_get_current_profile_id(win);
    orion::gtk::WeakRefWrapper win_weak(win);

    global_core_api->get_setting(profile_id, orion::settings::general::low_power_mode,
    [profile_id,win_weak](orion::GetSettingReply<bool> reply){
        VERIFY_LOG(reply.err);

        auto win_strong = win_weak.lock();
        if (!win_strong) return;
        MainWindow* win = MAIN_WINDOW(win_strong.get());

        orion::log_debug("low_power_mode: current_value=%d", reply.value);

        if (reply.value) {
            // Disable low power mode
            global_core_api->set_setting(profile_id, orion::settings::general::low_power_mode, false,
            [](orion::SetSettingReply<bool> reply){
                VERIFY_LOG(reply.err);
                orion::log_debug("low_power_mode: new_value=%d", reply.new_value);
            });
        } else {
            // Ask the user if they want to enable low power mode
            adw_dialog_present(low_power_mode_dialog_new(), GTK_WIDGET(win));
        }
    });
}

void
manage_extensions(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    AdwDialog* dialog = bookmarks_dialog_new();
	adw_dialog_present(dialog, GTK_WIDGET(win));
	bookmarks_dialog_sidebar_select(BOOKMARKS_DIALOG(dialog), 4);
}

void
show_fonts(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
open_page_in_internet_archive(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    OrionWebviewTabView* view = main_window_get_webview_tab_view(win);
    Uri current_uri = orion_webview_tab_view_get_uri(view);
    if (current_uri.uri().length() == 0) {
        orion::log_warning("open_page_in_internet_archive: current uri is empty, aborting");
        return;
    }

    std::string uri = current_uri.uri();

    // Patterns:
    // - https://web.archive.org/web/<url>
    //     opens the latest record in the archive
    // - https://web.archive.org/web/0/<url>
    //     opens the earliest record in the archive
    std::string latest_archive_uri = "https://web.archive.org/web/" + current_uri.uri();
    
    // Open the archive page in the current tab
    orion_webview_tab_view_load_uri(view, Uri::parse_strict(latest_archive_uri.c_str()));
}

//-------------------------------------------------------------------------
// Main Menu: Develop
//-------------------------------------------------------------------------

void
show_web_inspector(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
    MainWindow* win = MAIN_WINDOW(user_data);
    OrionWebviewTabView* tab_view = main_window_get_webview_tab_view(win);
    orion_webview_tab_view_show_web_inspector(tab_view);
#endif
}

void
toggle_web_inspector(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
    MainWindow* win = MAIN_WINDOW(user_data);
    OrionWebviewTabView* tab_view = main_window_get_webview_tab_view(win);
    orion_webview_tab_view_toggle_web_inspector(tab_view);
#endif
}

void
show_design_tools(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
enter_responsive_design_mode(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
open_console(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    // The Web Inspector of the current tab (its console shows the errors).
    MainWindow* win = MAIN_WINDOW(user_data);
    orion_webview_tab_view_show_web_inspector(main_window_get_webview_tab_view(win));
}

void
open_network(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
open_storage(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
open_resources(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
open_layers(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
open_graphics(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
start_performance_profile(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
edit_cookies(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
empty_cache(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
view_source(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
user_agent(GSimpleAction* action, GVariant* parameter, gpointer user_data)
{
}

//-------------------------------------------------------------------------
// Main Menu: Window
//-------------------------------------------------------------------------

void
minimize(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    gtk_window_minimize(GTK_WINDOW(win));
}

void
fill(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    gtk_window_maximize(GTK_WINDOW(win));
}

void
center(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
move_left(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
move_right(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
move_top(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
move_bottom(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
move_left_and_right(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
move_right_and_left(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
move_top_and_bottom(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
move_bottom_and_top(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
move_return_to_previous_size(GSimpleAction* self, GVariant* parameter, gpointer user_data) {}

void
show_previous_tab_accelerator(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_show_previous_tab_accel(win);
}

void
show_next_tab_accelerator(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_show_next_tab_accel(win);
}


void
show_previous_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_switch_to_previous_tab(win);
}

void
show_next_tab(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    MainWindow* win = MAIN_WINDOW(user_data);
    main_window_switch_to_next_tab(win);
}


} // namespace orion::gtk::main_window
