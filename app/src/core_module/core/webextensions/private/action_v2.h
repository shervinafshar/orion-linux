#pragma once

#include <map>
#include <optional>
#include <string>

#include <core/core_api.h>
#include <core/webextensions/runtime.h>

namespace WebExtensions {

class ActionV2Impl : public v2::Action {
public:
    void setBadgeBackgroundColor(
        v2::Promise<void> promise,
        const v2::ActionBadgeBackgroundColorDetails& details) override;
    void setBadgeText(
        v2::Promise<void> promise,
        const v2::ActionBadgeTextDetails& details) override;
    void getBadgeText(
        v2::Promise<std::string> promise,
        const v2::ActionTabDetails& details) override;
    void __setIcon(
        v2::Promise<void> promise,
        const v2::ActionSetIconDetails& details) override;

    static std::string script_source_for_extension(WebExtension* extension);

    WebExtensionsRuntime::ActionBadge badge_for(
        const std::string& extension_id, std::optional<int64_t> tab_id) const;
    std::optional<WebExtensionsRuntime::ActionIcon> icon_for(
        const std::string& extension_id, std::optional<int64_t> tab_id) const;

private:
    struct BadgeState {
        std::optional<std::string> text;
        std::optional<std::string> background_color;
    };
    struct ExtensionBadges {
        BadgeState global;
        std::map<int64_t, BadgeState> per_tab;
    };
    std::map<std::string, ExtensionBadges> m_badges;

    struct ExtensionIcons {
        std::optional<WebExtensionsRuntime::ActionIcon> global;
        std::map<int64_t, WebExtensionsRuntime::ActionIcon> per_tab;
    };
    std::map<std::string, ExtensionIcons> m_icons;

    void notify_changed(const std::string& extension_id);
};

} // namespace WebExtensions
