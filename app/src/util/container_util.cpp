#include "container_util.h"

#include <glib/gi18n.h>
#include <common/src/defer.h>
#include <core/core_api.h>

#include "global_core_api.h"
#include "util/menu_util.h"
#include "util/ref_util.h"

namespace orion::containers {

namespace {

constexpr const char* colors[] = {
    "blue", "turquoise", "green", "yellow", "orange", "red", "pink", "purple", "gray", nullptr,
};

} // namespace

const char* const*
color_names()
{
    return colors;
}

std::string
css_class_for_color(const std::string& color)
{
    for (const char* const* c = colors; *c; ++c) {
        if (color == *c) return std::string("container-") + *c;
    }
    return "container-gray";
}

void
append_items(GMenu* menu, const std::vector<orion::ContainerDto>& containers, const char* action,
    int64_t tab_id, int64_t exclude_container_id)
{
    auto append = [&](const char* label, int64_t container_id) {
        GMenuItem* item = g_menu_item_new(label, NULL);
        defer([item]{ g_object_unref(item); });
        GVariant* target = tab_id < 0
            ? g_variant_new_int64(container_id)
            : g_variant_new("(xx)", tab_id, container_id);
        g_menu_item_set_action_and_target_value(item, action, target);
        g_menu_append_item(menu, item);
    };

    if (exclude_container_id > 0) {
        append(_("No Container"), 0);
    }
    for (const auto& c : containers) {
        if (c.id == exclude_container_id) continue;
        append(c.name.c_str(), c.id);
    }
}

static void
fill_menu_impl(GMenu* menu, orion::ProfileId profile_id, const char* action, int64_t tab_id,
    int64_t exclude_container_id)
{
    orion::gtk::WeakRefWrapper menu_weak(menu);
    std::string action_name = action;
    global_core_api->get_containers(profile_id,
        [menu_weak, action_name, tab_id, exclude_container_id](orion::GetContainersReply reply) {
            VERIFY_LOG(reply.err);
            auto menu_strong = menu_weak.lock();
            if (!menu_strong) return;
            append_items(G_MENU(menu_strong.get()), reply.containers, action_name.c_str(), tab_id, exclude_container_id);
        });
}

void
fill_menu(GMenu* menu, orion::ProfileId profile_id, const char* action, int64_t exclude_container_id)
{
    fill_menu_impl(menu, profile_id, action, -1, exclude_container_id);
}

void
fill_menu_with_tab_target(GMenu* menu, orion::ProfileId profile_id, const char* action, int64_t tab_id,
    int64_t current_container_id)
{
    fill_menu_impl(menu, profile_id, action, tab_id, current_container_id);
}

} // namespace orion::containers
