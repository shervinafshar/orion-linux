#include <gdk/gdk.h>

#include "../app.h"
#include "install_site_as_app_dialog.h"
#include <glib/gi18n.h>
#include <glib/gstdio.h>
#include <string>

#include <common/src/defer.h>
#include <common/src/log.h>
#include <common/src/uri.h>

#include "util/dialog_util.h"
#include "window/main_window/main_window.h"
#include "window/orion_webview_tabview_widgets/orion_webview_tab_content.h"

#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
#include <webkit/webkit.h>
#endif

// "Install Site as App": writes a launcher (.desktop file) to the user's
// applications folder. The launcher starts Orion with --web-app=<url>, which
// opens the site in a window without the browser toolbars.

struct _InstallSiteAsAppDialog
{
	AdwDialog parent;
    GtkImage* icon_image;
    GtkLabel* title_label;
    GtkLabel* url_label;
    GtkEntry* name_entry;
    GtkEntry* url_entry;
    GtkLabel* location_label;
    GtkButton* create_button;

    GdkTexture* site_icon;  // the tab's favicon, if any
    gchar* custom_icon_path; // a file picked with Browse…, if any
};

G_DEFINE_TYPE(InstallSiteAsAppDialog, install_site_as_app_dialog, ADW_TYPE_DIALOG)

AdwDialog*
install_site_as_app_dialog_new()
{
	return ADW_DIALOG(g_object_new(INSTALL_SITE_AS_APP_DIALOG_TYPE, NULL));
}

static std::string
applications_dir()
{
    return std::string(g_get_user_data_dir()) + G_DIR_SEPARATOR_S "applications";
}

static std::string
icons_dir()
{
    return std::string(g_get_user_data_dir()) + G_DIR_SEPARATOR_S APPLICATION_COMMAND G_DIR_SEPARATOR_S "web-apps";
}

// File-name part from the app name: lower case letters, digits and dashes.
static std::string
slug_for(const std::string& name)
{
    std::string slug;
    for (unsigned char c : name) {
        if (g_ascii_isalnum(c)) slug += (char)g_ascii_tolower(c);
        else if (!slug.empty() && slug.back() != '-') slug += '-';
    }
    while (!slug.empty() && slug.back() == '-') slug.pop_back();
    return slug.empty() ? "app" : slug;
}

// One argument of a desktop-entry Exec line: quoted, with the characters
// " ` $ and backslash escaped, and % doubled (field codes).
static std::string
exec_arg(const std::string& arg)
{
    std::string out = "\"";
    for (char c : arg) {
        if (c == '"' || c == '`' || c == '$' || c == '\\') out += '\\';
        if (c == '%') out += '%';
        out += c;
    }
    return out + "\"";
}

// The Orion binary that is running now, so launchers work for an
// installed Orion and for one run from an unpacked folder.
static std::string
orion_executable()
{
    gchar* exe = g_file_read_link("/proc/self/exe", NULL);
    std::string path = exe ? exe : APPLICATION_COMMAND;
    g_free(exe);
    return path;
}

static void
update_create_sensitivity(InstallSiteAsAppDialog* self)
{
    std::string name = gtk_editable_get_text(GTK_EDITABLE(self->name_entry));
    std::string url = gtk_editable_get_text(GTK_EDITABLE(self->url_entry));
    auto scheme = orion::Uri::parse_strict(url.c_str()).known_scheme();
    bool ok = !name.empty() && (scheme == orion::Uri::Scheme::http || scheme == orion::Uri::Scheme::https);
    gtk_widget_set_sensitive(GTK_WIDGET(self->create_button), ok);

    std::string slug = slug_for(name);
    std::string location = applications_dir() + G_DIR_SEPARATOR_S "orion-webapp-" + slug + ".desktop";
    gtk_label_set_text(self->location_label, location.c_str());
    gtk_label_set_text(self->title_label, name.c_str());
    gtk_label_set_text(self->url_label, url.c_str());
}

static void
on_cancel_clicked(GtkButton* button, gpointer user_data)
{
    adw_dialog_close(ADW_DIALOG(user_data));
}

