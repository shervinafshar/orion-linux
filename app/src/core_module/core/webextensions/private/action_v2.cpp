#include <core/webextensions/private/action_v2.h>
#include <core/webextensions/runtime_impl.h>

namespace WebExtensions {

namespace {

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
ActionV2Impl::setBadgeBackgroundColor(
    v2::Promise<void> promise,
    const v2::ActionBadgeBackgroundColorDetails&)
{
    promise.resolve();
}

void
ActionV2Impl::setBadgeText(
    v2::Promise<void> promise,
    const v2::ActionBadgeTextDetails&)
{
    promise.resolve();
}

void
ActionV2Impl::setIcon(
    v2::Promise<void> promise,
    const v2::ActionSetIconDetails&)
{
    promise.resolve();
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

} // namespace WebExtensions
