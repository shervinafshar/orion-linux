#include "import_browser_data_dialog.h"

#include <common/src/log.h>
#include <core/core_api.h>

#include <core/chromium_passwords.h>

#include "platform/libsecret/browser_safe_storage.h"
#include "util/text_util.h"
#include "window/main_window/main_window.h"

#include <filesystem>
#include <memory>
#include <vector>

// Imports bookmarks and recent history from another browser on this
// computer (Firefox and Chromium-family; see core/browser_import.h).
struct _ImportBrowserDataDialog
{
    AdwDialog parent;

    std::vector<orion::BrowserImportSource>* sources;
    AdwComboRow* browser_row;
    AdwSwitchRow* bookmarks_row;
    AdwSwitchRow* history_row;
    AdwSwitchRow* passwords_row; // Chromium-family (Login Data) and Firefox (logins.json) sources
    AdwPasswordEntryRow* primary_password_row; // Firefox only, shown when a primary password is needed
    GtkLabel* status_label;
    GtkButton* import_button;
};

G_DEFINE_TYPE(ImportBrowserDataDialog, import_browser_data_dialog, ADW_TYPE_DIALOG)

AdwDialog*
import_browser_data_dialog_new()
{
    return ADW_DIALOG(g_object_new(IMPORT_BROWSER_DATA_DIALOG_TYPE, NULL));
}

static void
update_import_button(ImportBrowserDataDialog* self)
{
    const bool any = adw_switch_row_get_active(self->bookmarks_row) || adw_switch_row_get_active(self->history_row)
        || (gtk_widget_get_visible(GTK_WIDGET(self->passwords_row)) && adw_switch_row_get_active(self->passwords_row));
    gtk_widget_set_sensitive(GTK_WIDGET(self->import_button), any && !self->sources->empty());
}

static void
on_switch_changed(GObject*, GParamSpec*, gpointer user_data)
{
    update_import_button(IMPORT_BROWSER_DATA_DIALOG(user_data));
}

static void on_import_clicked(GtkButton*, ImportBrowserDataDialog* self);

static void
show_done(ImportBrowserDataDialog* self, const std::string& text)
{
    gtk_widget_set_sensitive(GTK_WIDGET(self->browser_row), TRUE);
    gtk_label_set_text(self->status_label, text.c_str());
    gtk_button_set_label(self->import_button, _("Done"));
    gtk_widget_set_sensitive(GTK_WIDGET(self->import_button), TRUE);
    g_signal_handlers_disconnect_by_func(self->import_button, (gpointer)on_import_clicked, self);
    g_signal_connect_swapped(self->import_button, "clicked", G_CALLBACK(adw_dialog_close), self);
}

// Shared by the Chromium-family and Firefox imports.
static std::string
passwords_summary(int imported, int skipped)
{
    return orion::text::translatef(
        _("Imported %1$d passwords. Skipped %2$d (already saved with another password, no username or unreadable)."),
        imported, skipped);
}

// --- Passwords from Chromium-family browsers (core/chromium_passwords.h) ---------------------------------
// The browser's Safe Storage secret comes from the Secret Service. That call can block (an unlock
// prompt), so it runs on a worker thread; the import itself runs in the core on the disk thread.

struct PasswordImportJob {
    orion::gtk::WeakRefWrapper weak;
    orion::ProfileId profile_id;
    orion::BrowserImportSource source;
    std::string earlier_text; // the bookmarks and history line, if any
    std::vector<std::string> secrets;
};

static void
finish_password_import(PasswordImportJob* job, orion::CoreApi::ImportChromiumPasswordsReply reply)
{
    auto ref = job->weak.lock();
    if(!ref) return;
    ImportBrowserDataDialog* self = IMPORT_BROWSER_DATA_DIALOG(ref.get());
    gtk_widget_set_sensitive(GTK_WIDGET(self->browser_row), TRUE);
    std::string text;
    if(reply.err) {
        VERIFY_LOG(reply.err);
        // The profile folder or Login Data could not be read: typically a sandboxed (Flatpak or Snap)
        // browser or Orion without access to the other browser's folder.
        text = _("Orion cannot read this browser's profile folder, so its passwords were not imported. "
                 "A Flatpak or Snap install may need access to the folder.");
    } else {
        text = passwords_summary(reply.imported, reply.skipped);
    }
    if(!job->earlier_text.empty()) text = job->earlier_text + "\n" + text;
    show_done(self, text);
}

static void
on_keyring_lookup_done(GObject*, GAsyncResult* result, gpointer user_data)
{
    std::unique_ptr<PasswordImportJob> job(static_cast<PasswordImportJob*>(user_data));
    if(!job->weak.lock()) return; // the dialog was closed meanwhile
    auto shared = std::shared_ptr<PasswordImportJob>(std::move(job));
    global_core_api->import_chromium_passwords(shared->profile_id, shared->source, shared->secrets,
        [shared](orion::CoreApi::ImportChromiumPasswordsReply reply) {
            finish_password_import(shared.get(), std::move(reply));
        });
}

