#include "notes_view.h"

#include <glib/gi18n.h>
#include <string>
#include <vector>

#include <common/src/defer.h>
#include <common/src/log.h>
#include <core/core_api.h>

#include "global_core_api.h"
#include "util/ref_util.h"
#include "window/main_window/main_window.h"

#define SAVE_DELAY_MS 600

struct _NotesView
{
    AdwBin parent;

    GtkListBox* list;
    GtkTextView* text_view;
    GtkWidget* editor_box;
    GtkWidget* empty_label;
    GtkToggleButton* txt_button;
    GtkToggleButton* md_button;

    std::vector<orion::NoteDto>* notes; // same order as the list rows
    int selected;          // index into notes, -1 = none
    guint save_timeout;    // pending save, 0 = none
    bool loading;          // true while text is set from code
    int64_t profile_id;
};

G_DEFINE_TYPE(NotesView, notes_view, ADW_TYPE_BIN)

static void notes_view_reload(NotesView* self, int64_t select_id);

// First non-empty line, for the list and the export file name.
static std::string
note_title(const std::string& text)
{
    size_t start = text.find_first_not_of(" \t\r\n#");
    if (start == std::string::npos) return _("New Note");
    size_t end = text.find('\n', start);
    std::string line = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
    if (line.size() > 80) line = line.substr(0, 80) + "\u2026";
    return line;
}

static std::string
note_date(int64_t unix_time)
{
    GDateTime* dt = g_date_time_new_from_unix_local(unix_time);
    if (!dt) return "";
    gchar* s = g_date_time_format(dt, "%x %H:%M");
    std::string out = s ? s : "";
    g_free(s);
    g_date_time_unref(dt);
    return out;
}

static std::string
editor_text(NotesView* self)
{
    GtkTextBuffer* buffer = gtk_text_view_get_buffer(self->text_view);
    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(buffer, &start, &end);
    gchar* text = gtk_text_buffer_get_text(buffer, &start, &end, FALSE);
    std::string out = text ? text : "";
    g_free(text);
    return out;
}

static void
update_row(NotesView* self, int index)
{
    GtkListBoxRow* row = gtk_list_box_get_row_at_index(self->list, index);
    if (!row || index < 0 || index >= (int)self->notes->size()) return;
    const auto& note = (*self->notes)[index];
    AdwActionRow* action_row = ADW_ACTION_ROW(row);
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(action_row), note_title(note.text).c_str());
    adw_action_row_set_subtitle(action_row, note_date(note.updated_at).c_str());
}

// Save the selected note (text and format) now.
static void
do_save(NotesView* self)
{
    if (self->selected < 0 || self->selected >= (int)self->notes->size()) return;
    auto& note = (*self->notes)[self->selected];
    note.text = editor_text(self);
    note.updated_at = g_get_real_time() / G_USEC_PER_SEC;
    global_core_api->update_note(note.id, note.text, note.format, [](orion::Error err){ VERIFY_LOG(err); });
    update_row(self, self->selected);
}

// Save now if a save is pending.
static void
flush_save(NotesView* self)
{
    if (!self->save_timeout) return;
    g_source_remove(self->save_timeout);
    self->save_timeout = 0;
    do_save(self);
}

static gboolean
on_save_timeout(gpointer user_data)
{
    NotesView* self = NOTES_VIEW(user_data);
    self->save_timeout = 0;
    do_save(self);
    return G_SOURCE_REMOVE;
}

static void
on_buffer_changed(GtkTextBuffer* buffer, gpointer user_data)
{
    NotesView* self = NOTES_VIEW(user_data);
    if (self->loading || self->selected < 0) return;
    if (self->save_timeout) g_source_remove(self->save_timeout);
    self->save_timeout = g_timeout_add(SAVE_DELAY_MS, on_save_timeout, self);
}

static void
show_selected(NotesView* self)
{
    bool has = self->selected >= 0 && self->selected < (int)self->notes->size();
    gtk_widget_set_sensitive(self->editor_box, has);
    self->loading = true;
    GtkTextBuffer* buffer = gtk_text_view_get_buffer(self->text_view);
    gtk_text_buffer_set_text(buffer, has ? (*self->notes)[self->selected].text.c_str() : "", -1);
    bool md = has && (*self->notes)[self->selected].format == "md";
    gtk_toggle_button_set_active(self->md_button, md);
    gtk_toggle_button_set_active(self->txt_button, !md);
    self->loading = false;
    if (has) gtk_widget_grab_focus(GTK_WIDGET(self->text_view));
}

