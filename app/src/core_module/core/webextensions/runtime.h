#pragma once

#include <cstdint>
#include <core/webextensions/request_event.h>
#include <functional>
#include <memory>
#include <vector>

#include <core/dto/profile_dto.h>
#include <core/dto/extension_dto.h>
#include <core/webextensions/extension.h>
#include <core/webextensions/multicast_delegate.h>
#include <core/webextensions/navigation_event.h>
#include <core/private_mode.h>

namespace orion { class CoreApi; }
namespace orion::bridge { class ProfileWorld; class WebViewBridge; }

namespace WebExtensions {

class WebExtensionResources;
class WebExtension;

typedef std::vector<std::weak_ptr<WebExtension>> WebExtensionList;

class WebExtensionsRuntime {
public:
    virtual ~WebExtensionsRuntime() {};

    virtual orion::ProfileId profile_id() = 0;
    virtual orion::PrivateMode private_mode() = 0;

    typedef std::function<void(WebExtensionList)> GetExtensionsCompletionHandler;
    typedef GetExtensionsCompletionHandler OnExtensionsUpdateDelegate;

    MulticastDelegate<WebExtensionList> on_extensions_update;

    // Toolbar badge set through action.setBadgeText/setBadgeBackgroundColor.
    // on_action_update fires with the extension id when it changes.
    struct ActionBadge {
        std::string text;
        std::optional<std::string> background_color; // CSS color
    };
    typedef std::function<void(std::string)> OnActionUpdateDelegate;
    MulticastDelegate<std::string> on_action_update;
    // The badge for tab_id (falls back to the extension-wide badge), or
    // the extension-wide badge when tab_id is empty.
    virtual ActionBadge action_badge(
        const orion::ExtensionId& extension_id, std::optional<int64_t> tab_id) const = 0;

    // Toolbar icon set through action.setIcon: either a path inside the
    // extension or RGBA pixels (width * height * 4 bytes, not premultiplied).
    struct ActionIcon {
        std::optional<std::string> path;
        int width = 0;
        int height = 0;
        std::vector<uint8_t> rgba;
    };
    // The icon for tab_id (falls back to the extension-wide icon), or
    // nullopt when the extension never called setIcon (use the default).
    virtual std::optional<ActionIcon> action_icon(
        const orion::ExtensionId& extension_id, std::optional<int64_t> tab_id) const = 0;

    // The popup set with action.setPopup for tab_id (else the extension-wide
    // one): nullopt when none was set (use the manifest default_popup), ""
    // when the popup was removed, else the full popup URL.
    virtual std::optional<std::string> action_popup(
        const orion::ExtensionId& extension_id, std::optional<int64_t> tab_id) const = 0;

    virtual std::optional<WebExtensionList> get_extensions() = 0;
    virtual bool is_ready() const = 0;
    virtual void when_ready(std::function<void()> reply) = 0;
    virtual std::shared_ptr<WebExtension> extension_for_id(
        orion::ExtensionId extension_id) const = 0;
    virtual std::optional<std::string> document_uri(
        orion::ExtensionId extension_id,
        WebExtensionDocumentKind kind) const = 0;

    virtual void configure_web_view(orion::bridge::WebViewBridge& web_view) = 0;
    // Main-frame navigation progress of a tab, raised as webNavigation events.
    virtual void web_view_navigation(int64_t tab_id, const WebNavigationEvent& event) = 0;

    // A tab's network request (observe-only), raised as webRequest events.
    virtual void web_view_request(int64_t tab_id, const WebRequestEvent& event) = 0;

    // The toolbar button of an extension without a popup was clicked.
    virtual void action_clicked(orion::ExtensionId extension_id) = 0;
    // The same request, for blocking onBeforeRequest listeners: raises the
    // events and calls done once (maybe later) with their decision.
    virtual void web_view_request_blocking(
        int64_t tab_id, const WebRequestEvent& event, std::function<void(WebRequestDecision)> done) = 0;
    virtual std::vector<WebRequestBlockingFilter> web_request_blocking_filters() = 0;
    // True while an extension that asked for webRequestBlocking and can see
    // url has not yet registered a blocking onBeforeRequest listener (or the
    // extension list is not loaded), or an extension was installed less than
    // 5 s ago (its filters may still be loading). The first two apply only
    // while launch_window is true (the first seconds after launch); the
    // fresh-install hold ends 5 s after the install whatever happens.
    virtual bool web_request_blocking_pending(const std::string& url, bool launch_window) = 0;

protected:
    static std::shared_ptr<WebExtension> make_extension(
        orion::ExtensionId extension_id,
        std::shared_ptr<WebExtensionResources> resources,
        bool debug_mode);

private:
    virtual void initialize() = 0;
    static std::unique_ptr<WebExtensionsRuntime> create(
        orion::bridge::ProfileWorld& profile_world);

    friend class orion::bridge::ProfileWorld;
};

} // namespace WebExtensions

using WebExtensions::WebExtensionsRuntime;
using WebExtensions::WebExtensionList;