static void
keyring_lookup_thread(GTask* task, gpointer, gpointer task_data, GCancellable*)
{
    auto* job = static_cast<PasswordImportJob*>(task_data);
    job->secrets = orion::libsecret::lookup_browser_safe_storage(orion::chromium_keyring_applications(job->source.browser_name));
    g_task_return_pointer(task, nullptr, nullptr);
}

static void
start_chromium_password_import(ImportBrowserDataDialog* self, orion::ProfileId profile_id, const orion::BrowserImportSource& source,
    const std::string& earlier_text)
{
    gtk_label_set_text(self->status_label, _("Importing passwords\u2026"));
    auto* job = new PasswordImportJob{orion::gtk::WeakRefWrapper(self), profile_id, source, earlier_text, {}};
    GTask* task = g_task_new(nullptr, nullptr, on_keyring_lookup_done, job);
    g_task_set_task_data(task, job, nullptr); // not freed by the task: on_keyring_lookup_done owns it
    g_task_run_in_thread(task, keyring_lookup_thread);
    g_object_unref(task);
}

// Passwords can be tried again (after typing the primary password, or installing libnss3) without
// importing the bookmarks and history a second time.
static void
show_passwords_retry(ImportBrowserDataDialog* self, const std::string& text, bool ask_primary_password)
{
    adw_switch_row_set_active(self->bookmarks_row, FALSE);
    adw_switch_row_set_active(self->history_row, FALSE);
    gtk_widget_set_visible(GTK_WIDGET(self->primary_password_row), ask_primary_password);
    gtk_widget_set_sensitive(GTK_WIDGET(self->browser_row), TRUE);
    gtk_label_set_text(self->status_label, text.c_str());
    update_import_button(self);
}

static void
start_firefox_passwords_import(ImportBrowserDataDialog* self, orion::ProfileId profile_id, orion::BrowserImportSource source,
    std::string summary)
{
    std::string primary = gtk_editable_get_text(GTK_EDITABLE(self->primary_password_row));
    orion::gtk::WeakRefWrapper weak(self);
    global_core_api->import_firefox_passwords(profile_id, source, std::move(primary),
        [weak, summary](orion::CoreApi::ImportFirefoxPasswordsReply reply) {
            auto ref = weak.lock();
            if(!ref) return;
            ImportBrowserDataDialog* self = IMPORT_BROWSER_DATA_DIALOG(ref.get());
            using Status = orion::FirefoxPasswordsStatus;
            std::string text = summary.empty() ? summary : summary + "\n";
            if(reply.err) {
                VERIFY_LOG(reply.err);
                show_passwords_retry(self, text + _("The passwords could not be imported."), false);
                return;
            }
            switch(reply.status) {
            case Status::ok:
                gtk_editable_set_text(GTK_EDITABLE(self->primary_password_row), "");
                gtk_widget_set_visible(GTK_WIDGET(self->primary_password_row), FALSE);
                show_done(self, text + passwords_summary(reply.imported, reply.skipped));
                return;
            case Status::nss_unavailable:
                show_passwords_retry(self, text + _("Passwords cannot be read because the NSS library (libnss3) is not "
                    "installed. Install the libnss3 (or nss) package and try again."), false);
                return;
            case Status::primary_password_required:
                show_passwords_retry(self, text + _("This Firefox profile is protected by a primary password. "
                    "Enter it below and press Import."), true);
                return;
            case Status::primary_password_wrong:
                gtk_editable_set_text(GTK_EDITABLE(self->primary_password_row), "");
                show_passwords_retry(self, text + _("The primary password is incorrect. Try again."), true);
                return;
            case Status::unreadable:
                show_passwords_retry(self, text + _("The saved passwords of this profile could not be read."), false);
                return;
            }
        });
}


static void
start_passwords_import(ImportBrowserDataDialog* self, orion::ProfileId profile_id, const orion::BrowserImportSource& source,
    const std::string& earlier_text)
{
    if(source.kind == orion::BrowserImportSource::Kind::firefox)
        start_firefox_passwords_import(self, profile_id, source, earlier_text);
    else
        start_chromium_password_import(self, profile_id, source, earlier_text);
}

