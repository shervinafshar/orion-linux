#include "container_util.h"

#include <glib/gi18n.h>
#include <common/src/defer.h>
#include <core/core_api.h>

#include "global_core_api.h"
#include "util/menu_util.h"
#include "util/ref_util.h"
#include "util/settings_util.h"
#include <core/settings.h>
#include <map>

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

//-------------------------------------------------------------------------
// Site rules
//-------------------------------------------------------------------------

namespace {

struct RulesCache {
    bool loaded = false;
    bool loading = false;
    std::map<std::string, int64_t> rules;      // site -> container id
    std::vector<std::function<void()>> waiting; // callers waiting for the load
};

// UI thread only, like every caller of these functions.
std::map<int64_t, RulesCache>&
rules_cache()
{
    static std::map<int64_t, RulesCache> cache;
    return cache;
}

const std::string&
rule_key_name()
{
    static const std::string name = orion::settings::website::specific::container_id.key_name();
    return name;
}

// Keep the cache in step with setting changes made anywhere.
void
ensure_change_observer()
{
    static bool added = false;
    if (added) return;
    added = true;
    global_core_api->single_setting_change().add_observer([](const orion::SingleSettingAnyChange& change){
        if (change.key_name != rule_key_name()) return;
        auto it = rules_cache().find(change.profile_id.value);
        if (it == rules_cache().end() || !it->second.loaded) return;
        std::string site, key_name;
        if (!orion::parse_website_specific_setting_key(change.key, &site, &key_name)) return;
        int64_t value = -1;
        if (change.new_value.empty() || orion::settings::unmarshal_value(change.new_value, &value)) value = -1;
        if (value < 0) it->second.rules.erase(site);
        else it->second.rules[site] = value;
    });
}

bool
is_ip_address(const std::string& host)
{
    return !host.empty() && (host.find_first_not_of("0123456789.") == std::string::npos || host.front() == '[');
}

} // namespace

void
with_rules(orion::ProfileId profile_id, std::function<void()> fn)
{
    ensure_change_observer();
    RulesCache& cache = rules_cache()[profile_id.value];
    if (cache.loaded) {
        fn();
        return;
    }
    cache.waiting.push_back(std::move(fn));
    if (cache.loading) return;
    cache.loading = true;

    orion::GetAllValuesForWebsiteSettingQuery query{
        .profile_id = profile_id,
        .key_name = rule_key_name(),
    };
    global_core_api->get_all_values_for_website_setting(query, [profile_id](orion::GetAllValuesForWebsiteSettingReply reply){
        VERIFY_LOG(reply.err);
        RulesCache& cache = rules_cache()[profile_id.value];
        cache.rules.clear();
        for (const orion::RawSettingDto& setting : reply.settings) {
            std::string site, key_name;
            if (!orion::parse_website_specific_setting_key(setting.key, &site, &key_name)) continue;
            if (key_name != rule_key_name()) continue;
            int64_t value = -1;
            if (orion::settings::unmarshal_value(setting.value, &value)) continue;
            if (value >= 0) cache.rules[site] = value;
        }
        cache.loaded = true;
        cache.loading = false;
        auto waiting = std::move(cache.waiting);
        cache.waiting.clear();
        for (auto& fn : waiting) fn();
    });
}

int64_t
rule_for_authority(orion::ProfileId profile_id, const std::string& authority)
{
    auto it = rules_cache().find(profile_id.value);
    if (it == rules_cache().end() || !it->second.loaded || authority.empty()) return -1;
    const auto& rules = it->second.rules;

    // Exact site first (this also covers host:port), then each parent domain:
    // a.b.example.com -> b.example.com -> example.com. The first hit is the
    // most specific rule.
    if (auto r = rules.find(authority); r != rules.end()) return r->second;
    std::string host = authority.substr(0, authority.find(':'));
    if (host != authority) {
        if (auto r = rules.find(host); r != rules.end()) return r->second;
    }
    if (is_ip_address(host)) return -1;
    size_t dot = host.find('.');
    while (dot != std::string::npos) {
        std::string parent = host.substr(dot + 1);
        if (parent.find('.') == std::string::npos) break; // stop before the top-level domain
        if (auto r = rules.find(parent); r != rules.end()) return r->second;
        dot = host.find('.', dot + 1);
    }
    return -1;
}

std::vector<std::pair<std::string, int64_t>>
rules(orion::ProfileId profile_id)
{
    std::vector<std::pair<std::string, int64_t>> out;
    auto it = rules_cache().find(profile_id.value);
    if (it == rules_cache().end()) return out;
    for (const auto& [site, id] : it->second.rules) out.emplace_back(site, id);
    return out;
}

void
set_rule(orion::ProfileId profile_id, const std::string& site, int64_t container_id)
{
    if (site.empty()) return;
    // Update the cache now so the next page load sees it.
    auto it = rules_cache().find(profile_id.value);
    if (it != rules_cache().end() && it->second.loaded) {
        if (container_id < 0) it->second.rules.erase(site);
        else it->second.rules[site] = container_id;
    }
    if (container_id < 0) {
        orion::DeleteSettingForWebsiteQuery query{
            .profile_id = profile_id,
            .website = site,
            .key_name = rule_key_name(),
        };
        global_core_api->delete_setting_for_website(query, [](orion::Error err){ VERIFY_LOG(err); });
    } else {
        global_core_api->set_setting(profile_id, WEBSITE_SETTING(container_id, site), container_id,
            [](orion::SetSettingReply<int64_t> reply){ VERIFY_LOG(reply.err); });
    }
}

} // namespace orion::containers
