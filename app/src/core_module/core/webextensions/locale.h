#pragma once

#include <map>
#include <string>
#include <vector>

namespace WebExtensions {

class WebExtension;

// The user's locales, most preferred first, in Chrome's underscore form
// ("fr_CA", "fr", ...). Read from LANGUAGE, LC_ALL, LC_MESSAGES and LANG;
// "en_US" when none is set.
std::vector<std::string> preferred_locales();

// The browser UI locale for extensions (@@ui_locale), e.g. "fr_CA".
std::string ui_locale();

// The extension's messages.json entries (names lower-cased) for the UI
// locale, with Chrome's fallback: full locale, then its language, then the
// extension's default_locale.
std::map<std::string, std::string> extension_messages_json(const WebExtension& extension);

// Replaces __MSG_name__ in a manifest string with the localized message.
// With json_escape the text is JSON source and each message is escaped for
// use inside a JSON string.
std::string localize_manifest_string(
    const WebExtension& extension, const std::string& text, bool json_escape = false);

} // namespace WebExtensions
