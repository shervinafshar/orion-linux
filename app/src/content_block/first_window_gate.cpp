#include "first_window_gate.h"

#include <gtk/gtk.h>

#include <vector>

#include <common/src/log.h>

namespace orion::contentblock {

namespace {

struct Gate {
    bool installed{};
    bool open{};
    guint timeout_id{};
    std::vector<std::function<void()>> waiting{};
};

Gate&
gate()
{
    static Gate g;
    return g;
}

void
open_gate(const char* reason)
{
    Gate& g = gate();
    if (g.open) return;
    g.open = true;
    if (g.timeout_id) {
        g_source_remove(g.timeout_id);
        g.timeout_id = 0;
    }
    orion::log_info("filter_lists: first window gate opened: reason=%s waiting=%zu", reason, g.waiting.size());
    auto waiting = std::move(g.waiting);
    g.waiting.clear();
    for (auto& fn : waiting) fn();
}

gboolean
on_timeout(gpointer)
{
    gate().timeout_id = 0;
    open_gate("timeout");
    return G_SOURCE_REMOVE;
}

gboolean
on_idle_after_map(gpointer)
{
    open_gate("first window mapped");
    return G_SOURCE_REMOVE;
}

void
window_mapped()
{
    if (gate().open) return;
    orion::log_info("filter_lists: first window mapped");
    // G_PRIORITY_LOW is below the GDK redraw priority, so this runs after the first frame work.
    g_idle_add_full(G_PRIORITY_LOW, on_idle_after_map, nullptr, nullptr);
}

void
on_window_map(GtkWidget* widget, gpointer)
{
    g_signal_handlers_disconnect_by_func(widget, reinterpret_cast<gpointer>(on_window_map), nullptr);
    window_mapped();
}

void
watch_window(GtkWindow* window)
{
    if (gtk_widget_get_mapped(GTK_WIDGET(window))) {
        window_mapped();
        return;
    }
    g_signal_connect(window, "map", G_CALLBACK(on_window_map), nullptr);
}

void
on_window_added(GtkApplication*, GtkWindow* window, gpointer)
{
    if (!gate().open) watch_window(window);
}

void
install()
{
    Gate& g = gate();
    g.installed = true;
    g.timeout_id = g_timeout_add(kFirstWindowGateTimeoutMs, on_timeout, nullptr);

    GApplication* app = g_application_get_default();
    if (!app || !GTK_IS_APPLICATION(app)) return; // the timeout opens the gate
    g_signal_connect(app, "window-added", G_CALLBACK(on_window_added), nullptr);
    for (GList* l = gtk_application_get_windows(GTK_APPLICATION(app)); l; l = l->next) {
        watch_window(GTK_WINDOW(l->data));
    }
}

} // namespace

void
run_after_first_window(std::function<void()> fn)
{
    Gate& g = gate();
    if (g.open) {
        fn();
        return;
    }
    g.waiting.push_back(std::move(fn));
    if (!g.installed) install();
}

} // namespace orion::contentblock
