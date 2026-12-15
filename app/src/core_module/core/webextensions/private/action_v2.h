#pragma once

#include <memory>
#include <string>

#include <core/core_api.h>

namespace WebExtensions {

class ActionV2Impl : public v2::Action, public v2::BrowserAction {
public:
    void set_profile_world(std::weak_ptr<orion::bridge::ProfileWorld> profile_world);
    void setBadgeBackgroundColor(
        v2::Promise<void> promise,
        const v2::ActionBadgeBackgroundColorDetails& details) override;
    void setBadgeText(
        v2::Promise<void> promise,
        const v2::ActionBadgeTextDetails& details) override;
    void setIcon(
        v2::Promise<void> promise,
        const v2::ActionSetIconDetails& details) override;

    // The toolbar button of an extension without a popup was clicked: fires
    // action.onClicked and browserAction.onClicked with the selected tab.
    void dispatch_click(const std::string& extension_id);

private:
    std::weak_ptr<orion::bridge::ProfileWorld> m_profile_world;
};

} // namespace WebExtensions
