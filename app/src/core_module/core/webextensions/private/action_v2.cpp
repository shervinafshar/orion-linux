#include <core/webextensions/private/action_v2.h>
#include <core/webextensions/runtime_impl.h>

#include <format>

namespace WebExtensions {

namespace {

// ColorArray [r, g, b, a] (0-255) or a color string ("#rrggbb", a name).
std::optional<std::string>
css_color(const rfl::Generic& color)
{
    if(auto s = color.to_string(); s) {
        return *s;
    }
    if(auto arr = color.to_array(); arr && arr->size() >= 3) {
        int c[4] = {0, 0, 0, 255};
        for(size_t i = 0; i < 4 && i < arr->size(); ++i) {
            if(auto v = (*arr)[i].to_int(); v) c[i] = *v;
            else if(auto d = (*arr)[i].to_double(); d) c[i] = static_cast<int>(*d);
        }
        // #rrggbb: the toolbar draws the badge with Pango markup, which
        // takes hex colors and names but not rgba(). Alpha is dropped.
        auto clamp = [](int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); };
        return std::format("#{:02x}{:02x}{:02x}", clamp(c[0]), clamp(c[1]), clamp(c[2]));
    }
    return std::nullopt;
}

} // namespace

void
ActionV2Impl::notify_changed(const std::string& extension_id)
{
    // ActionV2Impl is a base of WebExtensionsRuntimeImpl, which owns the delegate.
    auto* runtime = static_cast<WebExtensionsRuntimeImpl*>(this);
    runtime->on_action_update(extension_id);
}

void
ActionV2Impl::setBadgeBackgroundColor(
    v2::Promise<void> promise,
    const v2::ActionBadgeBackgroundColorDetails& details)
{
    auto& badges = m_badges[promise.extension_id()];
    BadgeState& state = details.tabId ? badges.per_tab[*details.tabId] : badges.global;
    state.background_color = css_color(details.color);
    notify_changed(promise.extension_id());
    promise.resolve();
}

void
ActionV2Impl::setBadgeText(
    v2::Promise<void> promise,
    const v2::ActionBadgeTextDetails& details)
{
    auto& badges = m_badges[promise.extension_id()];
    if(details.tabId) {
        badges.per_tab[*details.tabId].text = details.text;
    } else {
        badges.global.text = details.text;
    }
    notify_changed(promise.extension_id());
    promise.resolve();
}

void
ActionV2Impl::getBadgeText(
    v2::Promise<std::string> promise,
    const v2::ActionTabDetails& details)
{
    std::optional<int64_t> tab_id;
    if(details.tabId) tab_id = *details.tabId;
    promise.resolve(badge_for(promise.extension_id(), tab_id).text);
}

WebExtensionsRuntime::ActionBadge
ActionV2Impl::badge_for(const std::string& extension_id, std::optional<int64_t> tab_id) const
{
    WebExtensionsRuntime::ActionBadge result;
    auto it = m_badges.find(extension_id);
    if(it == m_badges.end()) return result;
    const ExtensionBadges& badges = it->second;
    const BadgeState* tab_state = nullptr;
    if(tab_id) {
        if(auto t = badges.per_tab.find(*tab_id); t != badges.per_tab.end()) tab_state = &t->second;
    }
    // A tab-specific value wins; anything not set for the tab comes from
    // the extension-wide value, as in Chrome.
    result.text = (tab_state && tab_state->text) ? *tab_state->text : badges.global.text.value_or("");
    result.background_color = (tab_state && tab_state->background_color)
        ? tab_state->background_color : badges.global.background_color;
    return result;
}

void
ActionV2Impl::setIcon(
    v2::Promise<void> promise,
    const v2::ActionSetIconDetails&)
{
    promise.resolve();
}

} // namespace WebExtensions
