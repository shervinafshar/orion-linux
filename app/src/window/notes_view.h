#pragma once

#include <adwaita.h>

G_BEGIN_DECLS

#define NOTES_VIEW_TYPE (notes_view_get_type())
G_DECLARE_FINAL_TYPE(NotesView, notes_view, NOTES, VIEW, AdwBin)

// The Notes page shown in a tab for orion://notes/: a list of the profile's
// notes and an editor. Changes are saved as you type.
NotesView* notes_view_new();

G_END_DECLS
