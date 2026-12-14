#include "website_color.h"

#include <format>
#include <string>

#include <common/src/log.h>
#include <core/core_api.h>
#include <core/settings.h>

#include "global_core_api.h"
#include "util/ref_util.h"
#include "window/orion_webview_tabview_widgets/orion_webview_tab_content.h"

#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
#include <webkit/webkit.h>
#endif

namespace orion::website_color {

namespace {

#define CHECK_INTERVAL_MS 500

struct State {
    orion::gtk::WeakRefWrapper win;
    int64_t profile_id = 0;
    bool enabled = false;      // the setting
    bool layout_ok = false;    // compact or vertical tabs
    std::string css_class;     // unique per window
    std::string applied;       // CSS color now shown, "" = none
    GtkCssProvider* provider = nullptr;
    orion::ObserverId enabled_observer{};
    orion::ObserverId layout_observer{};

    ~State()
    {
        if (provider) {
            gtk_style_context_remove_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(provider));
            g_object_unref(provider);
        }
        if (enabled_observer.value) global_core_api->single_setting_change().remove_observer(enabled_observer);
        if (layout_observer.value) global_core_api->single_setting_change().remove_observer(layout_observer);
    }
};

bool
layout_shows_color(orion::settings::TabLayout layout)
{
    return layout == orion::settings::TabLayout::compact || layout == orion::settings::TabLayout::vertical;
}

void
apply(State* state, const std::string& color, bool light)
{
    if (color == state->applied) return;
    state->applied = color;
    if (color.empty()) {
        gtk_css_provider_load_from_string(state->provider, "");
        return;
    }
    // Text and icons in black or white, whichever reads on the color.
    const char* fg = light ? "rgba(0,0,0,0.85)" : "rgba(255,255,255,0.92)";
    std::string css = std::format(
        "#main-window.{0} #header-bar-box {{ background-color: {1}; color: {2};"
        " --orion-text-primary: {2}; --orion-text-secondary: {2}; --orion-text-tertiary: {2}; }}\n"
        "#main-window.{0} #header-bar-box .toolbar-button {{ color: {2}; }}\n",
        state->css_class, color, fg);
    gtk_css_provider_load_from_string(state->provider, css.c_str());
}

gboolean
check(gpointer user_data)
{
    auto* win_weak = static_cast<orion::gtk::WeakRefWrapper*>(user_data);
    auto win_strong = win_weak->lock();
    if (!win_strong) return G_SOURCE_REMOVE;
    MainWindow* win = MAIN_WINDOW(win_strong.get());
    State* state = static_cast<State*>(g_object_get_data(G_OBJECT(win), "orion-website-color"));
    if (!state) return G_SOURCE_REMOVE;

    std::string color;
    bool light = true;
#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
    if (state->enabled && state->layout_ok && main_window_get_private_mode(win) == orion::PrivateMode::no) {
        OrionWebviewTabContent* content = main_window_get_current_tab_content(win);
        WebKitWebView* view = content ? orion_webview_tab_content_get_webview(content) : nullptr;
        GdkRGBA rgba{};
        if (view && webkit_web_view_get_theme_color(view, &rgba) && rgba.alpha > 0.01) {
            gchar* s = gdk_rgba_to_string(&rgba);
            color = s ? s : "";
            g_free(s);
            // Relative luminance, rough: light colors get dark text.
            light = (0.2126 * rgba.red + 0.7152 * rgba.green + 0.0722 * rgba.blue) > 0.55;
        }
    }
#endif
    apply(state, color, light);
    return G_SOURCE_CONTINUE;
}

} // namespace

void
attach(MainWindow* win)
{
    if (g_object_get_data(G_OBJECT(win), "orion-website-color")) return;
    static int next_id = 1;
    auto* state = new State();
    state->win = orion::gtk::WeakRefWrapper(win);
    state->css_class = "website-color-" + std::to_string(next_id++);
    state->provider = gtk_css_provider_new();
    gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(state->provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
    gtk_widget_add_css_class(GTK_WIDGET(win), state->css_class.c_str());
    g_object_set_data_full(G_OBJECT(win), "orion-website-color", state,
        [](gpointer data){ delete static_cast<State*>(data); });

    orion::ProfileId profile_id = main_window_get_current_profile_id(win);
    state->profile_id = profile_id.value;
    orion::gtk::WeakRefWrapper weak(win);
    auto state_of = [](const orion::gtk::WeakRefWrapper& weak) -> State* {
        auto strong = weak.lock();
        return strong ? static_cast<State*>(g_object_get_data(G_OBJECT(strong.get()), "orion-website-color")) : nullptr;
    };

    global_core_api->get_setting(profile_id, orion::settings::appearance::show_website_color_for_compact_and_vertical_tabs,
        [weak, state_of](orion::GetSettingReply<bool> reply) {
            VERIFY_LOG(reply.err);
            if (State* s = state_of(weak)) s->enabled = reply.value;
        });
    global_core_api->get_setting(profile_id, orion::settings::tabs::tab_layout,
        [weak, state_of](orion::GetSettingReply<orion::settings::TabLayout> reply) {
            VERIFY_LOG(reply.err);
            if (State* s = state_of(weak)) s->layout_ok = layout_shows_color(reply.value);
        });
    state->enabled_observer = global_core_api->add_single_setting_change_observer(
        orion::settings::appearance::show_website_color_for_compact_and_vertical_tabs,
        [weak, state_of](const orion::SingleSettingChange<bool>& change) {
            State* s = state_of(weak);
            if (s && change.profile_id.value == s->profile_id) s->enabled = change.new_value;
        });
    state->layout_observer = global_core_api->add_single_setting_change_observer(
        orion::settings::tabs::tab_layout,
        [weak, state_of](const orion::SingleSettingChange<orion::settings::TabLayout>& change) {
            State* s = state_of(weak);
            if (s && change.profile_id.value == s->profile_id) s->layout_ok = layout_shows_color(change.new_value);
        });

    g_timeout_add_full(G_PRIORITY_DEFAULT, CHECK_INTERVAL_MS, check, new orion::gtk::WeakRefWrapper(win),
        [](gpointer data){ delete static_cast<orion::gtk::WeakRefWrapper*>(data); });
}

} // namespace orion::website_color
