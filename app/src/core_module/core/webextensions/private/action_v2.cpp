#include <core/webextensions/private/action_v2.h>
#include <core/webextensions/runtime_impl.h>

#include <cstdlib>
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

rfl::Generic
make_click_tab(const orion::TabDto& source)
{
    rfl::Generic::Object tab;
    tab.insert(std::make_pair(std::string("id"), rfl::Generic(source.id.value)));
    tab.insert(std::make_pair(std::string("windowId"), rfl::Generic(source.window_id.value)));
    tab.insert(std::make_pair(std::string("url"), rfl::Generic(source.uri)));
    tab.insert(std::make_pair(std::string("title"), rfl::Generic(source.name)));
    tab.insert(std::make_pair(std::string("index"), rfl::Generic(source.index)));
    tab.insert(std::make_pair(std::string("active"), rfl::Generic(true)));
    tab.insert(std::make_pair(std::string("highlighted"), rfl::Generic(true)));
    tab.insert(std::make_pair(std::string("pinned"), rfl::Generic(source.is_pinned)));
    tab.insert(std::make_pair(std::string("incognito"), rfl::Generic(false)));
    return rfl::Generic(std::move(tab));
}

} // namespace

void
ActionV2Impl::set_profile_world(
    std::weak_ptr<orion::bridge::ProfileWorld> profile_world)
{
    m_profile_world = profile_world;
}

void
ActionV2Impl::dispatch_click(const std::string& extension_id)
{
    auto profile_world = m_profile_world;
    auto world = profile_world.lock();
    auto* runtime = world ? world->runtime() : nullptr;
    if(!runtime) return;
    orion::CoreApi* api = &world->core_api();
    // The tab is the selected tab of the selected window. When there is none,
    // the listeners still run, with no tab.
    auto notify = [profile_world, extension_id](const rfl::Generic& tab) {
        auto world = profile_world.lock();
        auto* runtime = world
            ? static_cast<WebExtensionsRuntimeImpl*>(world->runtime())
            : nullptr;
        if(!runtime) return;
        static_cast<v2::Action&>(*runtime).onClicked.notify_extension(extension_id, tab);
        static_cast<v2::BrowserAction&>(*runtime).onClicked.notify_extension(extension_id, tab);
    };
    api->get_selected_window_id(
        runtime->profile_id(),
        [api, notify](orion::GetSelectedWindowIdReply selected) {
            if(!selected.window_exists) {
                notify(rfl::Generic(rfl::Generic::Null));
                return;
            }
            api->get_windows(
                {selected.window_id},
                [api, notify](orion::GetWindowsReply windows) {
                    if(windows.windows.empty()) {
                        notify(rfl::Generic(rfl::Generic::Null));
                        return;
                    }
                    api->get_tabs(
                        {windows.windows.front().selected_tab_id},
                        [notify](orion::GetTabsReply tabs) {
                            notify(tabs.tabs.empty()
                                ? rfl::Generic(rfl::Generic::Null)
                                : make_click_tab(tabs.tabs.front()));
                        });
                });
        });
}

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

namespace {

// Largest entry of a {size: value} dictionary, or nullptr.
const rfl::Generic*
largest_size_entry(const rfl::Object<rfl::Generic>& object)
{
    const rfl::Generic* best = nullptr;
    long best_size = -1;
    for(const auto& [key, value] : object) {
        char* end = nullptr;
        const long size = std::strtol(key.c_str(), &end, 10);
        if(end == key.c_str() || *end != '\0') continue;
        if(size > best_size) {
            best_size = size;
            best = &value;
        }
    }
    return best;
}

std::optional<std::string>
icon_path(const rfl::Generic& path)
{
    if(auto s = path.to_string(); s) return *s;
    if(auto object = path.to_object(); object) {
        if(const auto* entry = largest_size_entry(*object)) {
            if(auto s = entry->to_string(); s) return *s;
        }
    }
    return std::nullopt;
}

// {width, height, data: [r, g, b, a, ...]} as made by the JavaScript shim.
std::optional<WebExtensionsRuntime::ActionIcon>
icon_pixels(const rfl::Generic& image)
{
    auto object = image.to_object();
    if(!object) return std::nullopt;
    auto width = object->get("width").and_then([](const rfl::Generic& v) { return v.to_int(); });
    auto height = object->get("height").and_then([](const rfl::Generic& v) { return v.to_int(); });
    auto data = object->get("data").and_then([](const rfl::Generic& v) { return v.to_array(); });
    if(!width || !height || !data) return std::nullopt;
    constexpr int max_side = 512;
    if(*width <= 0 || *height <= 0 || *width > max_side || *height > max_side) return std::nullopt;
    const size_t expected = static_cast<size_t>(*width) * static_cast<size_t>(*height) * 4;
    if(data->size() != expected) return std::nullopt;

    WebExtensionsRuntime::ActionIcon icon;
    icon.width = *width;
    icon.height = *height;
    icon.rgba.reserve(expected);
    for(const auto& value : *data) {
        auto v = value.to_int();
        if(!v) return std::nullopt;
        icon.rgba.push_back(static_cast<uint8_t>(*v < 0 ? 0 : (*v > 255 ? 255 : *v)));
    }
    return icon;
}

} // namespace