static void
on_create_clicked(GtkButton* button, gpointer user_data)
{
    InstallSiteAsAppDialog* self = INSTALL_SITE_AS_APP_DIALOG(user_data);
    std::string name = gtk_editable_get_text(GTK_EDITABLE(self->name_entry));
    std::string url = gtk_editable_get_text(GTK_EDITABLE(self->url_entry));
    std::string slug = slug_for(name);

    // Icon: the picked file, else the site icon, else Orion's icon.
    std::string icon = APPLICATION_ID;
    if (self->custom_icon_path) {
        icon = self->custom_icon_path;
    } else if (self->site_icon) {
        g_mkdir_with_parents(icons_dir().c_str(), 0755);
        std::string png = icons_dir() + G_DIR_SEPARATOR_S + slug + ".png";
        if (gdk_texture_save_to_png(self->site_icon, png.c_str())) {
            icon = png;
        } else {
            orion::log_warning("web app: could not save icon to %s", png.c_str());
        }
    }

    GKeyFile* desktop = g_key_file_new();
    defer([desktop]{ g_key_file_free(desktop); });
    const char* group = G_KEY_FILE_DESKTOP_GROUP;
    g_key_file_set_string(desktop, group, G_KEY_FILE_DESKTOP_KEY_TYPE, G_KEY_FILE_DESKTOP_TYPE_APPLICATION);
    g_key_file_set_string(desktop, group, G_KEY_FILE_DESKTOP_KEY_NAME, name.c_str());
    gchar* comment = g_strdup_printf(_("%s, a web app opened with Orion"), url.c_str());
    g_key_file_set_string(desktop, group, G_KEY_FILE_DESKTOP_KEY_COMMENT, comment);
    g_free(comment);
    std::string exec = exec_arg(orion_executable()) + " " + exec_arg("--web-app=" + url);
    g_key_file_set_string(desktop, group, G_KEY_FILE_DESKTOP_KEY_EXEC, exec.c_str());
    g_key_file_set_string(desktop, group, G_KEY_FILE_DESKTOP_KEY_ICON, icon.c_str());
    g_key_file_set_boolean(desktop, group, G_KEY_FILE_DESKTOP_KEY_TERMINAL, FALSE);
    g_key_file_set_string(desktop, group, G_KEY_FILE_DESKTOP_KEY_CATEGORIES, "Network;");
    g_key_file_set_boolean(desktop, group, G_KEY_FILE_DESKTOP_KEY_STARTUP_NOTIFY, TRUE);
    g_key_file_set_string(desktop, group, "X-Orion-WebApp-URL", url.c_str());

    g_mkdir_with_parents(applications_dir().c_str(), 0755);
    std::string path = applications_dir() + G_DIR_SEPARATOR_S "orion-webapp-" + slug + ".desktop";
    GError* err = NULL;
    if (!g_key_file_save_to_file(desktop, path.c_str(), &err)) {
        orion::log_error("web app: could not write %s: %s", path.c_str(), err->message);
        AdwDialog* alert = adw_alert_dialog_new(_("Could Not Create App"), err->message);
        adw_alert_dialog_add_response(ADW_ALERT_DIALOG(alert), "close", _("Close"));
        adw_dialog_present(alert, GTK_WIDGET(self));
        g_error_free(err);
        return;
    }
    g_chmod(path.c_str(), 0755); // some desktops only trust executable launchers
    orion::log_info("web app: created %s", path.c_str());

    // Open it now, as the launcher would.
    orion_app_open_web_app(ORION_APP(g_application_get_default()), url);
    adw_dialog_close(ADW_DIALOG(self));
}

static void
on_icon_file_chosen(GObject* source, GAsyncResult* result, gpointer user_data)
{
    InstallSiteAsAppDialog* self = INSTALL_SITE_AS_APP_DIALOG(user_data);
    defer([self]{ g_object_unref(self); });
    GFile* file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), result, NULL);
    if (!file) return;
    defer([file]{ g_object_unref(file); });
    gchar* path = g_file_get_path(file);
    if (!path) return;
    g_free(self->custom_icon_path);
    self->custom_icon_path = path;
    gtk_image_set_from_file(self->icon_image, path);
}

static void
on_app_icon_browse_clicked(GtkButton* button, gpointer user_data)
{
    InstallSiteAsAppDialog* self = INSTALL_SITE_AS_APP_DIALOG(user_data);
    GtkFileDialog* file_dialog = gtk_file_dialog_new();
    defer([file_dialog]{ g_object_unref(file_dialog); });
    gtk_file_dialog_set_title(file_dialog, _("Choose App Icon"));
    GtkFileFilter* filter = gtk_file_filter_new();
    gtk_file_filter_set_name(filter, _("Images"));
    gtk_file_filter_add_mime_type(filter, "image/png");
    gtk_file_filter_add_mime_type(filter, "image/svg+xml");
    GListStore* filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
    g_list_store_append(filters, filter);
    g_object_unref(filter);
    gtk_file_dialog_set_filters(file_dialog, G_LIST_MODEL(filters));
    g_object_unref(filters);
	gtk_file_dialog_open(file_dialog, orion::gtk::get_parent_window(GTK_WIDGET(self)), NULL,
        on_icon_file_chosen, g_object_ref(self));
}

