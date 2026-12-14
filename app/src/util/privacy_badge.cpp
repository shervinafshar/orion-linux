#include "privacy_badge.h"

#include <set>
#include <string>
#include <unordered_set>

#include <common/src/log.h>

#include "util/ref_util.h"
#include "util/uri_util.h"
#include "window/main_window/main_window.h"
#include "window/orion_webview_tabview_widgets/orion_webview_tab_content.h"

#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
#include <webkit/webkit.h>
#endif

namespace orion::privacy {

namespace {

#define CHECK_INTERVAL_MS 2000

struct Badge {
    orion::gtk::WeakRefWrapper button;
    GtkLabel* label = nullptr;
    std::string key;     // what the count was computed for
    guint64 generation = 0;
};

void
set_count(Badge* badge, int count)
{
    if (count > 0) {
        gchar* text = count > 99 ? g_strdup("99+") : g_strdup_printf("%d", count);
        gtk_label_set_text(badge->label, text);
        g_free(text);
    }
    gtk_widget_set_visible(GTK_WIDGET(badge->label), count > 0);
}

#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
struct Request {
    Badge* badge;
    orion::gtk::WeakRefWrapper button; // keeps `badge` valid: it is freed with the button
    guint64 generation;
    std::string first_party;
    std::unordered_set<std::string> resource_domains;
};

// Known trackers (ITP third parties) that this page loaded from, under this
// first party, without granted storage access. Same rule as the popover.
void
on_summary(GObject* source, GAsyncResult* result, gpointer user_data)
{
    std::unique_ptr<Request> request(static_cast<Request*>(user_data));
    GError* error = nullptr;
    GList* summary = webkit_network_session_get_itp_summary_finish(WEBKIT_NETWORK_SESSION(source), result, &error);
    auto free_summary = [summary]{ g_list_free_full(summary, reinterpret_cast<GDestroyNotify>(webkit_itp_third_party_unref)); };
    if (error) {
        orion::log_debug("privacy badge: %s", error->message);
        g_error_free(error);
        free_summary();
        return;
    }
    auto button = request->button.lock();
    if (!button || request->generation != request->badge->generation) {
        free_summary();
        return;
    }
    std::set<std::string> trackers;
    for (GList* item = summary; item; item = item->next) {
        auto* third_party = static_cast<WebKitITPThirdParty*>(item->data);
        const char* d = webkit_itp_third_party_get_domain(third_party);
        if (!d || !*d) continue;
        gchar* lower = g_ascii_strdown(d, -1);
        std::string domain = lower;
        g_free(lower);
        if (!request->resource_domains.contains(domain)) continue;
        for (GList* fp = webkit_itp_third_party_get_first_parties(third_party); fp; fp = fp->next) {
            auto* first_party = static_cast<WebKitITPFirstParty*>(fp->data);
            const char* fd = webkit_itp_first_party_get_domain(first_party);
            if (!fd || g_ascii_strcasecmp(fd, request->first_party.c_str())) continue;
            if (!webkit_itp_first_party_get_website_data_access_allowed(first_party)) trackers.insert(domain);
            break;
        }
    }
    free_summary();
    set_count(request->badge, (int)trackers.size());
}
#endif

gboolean
check(gpointer user_data)
{
    auto* button_weak = static_cast<orion::gtk::WeakRefWrapper*>(user_data);
    auto button_strong = button_weak->lock();
    if (!button_strong) return G_SOURCE_REMOVE;
    GtkWidget* button = GTK_WIDGET(button_strong.get());
    Badge* badge = static_cast<Badge*>(g_object_get_data(G_OBJECT(button), "orion-privacy-badge"));
    if (!badge) return G_SOURCE_REMOVE;
    if (!gtk_widget_get_mapped(button)) return G_SOURCE_CONTINUE;

    MainWindow* win = orion::gtk::get_root_main_window(button);
    OrionWebviewTabContent* content = win ? main_window_get_current_tab_content(win) : nullptr;
    if (!content) {
        badge->key.clear();
        set_count(badge, 0);
        return G_SOURCE_CONTINUE;
    }
    const std::string uri = orion_webview_tab_content_get_uri(content).uri();
    const auto& domains = orion_webview_tab_content_get_current_page_resource_domains(content);
    std::string key = std::to_string(orion_webview_tab_content_get_id(content).value) + "|" + uri + "|"
        + std::to_string(domains.size());
    if (key == badge->key) return G_SOURCE_CONTINUE;
    badge->key = key;
    ++badge->generation;

#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
    const std::string first_party = orion::registrable_domain_from_uri(uri);
    WebKitWebView* view = orion_webview_tab_content_get_webview(content);
    WebKitNetworkSession* session = view ? webkit_web_view_get_network_session(view) : nullptr;
    if (first_party.empty() || domains.empty() || !session || !webkit_network_session_get_itp_enabled(session)) {
        set_count(badge, 0);
        return G_SOURCE_CONTINUE;
    }
    auto* request = new Request{badge, badge->button, badge->generation, first_party, domains};
    webkit_network_session_get_itp_summary(session, nullptr, on_summary, request);
#else
    set_count(badge, 0);
#endif
    return G_SOURCE_CONTINUE;
}

} // namespace

void
attach_badge(GtkButton* button)
{
    if (g_object_get_data(G_OBJECT(button), "orion-privacy-badge")) return;

    // The button's icon with a small count in the corner.
    const char* icon_name = gtk_button_get_icon_name(button);
    GtkWidget* overlay = gtk_overlay_new();
    GtkWidget* image = gtk_image_new_from_icon_name(icon_name ? icon_name : "shield-half-symbolic");
    gtk_overlay_set_child(GTK_OVERLAY(overlay), image);
    GtkWidget* label = gtk_label_new("");
    gtk_widget_add_css_class(label, "privacy-badge");
    gtk_widget_set_halign(label, GTK_ALIGN_END);
    gtk_widget_set_valign(label, GTK_ALIGN_START);
    gtk_widget_set_can_target(label, FALSE);
    gtk_widget_set_visible(label, FALSE);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), label);
    gtk_button_set_child(button, overlay);

    auto* badge = new Badge{orion::gtk::WeakRefWrapper(button), GTK_LABEL(label), {}, 0};
    g_object_set_data_full(G_OBJECT(button), "orion-privacy-badge", badge,
        [](gpointer data){ delete static_cast<Badge*>(data); });
    // The timer holds only a weak reference to the button and ends when the
    // button is gone.
    g_timeout_add_full(G_PRIORITY_DEFAULT, CHECK_INTERVAL_MS, check,
        new orion::gtk::WeakRefWrapper(button),
        [](gpointer data){ delete static_cast<orion::gtk::WeakRefWrapper*>(data); });
}

} // namespace orion::privacy
