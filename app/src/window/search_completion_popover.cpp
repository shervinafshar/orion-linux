#include <gtk/gtk.h>

#include "search_completion_popover.h"

#include <common/src/log.h>

#include "app.h"

struct _SearchCompletionPopover
{
    GtkPopover parent;

    GtkListBox* listbox;
    std::vector<std::string>* uris;
};

G_DEFINE_TYPE(SearchCompletionPopover, search_completion_popover, GTK_TYPE_POPOVER)

enum {
    SIGNAL_SUGGESTION_ACTIVATED,
    N_SIGNALS,
};
static guint signals[N_SIGNALS];

GtkPopover*
search_completion_popover_new()
{
    return GTK_POPOVER(g_object_new(SEARCH_COMPLETION_POPOVER_TYPE, NULL));
}

static GtkWidget*
create_row(const SearchCompletionSuggestion& suggestion)
{
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_start(box, 6);
    gtk_widget_set_margin_end(box, 6);
    gtk_widget_set_margin_top(box, 4);
    gtk_widget_set_margin_bottom(box, 4);

    GtkWidget* image = gtk_image_new_from_icon_name(
        suggestion.is_search ? "system-search-symbolic" : "document-open-recent-symbolic");
    gtk_box_append(GTK_BOX(box), image);

    const std::string& title = suggestion.title.empty() ? suggestion.uri : suggestion.title;
    GtkWidget* title_label = gtk_label_new(title.c_str());
    gtk_label_set_ellipsize(GTK_LABEL(title_label), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(title_label), 50);
    gtk_label_set_xalign(GTK_LABEL(title_label), 0.0f);
    gtk_widget_add_css_class(title_label, "bold-text");
    gtk_box_append(GTK_BOX(box), title_label);

    if (!suggestion.title.empty() && !suggestion.is_search) {
        std::string address = "— " + suggestion.uri;
        GtkWidget* uri_label = gtk_label_new(address.c_str());
        gtk_label_set_ellipsize(GTK_LABEL(uri_label), PANGO_ELLIPSIZE_END);
        gtk_label_set_max_width_chars(GTK_LABEL(uri_label), 50);
        gtk_label_set_xalign(GTK_LABEL(uri_label), 0.0f);
        gtk_widget_add_css_class(uri_label, "dimmed-text");
        gtk_box_append(GTK_BOX(box), uri_label);
    }

    GtkWidget* row = gtk_list_box_row_new();
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    gtk_widget_set_focusable(row, FALSE);
    return row;
}

void
search_completion_popover_set_suggestions(
    SearchCompletionPopover* self,
    const std::vector<SearchCompletionSuggestion>& suggestions)
{
    gtk_list_box_remove_all(self->listbox);
    self->uris->clear();
    for (const auto& suggestion : suggestions) {
        gtk_list_box_append(self->listbox, create_row(suggestion));
        self->uris->push_back(suggestion.uri);
    }
    gtk_list_box_unselect_all(self->listbox);
}

guint
search_completion_popover_get_n_suggestions(SearchCompletionPopover* self)
{
    return static_cast<guint>(self->uris->size());
}

bool
search_completion_popover_move_selection(SearchCompletionPopover* self, int delta)
{
    int n = static_cast<int>(self->uris->size());
    if (n == 0) return false;

    GtkListBoxRow* selected = gtk_list_box_get_selected_row(self->listbox);
    int index = selected ? gtk_list_box_row_get_index(selected) : -1;
    int next = index + delta;

    if (next < 0) {
        gtk_list_box_unselect_all(self->listbox);
        return false;
    }
    if (next >= n) next = n - 1;

    GtkListBoxRow* row = gtk_list_box_get_row_at_index(self->listbox, next);
    gtk_list_box_select_row(self->listbox, row);
    return true;
}

void
search_completion_popover_clear_selection(SearchCompletionPopover* self)
{
    gtk_list_box_unselect_all(self->listbox);
}

std::string
search_completion_popover_get_selected_uri(SearchCompletionPopover* self)
{
    GtkListBoxRow* selected = gtk_list_box_get_selected_row(self->listbox);
    if (!selected) return {};
    int index = gtk_list_box_row_get_index(selected);
    if (index < 0 || index >= static_cast<int>(self->uris->size())) return {};
    return (*self->uris)[index];
}

static void
on_row_activated(GtkListBox* listbox, GtkListBoxRow* row, SearchCompletionPopover* self)
{
    int index = gtk_list_box_row_get_index(row);
    if (index < 0 || index >= static_cast<int>(self->uris->size())) return;
    std::string uri = (*self->uris)[index];
    g_signal_emit(self, signals[SIGNAL_SUGGESTION_ACTIVATED], 0, uri.c_str());
}

static void
search_completion_popover_init(SearchCompletionPopover* self)
{
    self->uris = new std::vector<std::string>();
    gtk_widget_init_template(GTK_WIDGET(self));
    g_signal_connect(self->listbox, "row-activated", G_CALLBACK(on_row_activated), self);
}

static void
search_completion_popover_finalize(GObject* object)
{
    SearchCompletionPopover* self = SEARCH_COMPLETION_POPOVER(object);
    delete self->uris;
    self->uris = nullptr;
    G_OBJECT_CLASS(search_completion_popover_parent_class)->finalize(object);
}

static void
search_completion_popover_class_init(SearchCompletionPopoverClass* klass)
{
    GObjectClass* object_class = G_OBJECT_CLASS(klass);
    object_class->finalize = search_completion_popover_finalize;

    GtkWidgetClass* widget_class = GTK_WIDGET_CLASS(klass);
    gtk_widget_class_set_template_from_resource(widget_class, GRESOURCE_PREFIX "/src/window/search_completion_popover.ui");
    gtk_widget_class_bind_template_child(widget_class, SearchCompletionPopover, listbox);

    signals[SIGNAL_SUGGESTION_ACTIVATED] = g_signal_new(
        "suggestion-activated",
        G_TYPE_FROM_CLASS(klass),
        G_SIGNAL_RUN_LAST,
        0, NULL, NULL, NULL,
        G_TYPE_NONE, 1, G_TYPE_STRING);
}
