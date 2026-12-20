#pragma once

#include <string>

namespace orion::gtk {

// The script is meant to be inlined into the certificate error page only. The token is
// created for one error page load and the native side drops messages that do not carry it.
std::string get_certificate_warning_script(const std::string& token);

} // namespace orion::gtk