static void
on_location_browse_clicked(GtkButton* button, gpointer user_data)
{
    InstallSiteAsAppDialog* self = INSTALL_SITE_AS_APP_DIALOG(user_data);
    g_mkdir_with_parents(applications_dir().c_str(), 0755);
    GFile* dir = g_file_new_for_path(applications_dir().c_str());
    defer([dir]{ g_object_unref(dir); });
    GtkFileLauncher* launcher = gtk_file_launcher_new(dir);
    defer([launcher]{ g_object_unref(launcher); });
    gtk_file_launcher_launch(launcher, orion::gtk::get_parent_window(GTK_WIDGET(self)), NULL, NULL, NULL);
}

static void
on_entry_changed(GtkEditable* editable, gpointer user_data)
{
    update_create_sensitivity(INSTALL_SITE_AS_APP_DIALOG(user_data));
}

// Fill in the current tab's title, address and icon.
static void
install_site_as_app_dialog_map(GtkWidget* widget)
{
    GTK_WIDGET_CLASS(install_site_as_app_dialog_parent_class)->map(widget);
    InstallSiteAsAppDialog* self = INSTALL_SITE_AS_APP_DIALOG(widget);
    if (gtk_editable_get_text(GTK_EDITABLE(self->url_entry))[0]) return; // filled already

    GtkRoot* root = gtk_widget_get_root(widget);
    if (!root || !MAIN_IS_WINDOW(root)) return;
    OrionWebviewTabContent* content = main_window_get_current_tab_content(MAIN_WINDOW(root));
    if (!content) return;

    std::string url = orion_webview_tab_content_get_uri(content).uri();
    std::string title = orion_webview_tab_content_get_title(content);
    if (title.empty()) title = orion::Uri::parse_strict(url.c_str()).authority();
    gtk_editable_set_text(GTK_EDITABLE(self->name_entry), title.c_str());
    gtk_editable_set_text(GTK_EDITABLE(self->url_entry), url.c_str());

#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
    if (WebKitWebView* view = orion_webview_tab_content_get_webview(content)) {
        if (GdkTexture* favicon = webkit_web_view_get_favicon(view)) {
            g_set_object(&self->site_icon, favicon);
            gtk_image_set_from_paintable(self->icon_image, GDK_PAINTABLE(favicon));
        }
    }
#endif
    update_create_sensitivity(self);
}

static void
install_site_as_app_dialog_finalize(GObject* object)
{
    InstallSiteAsAppDialog* self = INSTALL_SITE_AS_APP_DIALOG(object);
    g_clear_object(&self->site_icon);
    g_clear_pointer(&self->custom_icon_path, g_free);
    G_OBJECT_CLASS(install_site_as_app_dialog_parent_class)->finalize(object);
}

static void
install_site_as_app_dialog_init(InstallSiteAsAppDialog* self)
{
	gtk_widget_init_template(GTK_WIDGET(self));
    g_signal_connect(self->name_entry, "changed", G_CALLBACK(on_entry_changed), self);
    g_signal_connect(self->url_entry, "changed", G_CALLBACK(on_entry_changed), self);
    gtk_widget_set_sensitive(GTK_WIDGET(self->create_button), FALSE);
    adw_dialog_set_default_widget(ADW_DIALOG(self), GTK_WIDGET(self->create_button));
}

static void
install_site_as_app_dialog_class_init(InstallSiteAsAppDialogClass* klass)
{
    G_OBJECT_CLASS(klass)->finalize = install_site_as_app_dialog_finalize;
    GtkWidgetClass* widget_class = GTK_WIDGET_CLASS(klass);
    widget_class->map = install_site_as_app_dialog_map;
	gtk_widget_class_set_template_from_resource(widget_class, GRESOURCE_PREFIX "/src/window/install_site_as_app_dialog.ui");
    gtk_widget_class_bind_template_child(widget_class, InstallSiteAsAppDialog, icon_image);
    gtk_widget_class_bind_template_child(widget_class, InstallSiteAsAppDialog, title_label);
    gtk_widget_class_bind_template_child(widget_class, InstallSiteAsAppDialog, url_label);
    gtk_widget_class_bind_template_child(widget_class, InstallSiteAsAppDialog, name_entry);
    gtk_widget_class_bind_template_child(widget_class, InstallSiteAsAppDialog, url_entry);
    gtk_widget_class_bind_template_child(widget_class, InstallSiteAsAppDialog, location_label);
    gtk_widget_class_bind_template_child(widget_class, InstallSiteAsAppDialog, create_button);
    gtk_widget_class_bind_template_callback(widget_class, on_cancel_clicked);
    gtk_widget_class_bind_template_callback(widget_class, on_create_clicked);
    gtk_widget_class_bind_template_callback(widget_class, on_app_icon_browse_clicked);
    gtk_widget_class_bind_template_callback(widget_class, on_location_browse_clicked);
}
