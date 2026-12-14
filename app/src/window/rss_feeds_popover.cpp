#include <gtk/gtk.h>

#include "app.h"
#include "rss_feeds_popover.h"
#include "util/action_util.h"
#include "window/main_window/main_window.h"
#include "window/orion_webview_tabview_widgets/orion_webview_tab_view.h"

#include <string>

struct _RssFeedsPopover
{
	GtkPopover parent;

    GtkBox* feeds_box;
};

G_DEFINE_TYPE(RssFeedsPopover, rss_feeds_popover, GTK_TYPE_POPOVER)

GtkPopover*
rss_feeds_popover_new()
{
	return GTK_POPOVER(g_object_new(RSS_FEEDS_POPOVER_TYPE, NULL));
}

static const char*
feed_url_of(GtkWidget* button)
{
    return static_cast<const char*>(g_object_get_data(G_OBJECT(button), "orion-feed-url"));
}

static void
on_copy_clicked(GtkButton* button, RssFeedsPopover* self)
{
    if (const char* url = feed_url_of(GTK_WIDGET(button))) {
        gdk_clipboard_set_text(gtk_widget_get_clipboard(GTK_WIDGET(button)), url);
    }
    gtk_popover_popdown(GTK_POPOVER(self));
}

static void
on_add_clicked(GtkButton* button, RssFeedsPopover* self)
{
    const char* url = feed_url_of(GTK_WIDGET(button));
    if (!url) return;
    gtk_popover_popdown(GTK_POPOVER(self));

    // A feed reader that handles feed: links subscribes to it (as Orion for
    // macOS does through the system); otherwise show the feed in a tab.
    GAppInfo* reader = g_app_info_get_default_for_uri_scheme("feed");
    if (reader) {
        const std::string feed_uri = std::string("feed:") + url;
        GList uris = {const_cast<char*>(feed_uri.c_str()), nullptr, nullptr};
        GError* error = nullptr;
        if (!g_app_info_launch_uris(reader, &uris, nullptr, &error)) {
            g_warning("rss: could not open %s: %s", feed_uri.c_str(), error ? error->message : "?");
            g_clear_error(&error);
        }
        g_object_unref(reader);
        return;
    }
    GtkRoot* root = gtk_widget_get_root(GTK_WIDGET(self));
    if (root && MAIN_IS_WINDOW(root)) {
        orion_webview_tab_view_new_tab_with_uri(main_window_get_webview_tab_view(MAIN_WINDOW(root)), url);
    }
}

static GtkWidget*
make_icon_button(const char* icon, const char* tooltip, const std::string& url, GCallback callback, RssFeedsPopover* self)
{
    GtkWidget* button = gtk_button_new_from_icon_name(icon);
    gtk_widget_set_tooltip_text(button, tooltip);
    gtk_widget_set_valign(button, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(button, "flat");
    g_object_set_data_full(G_OBJECT(button), "orion-feed-url", g_strdup(url.c_str()), g_free);
    g_signal_connect(button, "clicked", callback, self);
    return button;
}

void
rss_feeds_popover_set_feeds(RssFeedsPopover* self, const std::vector<OrionRssFeed>& feeds)
{
    GtkWidget* child;
    while ((child = gtk_widget_get_first_child(GTK_WIDGET(self->feeds_box)))) {
        gtk_box_remove(self->feeds_box, child);
    }
    for (const auto& feed : feeds) {
        GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);

        GtkWidget* labels = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        gtk_widget_set_hexpand(labels, TRUE);
        GtkWidget* title = gtk_label_new(feed.title.empty() ? _("Untitled Feed") : feed.title.c_str());
        gtk_widget_add_css_class(title, "heading");
        gtk_label_set_xalign(GTK_LABEL(title), 0);
        gtk_label_set_ellipsize(GTK_LABEL(title), PANGO_ELLIPSIZE_END);
        gtk_label_set_width_chars(GTK_LABEL(title), 30);
        GtkWidget* address = gtk_label_new(feed.url.c_str());
        gtk_widget_add_css_class(address, "small-text");
        gtk_widget_add_css_class(address, "dim-label");
        gtk_label_set_xalign(GTK_LABEL(address), 0);
        gtk_label_set_ellipsize(GTK_LABEL(address), PANGO_ELLIPSIZE_MIDDLE);
        gtk_label_set_width_chars(GTK_LABEL(address), 40);
        gtk_box_append(GTK_BOX(labels), title);
        gtk_box_append(GTK_BOX(labels), address);
        gtk_box_append(GTK_BOX(row), labels);

        gtk_box_append(GTK_BOX(row), make_icon_button("chain-link-symbolic", _("Copy Feed Address"), feed.url,
            G_CALLBACK(on_copy_clicked), self));
        gtk_box_append(GTK_BOX(row), make_icon_button("plus-large-symbolic", _("Add to Feed Reader"), feed.url,
            G_CALLBACK(on_add_clicked), self));
        gtk_box_append(self->feeds_box, row);
    }
}

static void
rss_feeds_popover_init(RssFeedsPopover* self)
{
	gtk_widget_init_template(GTK_WIDGET(self));
}

static void
rss_feeds_popover_class_init(RssFeedsPopoverClass* klass)
{
	gtk_widget_class_set_template_from_resource(GTK_WIDGET_CLASS(klass), GRESOURCE_PREFIX "/src/window/rss_feeds_popover.ui");
    gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(klass), RssFeedsPopover, feeds_box);
}