static void
on_import_clicked(GtkButton*, ImportBrowserDataDialog* self)
{
    const guint index = adw_combo_row_get_selected(self->browser_row);
    if(index >= self->sources->size()) return;
    MainWindow* win = MAIN_WINDOW(gtk_widget_get_root(GTK_WIDGET(self)));
    if(!win) return;

    const orion::BrowserImportSource source = (*self->sources)[index];
    const bool bookmarks = adw_switch_row_get_active(self->bookmarks_row);
    const bool history = adw_switch_row_get_active(self->history_row);
    const bool passwords = gtk_widget_get_visible(GTK_WIDGET(self->passwords_row))
        && adw_switch_row_get_active(self->passwords_row);
    const orion::ProfileId profile_id = main_window_get_current_profile_id(win);
    gtk_widget_set_sensitive(GTK_WIDGET(self->import_button), FALSE);
    gtk_widget_set_sensitive(GTK_WIDGET(self->browser_row), FALSE);
    gtk_label_set_text(self->status_label, _("Importing\u2026"));

    if(!bookmarks && !history) {
        start_passwords_import(self, profile_id, source, "");
        return;
    }

    orion::gtk::WeakRefWrapper weak(self);
    global_core_api->import_from_browser(profile_id, source, bookmarks, history,
        [weak, passwords, profile_id, source](orion::CoreApi::ImportFromBrowserReply reply) {
            auto ref = weak.lock();
            if(!ref) return;
            ImportBrowserDataDialog* self = IMPORT_BROWSER_DATA_DIALOG(ref.get());
            gtk_widget_set_sensitive(GTK_WIDGET(self->browser_row), TRUE);
            if(reply.err) {
                VERIFY_LOG(reply.err);
                gtk_label_set_text(self->status_label, _("The import failed."));
                update_import_button(self);
                return;
            }
            const std::string text = orion::text::translatef(
                _("Imported %1$d bookmarks and %2$d pages of history."), reply.bookmarks, reply.history);
            if(passwords) {
                gtk_widget_set_sensitive(GTK_WIDGET(self->browser_row), FALSE);
                start_passwords_import(self, profile_id, source, text);
                return;
            }
            show_done(self, text);
        });
}

// Passwords are offered for Chromium-family profiles with a Login Data file and for Firefox profiles with
// saved logins. The primary password row is Firefox only.
static bool
source_has_passwords(const orion::BrowserImportSource& source)
{
    if(source.kind == orion::BrowserImportSource::Kind::firefox) return orion::firefox_profile_has_logins(source);
    std::error_code ec;
    return std::filesystem::is_regular_file(std::filesystem::path(source.profile_dir) / "Login Data", ec);
}

static void
update_passwords_row(ImportBrowserDataDialog* self)
{
    const guint index = adw_combo_row_get_selected(self->browser_row);
    const bool offered = index < self->sources->size() && source_has_passwords((*self->sources)[index]);
    gtk_widget_set_visible(GTK_WIDGET(self->passwords_row), offered);
    if(!offered) gtk_widget_set_visible(GTK_WIDGET(self->primary_password_row), FALSE);
    update_import_button(self);
}

static void
on_browser_changed(GObject*, GParamSpec*, gpointer user_data)
{
    auto* self = IMPORT_BROWSER_DATA_DIALOG(user_data);
    // The combo's own label is cut off in a narrow dialog, so show the full
    // name and the profile folder in a tooltip.
    const guint index = adw_combo_row_get_selected(self->browser_row);
    if(index < self->sources->size()) {
        const auto& source = (*self->sources)[index];
        const std::string tip = source.browser_name + " \u2014 " + source.profile_name + "\n" + source.profile_dir;
        gtk_widget_set_tooltip_text(GTK_WIDGET(self->browser_row), tip.c_str());
    }
    update_passwords_row(self);
}

