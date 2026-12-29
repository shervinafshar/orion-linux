#pragma once

#include <gtk/gtk.h>
#include <adwaita.h>
#include "app.h"

#include <string>
#include <vector>

#define SEARCH_COMPLETION_POPOVER_TYPE (search_completion_popover_get_type ())

G_DECLARE_FINAL_TYPE(SearchCompletionPopover, search_completion_popover, SEARCH_COMPLETION, POPOVER, GtkPopover)

struct SearchCompletionSuggestion {
    std::string title;
    std::string uri;
    // A web search suggestion from the search engine: shows a search icon and no address.
    bool is_search = false;
};

GtkPopover* search_completion_popover_new();

// Replaces the rows. No row is selected afterwards.
void search_completion_popover_set_suggestions(
    SearchCompletionPopover* self,
    const std::vector<SearchCompletionSuggestion>& suggestions);

guint search_completion_popover_get_n_suggestions(SearchCompletionPopover* self);

// Moves the selection by `delta` rows (-1 up, +1 down). Moving up from the
// first row clears the selection. Returns true when a row is selected.
bool search_completion_popover_move_selection(SearchCompletionPopover* self, int delta);

void search_completion_popover_clear_selection(SearchCompletionPopover* self);

// URI of the selected row, or empty when nothing is selected.
std::string search_completion_popover_get_selected_uri(SearchCompletionPopover* self);

// Emitted with the row's URI when the user clicks a row.
// Signal: "suggestion-activated" (const char* uri)
