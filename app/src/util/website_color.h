#pragma once

#include "window/main_window/main_window.h"

namespace orion::website_color {

// Settings > Appearance > "Show website color for compact & vertical tabs":
// with that on and the Compact or Vertical tab layout, the window's toolbar
// takes the current page's theme color (<meta name="theme-color">).
// Call once per main window; it stops with the window.
void attach(MainWindow* win);

} // namespace orion::website_color
