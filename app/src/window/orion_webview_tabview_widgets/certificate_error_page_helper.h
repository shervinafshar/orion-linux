#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
#include <webkit/webkit.h>
#include <string>

// Key of the GObject data on the web view that holds the token of the certificate error page
// that was loaded last. Messages from the page are accepted only with that token.
#define CERTIFICATE_WARNING_TOKEN_KEY "orion-certificate-warning-token"

//TODO Could be portable if we get rid of the webview and moved to core?
class CertificateErrorPageBuilder {
public:
    explicit CertificateErrorPageBuilder(WebKitWebView* web_view);

    CertificateErrorPageBuilder& set_url(std::string url);
    CertificateErrorPageBuilder& set_warning(std::string warning);
    CertificateErrorPageBuilder& allow_bypass(bool allowed = true);
    void load();

private:
    WebKitWebView* web_view;
    std::string url;
    std::string warning;
    bool can_skip = false;
};
#endif