static void
on_row_selected(GtkListBox* list, GtkListBoxRow* row, gpointer user_data)
{
    NotesView* self = NOTES_VIEW(user_data);
    if (self->loading) return;
    flush_save(self);
    self->selected = row ? gtk_list_box_row_get_index(row) : -1;
    show_selected(self);
}

static void
on_format_toggled(GtkToggleButton* button, gpointer user_data)
{
    NotesView* self = NOTES_VIEW(user_data);
    if (self->loading || !gtk_toggle_button_get_active(button)) return;
    if (self->selected < 0) return;
    auto& note = (*self->notes)[self->selected];
    note.format = button == self->md_button ? "md" : "txt";
    // Save the format right away (with the current text).
    if (self->save_timeout) { g_source_remove(self->save_timeout); self->save_timeout = 0; }
    do_save(self);
}

static void
on_new_clicked(GtkButton* button, gpointer user_data)
{
    NotesView* self = NOTES_VIEW(user_data);
    flush_save(self);
    orion::gtk::WeakRefWrapper weak(self);
    global_core_api->create_note(orion::ProfileId(self->profile_id), [weak](orion::CreateNoteReply reply){
        VERIFY_LOG(reply.err);
        auto strong = weak.lock();
        if (!strong) return;
        notes_view_reload(NOTES_VIEW(strong.get()), reply.note.id);
    });
}

static void
on_export_finished(GObject* source, GAsyncResult* result, gpointer user_data)
{
    std::unique_ptr<std::string> text(static_cast<std::string*>(user_data));
    GFile* file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), result, NULL);
    if (!file) return;
    defer([file]{ g_object_unref(file); });
    GError* err = NULL;
    if (!g_file_replace_contents(file, text->data(), text->size(), NULL, FALSE, G_FILE_CREATE_NONE, NULL, NULL, &err)) {
        orion::log_error("notes: export failed: %s", err->message);
        g_error_free(err);
    }
}

static void
on_export_clicked(GtkButton* button, gpointer user_data)
{
    NotesView* self = NOTES_VIEW(user_data);
    if (self->selected < 0) return;
    flush_save(self);
    const auto& note = (*self->notes)[self->selected];
    std::string name = note_title(note.text);
    for (char& c : name) if (c == '/' || c == '\\') c = '-';
    name += note.format == "md" ? ".md" : ".txt";

    GtkFileDialog* dialog = gtk_file_dialog_new();
    defer([dialog]{ g_object_unref(dialog); });
    gtk_file_dialog_set_title(dialog, _("Export Note"));
    gtk_file_dialog_set_initial_name(dialog, name.c_str());
    GtkWindow* parent = GTK_WINDOW(gtk_widget_get_root(GTK_WIDGET(self)));
    gtk_file_dialog_save(dialog, parent, NULL, on_export_finished, new std::string(note.text));
}

static void
on_delete_response(AdwAlertDialog* alert, const char* response, gpointer user_data)
{
    orion::gtk::WeakRefWrapper* weak = static_cast<orion::gtk::WeakRefWrapper*>(user_data);
    defer([weak]{ delete weak; });
    if (g_strcmp0(response, "delete") != 0) return;
    auto strong = weak->lock();
    if (!strong) return;
    NotesView* self = NOTES_VIEW(strong.get());
    if (self->selected < 0) return;
    if (self->save_timeout) { g_source_remove(self->save_timeout); self->save_timeout = 0; }
    int64_t id = (*self->notes)[self->selected].id;
    orion::gtk::WeakRefWrapper w(self);
    global_core_api->delete_note(id, [w](orion::Error err){
        VERIFY_LOG(err);
        auto strong = w.lock();
        if (!strong) return;
        notes_view_reload(NOTES_VIEW(strong.get()), 0);
    });
}

static void
on_delete_clicked(GtkButton* button, gpointer user_data)
{
    NotesView* self = NOTES_VIEW(user_data);
    if (self->selected < 0) return;
    AdwDialog* alert = adw_alert_dialog_new(_("Delete Note?"), _("This cannot be undone."));
    adw_alert_dialog_add_responses(ADW_ALERT_DIALOG(alert), "cancel", _("Cancel"), "delete", _("Delete"), NULL);
    adw_alert_dialog_set_response_appearance(ADW_ALERT_DIALOG(alert), "delete", ADW_RESPONSE_DESTRUCTIVE);
    adw_alert_dialog_set_default_response(ADW_ALERT_DIALOG(alert), "cancel");
    g_signal_connect(alert, "response", G_CALLBACK(on_delete_response), new orion::gtk::WeakRefWrapper(self));
    adw_dialog_present(alert, GTK_WIDGET(self));
}

