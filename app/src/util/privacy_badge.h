#pragma once

#include <gtk/gtk.h>

namespace orion::privacy {

// Privacy Report badge: shows on `button` (the toolbar's privacy shield) how
// many known trackers the current tab's page loaded, the same count the
// Privacy popover lists. Updates when the tab, its page or its resources
// change. Safe to call once per button; it stops with the button.
void attach_badge(GtkButton* button);

} // namespace orion::privacy
