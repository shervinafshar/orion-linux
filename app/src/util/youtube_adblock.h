#pragma once

#include <gtk/gtk.h>

#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
#include <webkit/webkit.h>

namespace orion::youtube_adblock {

// Settings > Privacy > "Block YouTube ads": adds the YouTube ad-blocking
// script (data/scripts/youtube_adblock.js) to view. owner is the tab widget;
// once it is in a window, the profile's setting is read and followed. Changes
// apply from the next page load.
void attach(WebKitWebView* view, GtkWidget* owner);

} // namespace orion::youtube_adblock
#endif
