#include "tab_group_shortcuts.h"

#include <common/src/log.h>
#include <core/core_api.h>
#include <core/settings.h>

#include "global_core_api.h"
#include "util/ref_util.h"

namespace orion::tab_group_shortcuts {

namespace {

constexpr const char* DATA_KEY = "orion-tab-group-shortcuts";

struct State {
    int64_t profile_id = 0;
    GtkShortcutController* controller = nullptr; // owned by the window
    orion::ObserverId windows_observer{};

    ~State()
    {
        if (windows_observer.value) global_core_api->windows_change().remove_observer(windows_observer);
    }
};

State*
state_of(const orion::gtk::WeakRefWrapper& weak)
{
    auto strong = weak.lock();
    return strong ? static_cast<State*>(g_object_get_data(G_OBJECT(strong.get()), DATA_KEY)) : nullptr;
}

void
open_group(MainWindow* win, orion::WindowId window_id)
{
    std::vector<orion::UiWindowId> ui_ids = global_core_api->get_ui_windows_by_window_id(window_id);
    if (!ui_ids.empty()) {
        gtk_window_present(GTK_WINDOW(static_cast<void*>(ui_ids.front())));
        return;
    }
    orion::gtk::WeakRefWrapper weak(win);
    global_core_api->get_setting(main_window_get_current_profile_id(win),
        orion::settings::windows::switch_saved_windows_in_place,
        [weak, window_id](orion::GetSettingReply<bool> reply) {
            VERIFY_LOG(reply.err);
            auto strong = weak.lock();
            if (!strong) return;
            MainWindow* win = MAIN_WINDOW(strong.get());
            if (reply.value) {
                main_window_switch_to_window_id_in_place(win, window_id);
            } else {
                GAction* action = g_action_map_lookup_action(G_ACTION_MAP(win),
                    "open-window-in-separate-window-or-switch-to-existing");
                if (action) g_action_activate(action, g_variant_new_int64(window_id.value));
            }
        });
}

gboolean
on_shortcut(GtkWidget* widget, GVariant* args, gpointer)
{
    if (!args || !MAIN_IS_WINDOW(widget)) return FALSE;
    open_group(MAIN_WINDOW(widget), orion::WindowId(g_variant_get_int64(args)));
    return TRUE;
}

void
rebuild(const orion::gtk::WeakRefWrapper& weak)
{
    State* state = state_of(weak);
    if (!state) return;
    global_core_api->get_window_ids({.profile_id = orion::ProfileId(state->profile_id), .include_private_windows = false},
        [weak](orion::GetWindowIdsReply reply) {
            VERIFY_LOG(reply.err);
            if (!state_of(weak)) return;
            global_core_api->get_windows(reply.ids, [weak](orion::GetWindowsReply reply) {
                VERIFY_LOG(reply.err);
                State* state = state_of(weak);
                if (!state) return;
                GListModel* model = G_LIST_MODEL(state->controller);
                while (g_list_model_get_n_items(model) > 0) {
                    GtkShortcut* s = GTK_SHORTCUT(g_list_model_get_item(model, 0));
                    gtk_shortcut_controller_remove_shortcut(state->controller, s);
                    g_object_unref(s);
                }
                for (const auto& w : reply.windows) {
                    if (w.keyboard_shortcut.empty()) continue;
                    GtkShortcutTrigger* trigger = gtk_shortcut_trigger_parse_string(w.keyboard_shortcut.c_str());
                    if (!trigger) {
                        orion::log_warning("tab_group_shortcuts: cannot parse '%s'", w.keyboard_shortcut.c_str());
                        continue;
                    }
                    GtkShortcut* s = gtk_shortcut_new(trigger, gtk_callback_action_new(on_shortcut, nullptr, nullptr));
                    gtk_shortcut_set_arguments(s, g_variant_new_int64(w.id.value));
                    gtk_shortcut_controller_add_shortcut(state->controller, s); // takes ownership
                }
            });
        });
}

} // namespace

void
attach(MainWindow* win)
{
    if (g_object_get_data(G_OBJECT(win), DATA_KEY)) return;
    auto* state = new State();
    state->profile_id = main_window_get_current_profile_id(win).value;
    state->controller = GTK_SHORTCUT_CONTROLLER(gtk_shortcut_controller_new());
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(state->controller), GTK_PHASE_CAPTURE);
    gtk_widget_add_controller(GTK_WIDGET(win), GTK_EVENT_CONTROLLER(state->controller));
    g_object_set_data_full(G_OBJECT(win), DATA_KEY, state, [](gpointer data){ delete static_cast<State*>(data); });

    orion::gtk::WeakRefWrapper weak(win);
    state->windows_observer = global_core_api->windows_change().add_observer(
        [weak](const orion::WindowsChange& change) {
            State* state = state_of(weak);
            if (!state) return;
            bool relevant = !change.created.empty() || !change.deleted.empty() || change.updated_keyboard_shortcut;
            if (relevant) rebuild(weak);
        });
    rebuild(weak);
}

} // namespace orion::tab_group_shortcuts
