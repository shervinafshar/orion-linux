#pragma once

#include <optional>
#include <string>

namespace orion {

// The Chrome Web Store id ("abcd...", 32 letters a-p) of a .crx package,
// read from its header (CRX3 SignedData.crx_id, or SHA-256 of the CRX2
// public key). nullopt for anything else, such as a plain .zip.
std::optional<std::string> crx_extension_id(const std::string& path);

} // namespace orion