// Load the notes and select `select_id` (0 = the first one).
static void
notes_view_reload(NotesView* self, int64_t select_id)
{
    if (!self->profile_id) return;
    orion::gtk::WeakRefWrapper weak(self);
    global_core_api->get_notes(orion::ProfileId(self->profile_id), [weak, select_id](orion::GetNotesReply reply){
        VERIFY_LOG(reply.err);
        auto strong = weak.lock();
        if (!strong) return;
        NotesView* self = NOTES_VIEW(strong.get());

        self->loading = true;
        gtk_list_box_remove_all(self->list);
        *self->notes = reply.notes;
        int select = self->notes->empty() ? -1 : 0;
        for (size_t i = 0; i < self->notes->size(); ++i) {
            const auto& note = (*self->notes)[i];
            GtkWidget* row = adw_action_row_new();
            adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), note_title(note.text).c_str());
            adw_preferences_row_set_use_markup(ADW_PREFERENCES_ROW(row), FALSE);
            adw_action_row_set_subtitle(ADW_ACTION_ROW(row), note_date(note.updated_at).c_str());
            adw_action_row_set_title_lines(ADW_ACTION_ROW(row), 1);
            gtk_list_box_append(self->list, row);
            if (note.id == select_id) select = (int)i;
        }
        gtk_widget_set_visible(self->empty_label, self->notes->empty());
        self->loading = false;

        self->selected = select;
        if (select >= 0) {
            self->loading = true;
            gtk_list_box_select_row(self->list, gtk_list_box_get_row_at_index(self->list, select));
            self->loading = false;
        }
        show_selected(self);
    });
}

static void
on_map(GtkWidget* widget, gpointer)
{
    NotesView* self = NOTES_VIEW(widget);
    GtkRoot* root = gtk_widget_get_root(widget);
    if (!root || !MAIN_IS_WINDOW(root)) return;
    int64_t profile_id = main_window_get_current_profile_id(MAIN_WINDOW(root)).value;
    if (profile_id == self->profile_id) return;
    self->profile_id = profile_id;
    notes_view_reload(self, 0);
}

static void
on_unmap(GtkWidget* widget, gpointer)
{
    flush_save(NOTES_VIEW(widget));
}

static void
notes_view_dispose(GObject* object)
{
    NotesView* self = NOTES_VIEW(object);
    flush_save(self);
    G_OBJECT_CLASS(notes_view_parent_class)->dispose(object);
}

static void
notes_view_finalize(GObject* object)
{
    NotesView* self = NOTES_VIEW(object);
    delete self->notes;
    G_OBJECT_CLASS(notes_view_parent_class)->finalize(object);
}

static GtkWidget*
icon_button(const char* icon, const char* tooltip, GCallback cb, NotesView* self)
{
    GtkWidget* button = gtk_button_new_from_icon_name(icon);
    gtk_widget_add_css_class(button, "flat");
    gtk_widget_set_tooltip_text(button, tooltip);
    g_signal_connect(button, "clicked", cb, self);
    return button;
}

