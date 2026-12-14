#pragma once

#include <gtk/gtk.h>
#include <adwaita.h>
#include "app.h"

#include <vector>

#include "window/orion_webview_tabview_widgets/orion_webview_tab_content.h"

#define RSS_FEEDS_POPOVER_TYPE (rss_feeds_popover_get_type())

G_DECLARE_FINAL_TYPE(RssFeedsPopover, rss_feeds_popover, RSS_FEEDS, POPOVER, GtkPopover)

GtkPopover* rss_feeds_popover_new();

// Lists feeds with Copy (the feed URL) and Add (the system feed reader for
// feed: links, or the feed in a new tab when none is set).
void rss_feeds_popover_set_feeds(RssFeedsPopover* self, const std::vector<OrionRssFeed>& feeds);
