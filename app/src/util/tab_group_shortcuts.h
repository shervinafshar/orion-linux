#pragma once

#include "window/main_window/main_window.h"

namespace orion::tab_group_shortcuts {

// Keyboard shortcuts set on saved Tab Groups (Save/Edit popover) open that
// group: focus it if a window shows it, else switch in place or open a new
// window, per Settings > "Switch saved windows in place".
// Call once per main window; it stops with the window.
void attach(MainWindow* win);

} // namespace orion::tab_group_shortcuts
