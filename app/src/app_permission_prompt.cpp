#include "app_permission_prompt.h"

#include "app.h"
#include "util/text_util.h"

#include <map>
#include <memory>
#include <set>
#include <string>

namespace orion {

namespace {

std::string
describe_permission(const std::string& permission)
{
    static const std::map<std::string, const char*> descriptions = {
        {"tabs", N_("Read your browsing history")},
        {"history", N_("Read and change your browsing history")},
        {"bookmarks", N_("Read and change your bookmarks")},
        {"downloads", N_("Manage your downloads")},
        {"notifications", N_("Display notifications")},
        {"clipboardRead", N_("Read data you copy and paste")},
        {"clipboardWrite", N_("Change data you copy and paste")},
        {"geolocation", N_("Detect your physical location")},
        {"cookies", N_("Read and change cookies")},
        {"webNavigation", N_("Read your browsing history")},
        {"nativeMessaging", N_("Communicate with cooperating desktop applications")},
        {"privacy", N_("Change your privacy-related settings")},
        {"management", N_("Manage your apps, extensions and themes")},
        {"topSites", N_("Read a list of your most frequently visited websites")},
        {"scripting", N_("Change the pages you visit")},
    };
    auto it = descriptions.find(permission);
    if (it != descriptions.end()) return _(it->second);
    return orion::text::translatef(_("Use the “%1$s” feature"), permission.c_str());
}

std::string
describe_data_collection(const std::string& category)
{
    static const std::map<std::string, const char*> descriptions = {
        {"browsingActivity", N_("Collect data about your browsing activity")},
        {"websiteActivity", N_("Collect data about your activity on websites")},
        {"websiteContent", N_("Collect website content")},
        {"personallyIdentifyingInfo", N_("Collect personally identifying information")},
        {"authenticationInfo", N_("Collect authentication information")},
        {"locationInfo", N_("Collect location information")},
        {"financialAndPaymentInfo", N_("Collect financial and payment information")},
        {"healthInfo", N_("Collect health information")},
        {"personalCommunications", N_("Collect personal communications")},
        {"searchTerms", N_("Collect your search terms")},
        {"bookmarksInfo", N_("Collect your bookmarks")},
        {"technicalAndInteraction", N_("Collect technical and interaction data")},
    };
    auto it = descriptions.find(category);
    if (it != descriptions.end()) return _(it->second);
    return orion::text::translatef(_("Collect “%1$s” data"), category.c_str());
}

// "https://*.example.com/*" -> "example.com"; all-sites patterns -> "".
std::string
host_of_pattern(const std::string& pattern)
{
    if (pattern == "<all_urls>") return "";
    const size_t scheme_end = pattern.find("://");
    if (scheme_end == std::string::npos) return pattern;
    std::string host = pattern.substr(scheme_end + 3);
    host = host.substr(0, host.find('/'));
    if (host == "*") return "";
    if (host.rfind("*.", 0) == 0) host.erase(0, 2);
    return host;
}

class AppPermissionPrompt final : public PermissionPromptProvider {
public:
    void
    prompt(const PermissionPromptRequest& request, std::function<void(bool)> reply) override
    {
        GtkApplication* app = GTK_APPLICATION(g_application_get_default());
        GtkWindow* window = app ? gtk_application_get_active_window(app) : nullptr;
        if (!window) {
            reply(false);
            return;
        }

        std::set<std::string> lines;
        for (const auto& permission : request.permissions) lines.insert(describe_permission(permission));
        for (const auto& category : request.data_collection) lines.insert(describe_data_collection(category));
        bool all_sites = false;
        std::set<std::string> hosts;
        for (const auto& origin : request.origins) {
            const std::string host = host_of_pattern(origin);
            if (host.empty()) all_sites = true;
            else hosts.insert(host);
        }
        if (all_sites) {
            lines.insert(_("Read and change all your data on all websites"));
        } else {
            for (const auto& host : hosts) {
                lines.insert(orion::text::translatef(_("Read and change your data on %1$s"), host.c_str()));
            }
        }
        std::string body = _("It will be able to:");
        for (const auto& line : lines) body += "\n\u2022 " + line;

        const std::string heading = orion::text::translatef(
            _("“%1$s” Is Asking for More Permissions"), request.extension_name.c_str());
        AdwDialog* dialog = adw_alert_dialog_new(heading.c_str(), body.c_str());
        adw_alert_dialog_add_responses(ADW_ALERT_DIALOG(dialog), "deny", _("Deny"), "allow", _("Allow"), NULL);
        adw_alert_dialog_set_response_appearance(ADW_ALERT_DIALOG(dialog), "allow", ADW_RESPONSE_SUGGESTED);
        adw_alert_dialog_set_default_response(ADW_ALERT_DIALOG(dialog), "deny");
        adw_alert_dialog_set_close_response(ADW_ALERT_DIALOG(dialog), "deny");

        auto* data = new std::function<void(bool)>(std::move(reply));
        g_signal_connect_data(dialog, "response", G_CALLBACK(+[](AdwAlertDialog*, const char* response, gpointer user_data) {
            auto* reply = static_cast<std::function<void(bool)>*>(user_data);
            if (*reply) {
                (*reply)(g_strcmp0(response, "allow") == 0);
                *reply = nullptr; // answer once
            }
        }), data, [](gpointer user_data, GClosure*) { delete static_cast<std::function<void(bool)>*>(user_data); },
            static_cast<GConnectFlags>(0));
        adw_dialog_present(dialog, GTK_WIDGET(window));
    }
};

} // namespace

PermissionPromptProvider*
app_permission_prompt_provider()
{
    static AppPermissionPrompt provider;
    return &provider;
}

} // namespace orion