static void
notes_view_init(NotesView* self)
{
    self->notes = new std::vector<orion::NoteDto>();
    self->selected = -1;

    GtkWidget* paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_paned_set_position(GTK_PANED(paned), 280);
    gtk_paned_set_shrink_start_child(GTK_PANED(paned), FALSE);

    // Left: list of notes
    GtkWidget* side = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget* side_header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_margin_start(side_header, 12);
    gtk_widget_set_margin_end(side_header, 6);
    gtk_widget_set_margin_top(side_header, 6);
    gtk_widget_set_margin_bottom(side_header, 6);
    GtkWidget* title = gtk_label_new(_("Notes"));
    gtk_widget_add_css_class(title, "heading");
    gtk_widget_set_hexpand(title, TRUE);
    gtk_label_set_xalign(GTK_LABEL(title), 0);
    gtk_box_append(GTK_BOX(side_header), title);
    gtk_box_append(GTK_BOX(side_header), icon_button("list-add-symbolic", _("New Note"), G_CALLBACK(on_new_clicked), self));
    gtk_box_append(GTK_BOX(side), side_header);

    self->empty_label = gtk_label_new(_("No notes yet. Click + to add one."));
    gtk_widget_add_css_class(self->empty_label, "dim-label");
    gtk_widget_set_margin_top(self->empty_label, 24);
    gtk_label_set_wrap(GTK_LABEL(self->empty_label), TRUE);
    gtk_box_append(GTK_BOX(side), self->empty_label);

    self->list = GTK_LIST_BOX(gtk_list_box_new());
    gtk_widget_add_css_class(GTK_WIDGET(self->list), "navigation-sidebar");
    gtk_list_box_set_selection_mode(self->list, GTK_SELECTION_BROWSE);
    g_signal_connect(self->list, "row-selected", G_CALLBACK(on_row_selected), self);
    GtkWidget* list_scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(list_scroll, TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(list_scroll), GTK_WIDGET(self->list));
    gtk_box_append(GTK_BOX(side), list_scroll);
    gtk_paned_set_start_child(GTK_PANED(paned), side);

    // Right: editor and its bar
    self->editor_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    self->text_view = GTK_TEXT_VIEW(gtk_text_view_new());
    gtk_text_view_set_wrap_mode(self->text_view, GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin(self->text_view, 16);
    gtk_text_view_set_right_margin(self->text_view, 16);
    gtk_text_view_set_top_margin(self->text_view, 12);
    gtk_text_view_set_bottom_margin(self->text_view, 12);
    g_signal_connect(gtk_text_view_get_buffer(self->text_view), "changed", G_CALLBACK(on_buffer_changed), self);
    GtkWidget* text_scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(text_scroll, TRUE);
    gtk_widget_set_hexpand(text_scroll, TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(text_scroll), GTK_WIDGET(self->text_view));
    gtk_box_append(GTK_BOX(self->editor_box), text_scroll);

    GtkWidget* bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_margin_start(bar, 6);
    gtk_widget_set_margin_end(bar, 6);
    gtk_widget_set_margin_top(bar, 6);
    gtk_widget_set_margin_bottom(bar, 6);
    GtkWidget* format = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(format, "linked");
    self->txt_button = GTK_TOGGLE_BUTTON(gtk_toggle_button_new_with_label("TXT"));
    self->md_button = GTK_TOGGLE_BUTTON(gtk_toggle_button_new_with_label("MD"));
    gtk_toggle_button_set_group(self->md_button, self->txt_button);
    gtk_widget_set_tooltip_text(GTK_WIDGET(self->txt_button), _("Plain text"));
    gtk_widget_set_tooltip_text(GTK_WIDGET(self->md_button), _("Markdown (used when exporting)"));
    g_signal_connect(self->txt_button, "toggled", G_CALLBACK(on_format_toggled), self);
    g_signal_connect(self->md_button, "toggled", G_CALLBACK(on_format_toggled), self);
    gtk_box_append(GTK_BOX(format), GTK_WIDGET(self->txt_button));
    gtk_box_append(GTK_BOX(format), GTK_WIDGET(self->md_button));
    gtk_box_append(GTK_BOX(bar), format);
    GtkWidget* spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(spacer, TRUE);
    gtk_box_append(GTK_BOX(bar), spacer);
    gtk_box_append(GTK_BOX(bar), icon_button("document-save-symbolic", _("Export Note"), G_CALLBACK(on_export_clicked), self));
    gtk_box_append(GTK_BOX(bar), icon_button("user-trash-symbolic", _("Delete Note"), G_CALLBACK(on_delete_clicked), self));
    gtk_box_append(GTK_BOX(self->editor_box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    gtk_box_append(GTK_BOX(self->editor_box), bar);
    gtk_widget_set_sensitive(self->editor_box, FALSE);
    gtk_paned_set_end_child(GTK_PANED(paned), self->editor_box);

    adw_bin_set_child(ADW_BIN(self), paned);
    g_signal_connect(self, "map", G_CALLBACK(on_map), NULL);
    g_signal_connect(self, "unmap", G_CALLBACK(on_unmap), NULL);
}

static void
notes_view_class_init(NotesViewClass* klass)
{
    G_OBJECT_CLASS(klass)->dispose = notes_view_dispose;
    G_OBJECT_CLASS(klass)->finalize = notes_view_finalize;
}

NotesView*
notes_view_new()
{
    return NOTES_VIEW(g_object_new(NOTES_VIEW_TYPE, NULL));
}
