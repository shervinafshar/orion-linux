#pragma once

#include <string>
#include <vector>

namespace orion::libsecret {

// The "<Browser> Safe Storage" secrets other Chromium-family browsers keep in the Secret Service,
// looked up by their `application` attribute (e.g. "chrome"). Blocks and may wait for the keyring to
// be unlocked, so call it off the main thread. An unavailable keyring or a missing entry gives an
// empty list. The values are secrets: never log them.
std::vector<std::string> lookup_browser_safe_storage(const std::vector<std::string>& applications);

} // namespace orion::libsecret
