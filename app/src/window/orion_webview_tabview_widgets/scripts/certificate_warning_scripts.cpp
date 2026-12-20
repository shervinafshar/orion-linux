#include "certificate_warning_scripts.h"

namespace orion::gtk {

std::string get_certificate_warning_script(const std::string& token)
{
    return R"(
(function() {
    const token = ")"
        + token + R"(";
    window.CertificateWarningHandler = {
        showCertificate: function() {
            window.webkit.messageHandlers.certificateWarning.postMessage(
                token + ":showCertificate"
            );
        },

        skipCertificateWarning: function() {
            window.webkit.messageHandlers.certificateWarning.postMessage(
                token + ":skipCertificateWarning"
            );
        }
    };
})();
)";
}

} // namespace orion::gtk