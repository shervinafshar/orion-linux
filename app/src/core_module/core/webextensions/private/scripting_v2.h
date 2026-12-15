#pragma once

#include <memory>
#include <string>

#include <core/core_api.h>

namespace WebExtensions {

class WebExtension;

// scripting.executeScript / insertCSS / removeCSS for the main frame of a
// tab. Code runs in the extension's isolated world (the content script
// world, where the extension API is installed on demand) or in the page's
// main world. Access needs host permission for the tab's URL, or activeTab
// for the active tab. registerContentScripts and friends keep scripts in
// RegisteredContentScripts and configure open tabs again.
class ScriptingV2Impl : public v2::ScriptingV2 {
public:
    void set_profile_world(std::weak_ptr<orion::bridge::ProfileWorld> profile_world);
    static std::string script_source_for_extension(WebExtension* extension);

    void __executeScript(
        v2::Promise<std::vector<v2::ScriptingInjectionResult>> promise,
        const v2::ScriptingScriptInjection& injection,
        const std::string* func) override;
    // The MV2 tabs.executeScript / insertCSS / removeCSS: one tab (the
    // calling window's active tab when tabId is null), main frame only.
    void tabs_execute_script(
        v2::Promise<std::vector<rfl::Generic>> promise, const int* tab_id, const v2::TabsInjectDetails& details);
    void tabs_inject_css(
        v2::Promise<void> promise, const int* tab_id, const std::string* code, const std::string* file, bool remove);
    void insertCSS(v2::Promise<void> promise, const v2::ScriptingCSSInjection& injection) override;
    void removeCSS(v2::Promise<void> promise, const v2::ScriptingCSSInjection& injection) override;
    void registerContentScripts(
        v2::Promise<void> promise, const std::vector<v2::ScriptingRegisteredContentScript>& scripts) override;
    void getRegisteredContentScripts(
        v2::Promise<std::vector<v2::ScriptingRegisteredContentScript>> promise,
        const v2::ScriptingContentScriptFilter* filter) override;
    void unregisterContentScripts(v2::Promise<void> promise, const v2::ScriptingContentScriptFilter* filter) override;
    void updateContentScripts(
        v2::Promise<void> promise, const std::vector<v2::ScriptingRegisteredContentScript>& scripts) override;

private:
    struct Target {
        std::shared_ptr<orion::bridge::WebViewBridge> web_view;
        std::shared_ptr<WebExtension> extension;
    };
    // The tab's web view if the extension may script it; else error is set.
    std::optional<Target> resolve_target(
        const std::string& extension_id, const v2::ScriptingInjectionTarget& target, std::string& error);
    std::optional<std::string> css_source(
        const WebExtension& extension, const v2::ScriptingCSSInjection& injection, std::string& error);

    std::weak_ptr<orion::bridge::ProfileWorld> m_profile_world;
};

// Firefox contentScripts.register, kept in the same registry as
// scripting.registerContentScripts (never persisted).
class ContentScriptsImpl : public v2::ContentScriptsV2 {
public:
    static std::string script_source_for_extension(WebExtension* extension);

    void __register(
        v2::Promise<void> promise, const v2::ScriptingRegisteredContentScript& script) override;
    void __unregister(v2::Promise<void> promise, const std::string& id) override;
};

} // namespace WebExtensions
