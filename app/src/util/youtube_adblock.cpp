#include "youtube_adblock.h"

#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT

#include <string>

#include <common/src/log.h>
#include <core/core_api.h>
#include <core/settings.h>

#include "global_core_api.h"
#include "util/ref_util.h"
#include "window/main_window/main_window.h"

namespace orion::youtube_adblock {

namespace {

constexpr const char* DATA_KEY = "orion-youtube-adblock";

WebKitUserScript*
script()
{
    static WebKitUserScript* script = nullptr;
    if (script) return script;
    GError* err = nullptr;
    GBytes* bytes = g_resources_lookup_data(GRESOURCE_PREFIX "/scripts/youtube_adblock.js",
        G_RESOURCE_LOOKUP_FLAGS_NONE, &err);
    if (err) {
        orion::log_error("youtube_adblock: %s", err->message);
        g_error_free(err);
        return nullptr;
    }
    gsize len = 0;
    const char* data = static_cast<const char*>(g_bytes_get_data(bytes, &len));
    std::string source(data, len);
    g_bytes_unref(bytes);
    static const char* allow_list[] = {
        "https://www.youtube.com/*",
        "https://m.youtube.com/*",
        "https://music.youtube.com/*",
        "https://www.youtube-nocookie.com/*",
        nullptr,
    };
    // Page world: the script must wrap the page's own JSON.parse and fetch.
    // All frames: embedded players are iframes.
    script = webkit_user_script_new(source.c_str(), WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
        WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, allow_list, nullptr);
    return script;
}

struct State {
    orion::gtk::WeakRefWrapper view;
    int64_t profile_id = 0;
    bool added = false;
    bool watching = false;
    orion::ObserverId observer{};

    ~State()
    {
        if (observer.value) global_core_api->single_setting_change().remove_observer(observer);
    }
};

State*
state_of(const orion::gtk::WeakRefWrapper& owner)
{
    auto strong = owner.lock();
    return strong ? static_cast<State*>(g_object_get_data(G_OBJECT(strong.get()), DATA_KEY)) : nullptr;
}

void
set_enabled(State* state, bool enabled)
{
    if (enabled == state->added) return;
    auto view_strong = state->view.lock();
    WebKitUserScript* s = script();
    if (!view_strong || !s) return;
    WebKitUserContentManager* mgr = webkit_web_view_get_user_content_manager(WEBKIT_WEB_VIEW(view_strong.get()));
    if (enabled) webkit_user_content_manager_add_script(mgr, s);
    else webkit_user_content_manager_remove_script(mgr, s);
    state->added = enabled;
}

void
on_owner_map(GtkWidget* owner, gpointer)
{
    State* state = static_cast<State*>(g_object_get_data(G_OBJECT(owner), DATA_KEY));
    if (!state || state->watching) return;
    GtkRoot* root = gtk_widget_get_root(owner);
    if (!root || !MAIN_IS_WINDOW(root)) return;
    state->watching = true;

    orion::ProfileId profile_id = main_window_get_current_profile_id(MAIN_WINDOW(root));
    state->profile_id = profile_id.value;
    orion::gtk::WeakRefWrapper owner_weak(owner);
    global_core_api->get_setting(profile_id, orion::settings::privacy::block_youtube_ads,
        [owner_weak](orion::GetSettingReply<bool> reply) {
            VERIFY_LOG(reply.err);
            if (State* s = state_of(owner_weak)) set_enabled(s, reply.value);
        });
    state->observer = global_core_api->add_single_setting_change_observer(
        orion::settings::privacy::block_youtube_ads,
        [owner_weak](const orion::SingleSettingChange<bool>& change) {
            State* s = state_of(owner_weak);
            if (s && change.profile_id.value == s->profile_id) set_enabled(s, change.new_value);
        });
}

} // namespace

void
attach(WebKitWebView* view, GtkWidget* owner)
{
    if (!view || !owner || g_object_get_data(G_OBJECT(owner), DATA_KEY)) return;
    auto* state = new State();
    state->view = orion::gtk::WeakRefWrapper(view);
    g_object_set_data_full(G_OBJECT(owner), DATA_KEY, state, [](gpointer data){ delete static_cast<State*>(data); });
    // On by default; the profile's setting is applied once owner is in a window.
    set_enabled(state, orion::settings::privacy::block_youtube_ads.default_value());
    g_signal_connect(owner, "map", G_CALLBACK(on_owner_map), nullptr);
    if (gtk_widget_get_mapped(owner)) on_owner_map(owner, nullptr);
}

} // namespace orion::youtube_adblock

#endif