void
ActionV2Impl::__setIcon(
    v2::Promise<void> promise,
    const v2::ActionSetIconDetails& details)
{
    std::optional<WebExtensionsRuntime::ActionIcon> icon;
    if(details.imageData) {
        icon = icon_pixels(*details.imageData);
        if(!icon) {
            promise.reject("Invalid imageData");
            return;
        }
    } else if(details.path) {
        auto path = icon_path(*details.path);
        if(!path) {
            promise.reject("Invalid path");
            return;
        }
        icon = WebExtensionsRuntime::ActionIcon{.path = *path, .width = 0, .height = 0, .rgba = {}};
    } else {
        promise.reject("Either path or imageData must be specified");
        return;
    }

    auto& icons = m_icons[promise.extension_id()];
    if(details.tabId) {
        icons.per_tab[*details.tabId] = std::move(*icon);
    } else {
        icons.global = std::move(*icon);
    }
    notify_changed(promise.extension_id());
    promise.resolve();
}

std::optional<WebExtensionsRuntime::ActionIcon>
ActionV2Impl::icon_for(const std::string& extension_id, std::optional<int64_t> tab_id) const
{
    auto it = m_icons.find(extension_id);
    if(it == m_icons.end()) return std::nullopt;
    if(tab_id) {
        if(auto t = it->second.per_tab.find(*tab_id); t != it->second.per_tab.end()) return t->second;
    }
    return it->second.global;
}

std::optional<std::string>
ActionV2Impl::popup_override_for(const std::string& extension_id, std::optional<int64_t> tab_id) const
{
    auto it = m_popups.find(extension_id);
    if(it == m_popups.end()) return std::nullopt;
    if(tab_id) {
        if(auto t = it->second.per_tab.find(*tab_id); t != it->second.per_tab.end()) return t->second;
    }
    return it->second.global;
}

void
ActionV2Impl::setPopup(
    v2::Promise<void> promise,
    const v2::ActionPopupDetails& details)
{
    if(!details.popup) {
        promise.reject("setPopup: popup is required");
        return;
    }
    std::string popup = *details.popup;
    if(!popup.empty() && popup.find("://") == std::string::npos) {
        // Relative to the extension: "popup.html" or "/popup.html".
        auto world = m_profile_world.lock();
        auto* runtime = world ? world->runtime() : nullptr;
        auto extension = runtime
            ? runtime->extension_for_id(orion::ExtensionId(promise.extension_id())) : nullptr;
        if(!extension) {
            promise.reject("Unknown extension");
            return;
        }
        while(!popup.empty() && popup.front() == '/') popup.erase(0, 1);
        popup = extension->resources().scheme() + "://" + promise.extension_id() + "/" + popup;
    }
    // shortcut: the popup page of a dynamic popup is not given the "popup"
    // view type script (only the manifest default_popup is); upgrade if an
    // extension needs window views of type popup.
    auto& popups = m_popups[promise.extension_id()];
    if(details.tabId) {
        popups.per_tab[*details.tabId] = std::move(popup);
    } else {
        popups.global = std::move(popup);
    }
    notify_changed(promise.extension_id());
    promise.resolve();
}

void
ActionV2Impl::getPopup(
    v2::Promise<std::string> promise,
    const v2::ActionTabDetails& details)
{
    std::optional<int64_t> tab_id;
    if(details.tabId) tab_id = *details.tabId;
    if(auto popup = popup_override_for(promise.extension_id(), tab_id)) {
        promise.resolve(*popup);
        return;
    }
    auto world = m_profile_world.lock();
    auto* runtime = world ? world->runtime() : nullptr;
    auto extension = runtime
        ? runtime->extension_for_id(orion::ExtensionId(promise.extension_id())) : nullptr;
    promise.resolve(extension ? extension->default_popup_uri().value_or("") : "");
}

std::string
ActionV2Impl::script_source_for_extension(WebExtension*)
{
    return R"v2action(
(function(){
    const implementations = window.__webextensions_v2_implementations__ =
        window.__webextensions_v2_implementations__ || {};
    // ImageData keeps width, height and data on its prototype, so
    // JSON.stringify sends {}. Copy them into a plain object.
    const plainImage = (image) => {
        if(!image || typeof image !== "object") return null;
        if(typeof image.width !== "number" || typeof image.height !== "number" || !image.data) return null;
        return {width: image.width, height: image.height, data: Array.from(image.data)};
    };
    implementations["Action.setIcon"] = (context) => {
        const details = Object.assign({}, context.args.details || {});
        if(details.imageData !== undefined && details.imageData !== null) {
            let image = plainImage(details.imageData);
            if(!image && typeof details.imageData === "object") {
                // {size: ImageData}: use the largest size.
                const sizes = Object.keys(details.imageData)
                    .filter((key) => /^[0-9]+$/.test(key))
                    .sort((a, b) => Number(b) - Number(a));
                for(const size of sizes) {
                    image = plainImage(details.imageData[size]);
                    if(image) break;
                }
            }
            if(!image) return Promise.reject(new Error("Invalid imageData"));
            details.imageData = image;
        } else {
            delete details.imageData;
        }
        return context.invokeNative("__setIcon", {details});
    };
})();
)v2action";
}

} // namespace WebExtensions
