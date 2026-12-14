#pragma once

#include <gtk/gtk.h>
#include <string>
#include <vector>
#include <core/dto/profile_dto.h>
#include <core/dto/container_dto.h>

namespace orion::containers {

// Fill `menu` with one item per container of the profile. Each item runs
// `action` (an int64 action) with the container id as target. When
// `exclude_container_id` is not negative, that container is left out, and
// "No Container" (id 0) is added for any other container. The menu is
// filled asynchronously; it is safe to show it right away.
void fill_menu(GMenu* menu, orion::ProfileId profile_id, const char* action,
    int64_t exclude_container_id = -1);

// Same, for an action that takes (xx): tab id, container id. Leaves out the
// tab's current container and adds "No Container" when it is in one.
void fill_menu_with_tab_target(GMenu* menu, orion::ProfileId profile_id, const char* action, int64_t tab_id,
    int64_t current_container_id);

// Synchronous form: append the given containers now. tab_id < 0 makes the
// target the container id (x); otherwise (xx): tab id, container id.
// Prefer this when the menu is about to be shown: a GtkPopoverMenu does not
// grow a submenu page for rows added after it is shown.
void append_items(GMenu* menu, const std::vector<orion::ContainerDto>& containers, const char* action,
    int64_t tab_id = -1, int64_t exclude_container_id = -1);

// CSS class for a container color name, for example "container-blue".
// Unknown names map to "container-gray".
std::string css_class_for_color(const std::string& color);

// The colors offered in the container editor, in order.
const char* const* color_names();

} // namespace orion::containers
