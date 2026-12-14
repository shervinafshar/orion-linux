#pragma once

namespace orion {

// Keeps store-installed extensions current, as Orion for macOS does:
// shortly after startup and then once a day, each extension installed
// from the Chrome Web Store or Firefox Add-ons (and not set to "Do not
// update") is compared with the store's current version, and a newer
// package replaces it. Extensions loaded from a .zip on disk have no store
// identity and are left alone. Only profiles with an open window are
// checked, since the check reads the loaded extension's manifest.
//
// ORION_EXTENSION_UPDATE_DELAY (seconds) overrides the first delay, for
// testing.
void extension_updater_start();

} // namespace orion