static void
import_browser_data_dialog_init(ImportBrowserDataDialog* self)
{
    self->sources = new std::vector<orion::BrowserImportSource>(global_core_api->find_browser_import_sources());

    adw_dialog_set_title(ADW_DIALOG(self), _("Import from Another Browser"));
    adw_dialog_set_content_width(ADW_DIALOG(self), 460);

    GtkWidget* toolbar = adw_toolbar_view_new();
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(toolbar), adw_header_bar_new());

    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_top(box, 12);
    gtk_widget_set_margin_bottom(box, 18);
    gtk_widget_set_margin_start(box, 18);
    gtk_widget_set_margin_end(box, 18);

    GtkWidget* list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(list), GTK_SELECTION_NONE);
    gtk_widget_add_css_class(list, "boxed-list");

    GtkStringList* names = gtk_string_list_new(NULL);
    for(const auto& source : *self->sources) {
        const std::string label = source.browser_name + " \u2014 " + source.profile_name;
        gtk_string_list_append(names, label.c_str());
    }
    self->browser_row = ADW_COMBO_ROW(adw_combo_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(self->browser_row), _("Browser"));
    adw_combo_row_set_model(self->browser_row, G_LIST_MODEL(names));
    g_object_unref(names);
    // Show the selection as the row subtitle: it gets the whole row width, so two profiles
    // of one browser stay distinguishable.
    adw_combo_row_set_use_subtitle(self->browser_row, TRUE);
    gtk_list_box_append(GTK_LIST_BOX(list), GTK_WIDGET(self->browser_row));

    self->bookmarks_row = ADW_SWITCH_ROW(adw_switch_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(self->bookmarks_row), _("Bookmarks"));
    adw_switch_row_set_active(self->bookmarks_row, TRUE);
    gtk_list_box_append(GTK_LIST_BOX(list), GTK_WIDGET(self->bookmarks_row));

    self->history_row = ADW_SWITCH_ROW(adw_switch_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(self->history_row), _("History"));
    adw_action_row_set_subtitle(ADW_ACTION_ROW(self->history_row), _("Pages visited in the last 90 days"));
    adw_switch_row_set_active(self->history_row, TRUE);
    gtk_list_box_append(GTK_LIST_BOX(list), GTK_WIDGET(self->history_row));

    self->passwords_row = ADW_SWITCH_ROW(adw_switch_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(self->passwords_row), _("Passwords"));
    adw_action_row_set_subtitle(ADW_ACTION_ROW(self->passwords_row),
        _("Saved logins, added to Orion's passwords. Chromium-based browsers may ask to unlock your keyring."));
    adw_switch_row_set_active(self->passwords_row, FALSE);
    gtk_list_box_append(GTK_LIST_BOX(list), GTK_WIDGET(self->passwords_row));

    self->primary_password_row = ADW_PASSWORD_ENTRY_ROW(adw_password_entry_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(self->primary_password_row), _("Firefox Primary Password"));
    gtk_widget_set_visible(GTK_WIDGET(self->primary_password_row), FALSE);
    gtk_list_box_append(GTK_LIST_BOX(list), GTK_WIDGET(self->primary_password_row));

    if(self->sources->empty()) {
        GtkWidget* none = adw_status_page_new();
        adw_status_page_set_title(ADW_STATUS_PAGE(none), _("No Other Browsers Found"));
        adw_status_page_set_description(ADW_STATUS_PAGE(none),
            _("Orion looks for Firefox, Chrome, Chromium, Brave, Edge and Vivaldi profiles. "
              "Bookmarks exported as an HTML file can be imported from the Bookmarks menu."));
        gtk_box_append(GTK_BOX(box), none);
    } else {
        gtk_box_append(GTK_BOX(box), list);
    }

    GtkWidget* note = gtk_label_new(_("Bookmarks go into a new folder. Passwords can be imported from Firefox, Chrome, "
        "Chromium, Brave, Edge, Vivaldi and Opera; for other browsers, export them as a CSV file and use Import From CSV File."));
    gtk_label_set_wrap(GTK_LABEL(note), TRUE);
    gtk_label_set_xalign(GTK_LABEL(note), 0);
    gtk_widget_add_css_class(note, "dim-label");
    gtk_box_append(GTK_BOX(box), note);

    self->status_label = GTK_LABEL(gtk_label_new(""));
    gtk_label_set_wrap(self->status_label, TRUE);
    gtk_label_set_xalign(self->status_label, 0);
    gtk_box_append(GTK_BOX(box), GTK_WIDGET(self->status_label));

    self->import_button = GTK_BUTTON(gtk_button_new_with_label(_("Import")));
    gtk_widget_add_css_class(GTK_WIDGET(self->import_button), "suggested-action");
    gtk_widget_add_css_class(GTK_WIDGET(self->import_button), "pill");
    gtk_widget_set_halign(GTK_WIDGET(self->import_button), GTK_ALIGN_CENTER);
    g_signal_connect(self->import_button, "clicked", G_CALLBACK(on_import_clicked), self);
    gtk_box_append(GTK_BOX(box), GTK_WIDGET(self->import_button));

    g_signal_connect(self->bookmarks_row, "notify::active", G_CALLBACK(on_switch_changed), self);
    g_signal_connect(self->history_row, "notify::active", G_CALLBACK(on_switch_changed), self);
    g_signal_connect(self->passwords_row, "notify::active", G_CALLBACK(on_switch_changed), self);
    g_signal_connect(self->browser_row, "notify::selected", G_CALLBACK(on_browser_changed), self);
    on_browser_changed(nullptr, nullptr, self); // sets the tooltip and the passwords row

    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(toolbar), box);
    adw_dialog_set_child(ADW_DIALOG(self), toolbar);
}

static void
import_browser_data_dialog_finalize(GObject* object)
{
    ImportBrowserDataDialog* self = IMPORT_BROWSER_DATA_DIALOG(object);
    delete self->sources;
    G_OBJECT_CLASS(import_browser_data_dialog_parent_class)->finalize(object);
}

static void
import_browser_data_dialog_class_init(ImportBrowserDataDialogClass* klass)
{
    G_OBJECT_CLASS(klass)->finalize = import_browser_data_dialog_finalize;
}
