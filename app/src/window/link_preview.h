#pragma once

#include <string>

#include "window/main_window/main_window.h"

namespace orion::link_preview {

// Shows uri in Orion's Preview Window over win (win's profile).
void show(MainWindow* win, const std::string& uri);

// True while Shift is held: open external links in a tab instead of a preview.
bool shift_held();

} // namespace orion::link_preview
