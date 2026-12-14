#pragma once

#include <adwaita.h>

G_BEGIN_DECLS

#define MANAGE_CONTAINERS_DIALOG_TYPE (manage_containers_dialog_get_type())
G_DECLARE_FINAL_TYPE(ManageContainersDialog, manage_containers_dialog, MANAGE_CONTAINERS, DIALOG, AdwDialog)

// Add, rename, recolor and delete the containers of the window's profile.
AdwDialog* manage_containers_dialog_new();

G_END_DECLS
