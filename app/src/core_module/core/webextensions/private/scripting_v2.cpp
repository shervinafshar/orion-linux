#include <core/webextensions/private/scripting_v2.h>
#include <core/webextensions/runtime_impl.h>
#include <core/webextensions/registered_content_scripts.h>

#include <rfl/json.hpp>

#include <algorithm>
#include <functional>

namespace WebExtensions {

namespace {

std::optional<std::string>
resource_text(const WebExtension& extension, std::string path, std::string& error)
{
    while(!path.empty() && path.front() == '/') path.erase(0, 1);
    auto data = extension.resources().data_for_path(path);
    if(!data || !data->data) {
        error = "Could not load file: '" + path + "'.";
        return std::nullopt;
    }
    return std::string(reinterpret_cast<const char*>(data->data), data->datalen);
}

std::string
css_key(const std::string& extension_id, const std::string& css)
{
    return extension_id + ":" + std::to_string(std::hash<std::string>{}(css));
}

} // namespace

void
ScriptingV2Impl::set_profile_world(std::weak_ptr<orion::bridge::ProfileWorld> profile_world)
{
    m_profile_world = profile_world;
}

std::optional<ScriptingV2Impl::Target>
ScriptingV2Impl::resolve_target(
    const std::string& extension_id, const v2::ScriptingInjectionTarget& target, std::string& error)
{
    auto* runtime = static_cast<WebExtensionsRuntimeImpl*>(this);
    auto world = m_profile_world.lock();
    auto extension = runtime->extension_for_id(orion::ExtensionId(extension_id));
    if(!world || !extension) {
        error = "Extension is not available.";
        return std::nullopt;
    }
    if(target.frameIds) {
        for(const int frame_id : *target.frameIds) {
            if(frame_id != 0) {
                // Only the main frame is reachable from the host.
                error = "No frame with id " + std::to_string(frame_id) + " in tab with id "
                    + std::to_string(target.tabId) + ".";
                return std::nullopt;
            }
        }
    }
    auto web_view = world->web_view_for_tab(target.tabId);
    if(!web_view) {
        error = "No tab with id: " + std::to_string(target.tabId) + ".";
        return std::nullopt;
    }
    const std::string url = web_view->web_view_uri();
    if(runtime->compat_mode_for_url(url)) {
        error = "Cannot access contents of the page. Compatibility Mode is on for this website.";
        return std::nullopt;
    }
    bool allowed = extension->can_access_url(url);
    if(!allowed) {
        // activeTab: Chrome grants it on a user gesture; Orion has no gesture
        // tracking yet, so it covers the window's active tab.
        const auto permissions = extension->permissions();
        const bool active_tab = std::find(permissions.begin(), permissions.end(), "activeTab") != permissions.end();
        const auto scheme_end = url.find(':');
        const std::string scheme = scheme_end == std::string::npos ? "" : url.substr(0, scheme_end);
        allowed = active_tab && (scheme == "http" || scheme == "https" || scheme == "file")
            && web_view->web_view_active_tab_id() == web_view->web_view_tab_id();
    }
    if(!allowed) {
        error = "Cannot access contents of the page. Extension manifest must request permission to access the respective host.";
        return std::nullopt;
    }
    return Target{.web_view = web_view, .extension = extension};
}

void
ScriptingV2Impl::__executeScript(
    v2::Promise<std::vector<v2::ScriptingInjectionResult>> promise,
    const v2::ScriptingScriptInjection& injection,
    const std::string* func)
{
    std::string error;
    auto target = resolve_target(promise.extension_id(), injection.target, error);
    if(!target) {
        promise.reject(error);
        return;
    }
    const bool has_files = injection.files && !injection.files->empty();
    if(static_cast<bool>(func) == has_files) {
        promise.reject("Exactly one of 'func' and 'files' must be specified.");
        return;
    }

    std::string source;
    if(func) {
        const std::string args = injection.args ? rfl::json::write(*injection.args) : "[]";
        source = "return (" + *func + ").apply(null, " + args + ");";
    } else {
        // Chrome reports the completion value of the last file.
        for(const auto& path : *injection.files) {
            auto text = resource_text(*target->extension, path, error);
            if(!text) {
                promise.reject(error);
                return;
            }
            source += *text + "\n;\n";
        }
    }

    const bool main_world = injection.world && *injection.world == "MAIN";
    const std::string world = main_world
        ? std::string()
        : WebExtensionsRuntimeImpl::isolated_world_name(target->extension->extension_id());
    const int tab_id = injection.target.tabId;
    auto web_view = target->web_view;
    auto run = [promise, web_view, source, world, func_mode = static_cast<bool>(func), tab_id]() {
        web_view->web_view_run_javascript(source, func_mode, world,
            [promise, tab_id](bool ok, const std::string& json_or_error) {
                if(!ok) {
                    promise.reject(json_or_error);
                    return;
                }
                v2::ScriptingInjectionResultStorage storage{
                    .documentId = "orion-tab-" + std::to_string(tab_id),
                    .frameId = 0,
                    .result = std::nullopt,
                    .error = std::nullopt,
                };
                if(!json_or_error.empty()) {
                    if(auto value = rfl::json::read<rfl::Generic>(json_or_error)) storage.result = *value;
                }
                promise.resolve(std::vector<v2::ScriptingInjectionResult>{v2::from_storage(storage)});
            });
    };
    if(main_world) {
        run();
        return;
    }
    auto* runtime = static_cast<WebExtensionsRuntimeImpl*>(this);
    web_view->web_view_run_javascript(runtime->isolated_world_bootstrap(*target->extension), false, world,
        [run, promise](bool ok, const std::string& error_message) {
            if(!ok) {
                promise.reject("Could not prepare the content script world: " + error_message);
                return;
            }
            run();
        });
}

void
ScriptingV2Impl::tabs_execute_script(
    v2::Promise<std::vector<rfl::Generic>> promise, const int* tab_id, const v2::TabsInjectDetails& details)
{
    // shortcut: only the main frame; allFrames, matchAboutBlank and runAt are
    // ignored (code runs when called). Upgrade with a frame-aware host call.
    if(details.frameId && *details.frameId != 0) {
        promise.reject("tabs.executeScript: only the main frame (frameId 0) is supported");
        return;
    }
    if(static_cast<bool>(details.code) == static_cast<bool>(details.file)) {
        promise.reject("Exactly one of 'code' and 'file' must be specified.");
        return;
    }
    int id = 0;
    if(tab_id) {
        id = *tab_id;
    } else if(auto bridge = promise.webview().lock(); bridge && bridge->web_view_active_tab_id()) {
        id = static_cast<int>(*bridge->web_view_active_tab_id());
    } else {
        promise.reject("tabs.executeScript: no tab to script");
        return;
    }
    std::string error;
    const v2::ScriptingInjectionTarget injection_target{id};
    auto target = resolve_target(promise.extension_id(), injection_target, error);
    if(!target) {
        promise.reject(error);
        return;
    }
    std::string source;
    if(details.code) {
        source = *details.code;
    } else {
        auto text = resource_text(*target->extension, *details.file, error);
        if(!text) {
            promise.reject(error);
            return;
        }
        source = *text;
    }
    const std::string world = WebExtensionsRuntimeImpl::isolated_world_name(target->extension->extension_id());
    auto web_view = target->web_view;
    auto* runtime = static_cast<WebExtensionsRuntimeImpl*>(this);
    web_view->web_view_run_javascript(runtime->isolated_world_bootstrap(*target->extension), false, world,
        [promise, web_view, source, world](bool ok, const std::string& message) {
            if(!ok) {
                promise.reject("Could not prepare the content script world: " + message);
                return;
            }
            web_view->web_view_run_javascript(source, false, world,
                [promise](bool ok, const std::string& json_or_error) {
                    if(!ok) {
                        promise.reject(json_or_error);
                        return;
                    }
                    rfl::Generic result;
                    if(!json_or_error.empty()) {
                        if(auto value = rfl::json::read<rfl::Generic>(json_or_error)) result = *value;
                    }
                    promise.resolve(std::vector<rfl::Generic>{result});
                });
        });
}

void
ScriptingV2Impl::tabs_inject_css(
    v2::Promise<void> promise, const int* tab_id, const std::string* code, const std::string* file, bool remove)
{
    if(static_cast<bool>(code) == static_cast<bool>(file)) {
        promise.reject("Exactly one of 'code' and 'file' must be specified.");
        return;
    }
    int id = 0;
    if(tab_id) {
        id = *tab_id;
    } else if(auto bridge = promise.webview().lock(); bridge && bridge->web_view_active_tab_id()) {
        id = static_cast<int>(*bridge->web_view_active_tab_id());
    } else {
        promise.reject("tabs.insertCSS: no tab to style");
        return;
    }
    const v2::ScriptingInjectionTarget target{id};
    std::vector<std::string> files;
    if(file) files.push_back(*file);
    const v2::ScriptingCSSInjection injection{.css = code, .files = file ? &files : nullptr, .target = target};
    if(remove) removeCSS(promise, injection);
    else insertCSS(promise, injection);
}

std::optional<std::string>
ScriptingV2Impl::css_source(
    const WebExtension& extension, const v2::ScriptingCSSInjection& injection, std::string& error)
{
    const bool has_files = injection.files && !injection.files->empty();
    if(static_cast<bool>(injection.css) == has_files) {
        error = "Exactly one of 'css' and 'files' must be specified.";
        return std::nullopt;
    }
    if(injection.css) return *injection.css;
    std::string css;
    for(const auto& path : *injection.files) {
        auto text = resource_text(extension, path, error);
        if(!text) return std::nullopt;
        css += *text + "\n";
    }
    return css;
}

void
ScriptingV2Impl::insertCSS(v2::Promise<void> promise, const v2::ScriptingCSSInjection& injection)
{
    std::string error;
    auto target = resolve_target(promise.extension_id(), injection.target, error);
    std::optional<std::string> css;
    if(target) css = css_source(*target->extension, injection, error);
    if(!target || !css) {
        promise.reject(error);
        return;
    }
    // A <style> element tagged with a key, so removeCSS finds the same text.
    // origin "USER" is treated as author CSS.
    const std::string source =
        "const style = document.createElement('style');"
        "style.setAttribute('data-orion-extension-css', " + rfl::json::write(css_key(promise.extension_id(), *css)) + ");"
        "style.textContent = " + rfl::json::write(*css) + ";"
        "(document.head || document.documentElement).appendChild(style);";
    target->web_view->web_view_run_javascript(source, true,
        WebExtensionsRuntimeImpl::isolated_world_name(target->extension->extension_id()),
        [promise](bool ok, const std::string& message) {
            if(ok) promise.resolve();
            else promise.reject(message);
        });
}

void
ScriptingV2Impl::removeCSS(v2::Promise<void> promise, const v2::ScriptingCSSInjection& injection)
{
    std::string error;
    auto target = resolve_target(promise.extension_id(), injection.target, error);
    std::optional<std::string> css;
    if(target) css = css_source(*target->extension, injection, error);
    if(!target || !css) {
        promise.reject(error);
        return;
    }
    const std::string source =
        "const key = " + rfl::json::write(css_key(promise.extension_id(), *css)) + ";"
        "for (const style of document.querySelectorAll('style[data-orion-extension-css]')) {"
        "  if (style.getAttribute('data-orion-extension-css') === key) style.remove();"
        "}";
    target->web_view->web_view_run_javascript(source, true,
        WebExtensionsRuntimeImpl::isolated_world_name(target->extension->extension_id()),
        [promise](bool ok, const std::string& message) {
            if(ok) promise.resolve();
            else promise.reject(message);
        });
}

namespace {

using Script = RegisteredContentScripts::Script;

// Fields given in update replace those of current; for register, current
// starts empty.
std::optional<std::string>
apply_fields(const v2::ScriptingRegisteredContentScript& from, const WebExtension& extension, Script* script)
{
    if(from.matches) script->matches = *from.matches;
    if(from.excludeMatches) script->exclude_matches = *from.excludeMatches;
    if(from.js) script->js = *from.js;
    if(from.css) script->css = *from.css;
    if(from.allFrames) script->all_frames = *from.allFrames;
    if(from.runAt) script->run_at = *from.runAt;
    if(from.world) script->world = *from.world;
    if(from.persistAcrossSessions) script->persist_across_sessions = *from.persistAcrossSessions;
    if(script->matches.empty()) return "Script with ID '" + script->id + "' must specify 'matches'.";
    if(script->js.empty() && script->css.empty()) return "Script with ID '" + script->id + "' must specify at least one js or css file.";
    for(const auto* files : {&script->js, &script->css}) {
        for(std::string path : *files) {
            while(!path.empty() && path.front() == '/') path.erase(0, 1);
            if(!extension.resources().data_for_path(path)) return "Could not load file: '" + path + "'.";
        }
    }
    return std::nullopt;
}

v2::ScriptingRegisteredContentScriptStorage
to_storage(const Script& script)
{
    return v2::ScriptingRegisteredContentScriptStorage{
        .id = script.id,
        .matches = script.matches,
        .excludeMatches = script.exclude_matches,
        .css = script.css,
        .js = script.js,
        .allFrames = script.all_frames,
        .matchOriginAsFallback = std::nullopt,
        .runAt = script.run_at.value_or("document_idle"),
        .persistAcrossSessions = script.persist_across_sessions,
        .world = script.world.value_or("ISOLATED"),
        .cssOrigin = std::nullopt,
    };
}

bool
selected(const v2::ScriptingContentScriptFilter* filter, const std::string& id)
{
    return !filter || !filter->ids || std::find(filter->ids->begin(), filter->ids->end(), id) != filter->ids->end();
}

} // namespace

void
ScriptingV2Impl::registerContentScripts(
    v2::Promise<void> promise, const std::vector<v2::ScriptingRegisteredContentScript>& scripts)
{
    auto* runtime = static_cast<WebExtensionsRuntimeImpl*>(this);
    const std::string extension_id = promise.extension_id();
    auto extension = runtime->extension_for_id(orion::ExtensionId(extension_id));
    if(!extension) {
        promise.reject("Extension is not available.");
        return;
    }
    auto registered = RegisteredContentScripts::instance().get(extension_id);
    for(const auto& from : scripts) {
        if(from.id.empty() || from.id.front() == '_') {
            promise.reject("Content script's ID '" + from.id + "' must not be empty or start with '_'.");
            return;
        }
        if(std::any_of(registered.begin(), registered.end(), [&](const Script& s) { return s.id == from.id; })) {
            promise.reject("Duplicate script ID '" + from.id + "'");
            return;
        }
        Script script;
        script.id = from.id;
        if(auto error = apply_fields(from, *extension, &script)) {
            promise.reject(*error);
            return;
        }
        registered.push_back(std::move(script));
    }
    RegisteredContentScripts::instance().set(extension_id, std::move(registered));
    runtime->reconfigure_web_views(true);
    promise.resolve();
}

void
ScriptingV2Impl::getRegisteredContentScripts(
    v2::Promise<std::vector<v2::ScriptingRegisteredContentScript>> promise,
    const v2::ScriptingContentScriptFilter* filter)
{
    std::vector<v2::ScriptingRegisteredContentScriptStorage> storage;
    for(const auto& script : RegisteredContentScripts::instance().get(promise.extension_id())) {
        if(selected(filter, script.id)) storage.push_back(to_storage(script));
    }
    std::vector<v2::ScriptingRegisteredContentScript> views;
    for(const auto& item : storage) views.push_back(v2::from_storage(item));
    promise.resolve(views);
}

void
ScriptingV2Impl::unregisterContentScripts(v2::Promise<void> promise, const v2::ScriptingContentScriptFilter* filter)
{
    const std::string extension_id = promise.extension_id();
    auto registered = RegisteredContentScripts::instance().get(extension_id);
    if(filter && filter->ids) {
        for(const auto& id : *filter->ids) {
            if(std::none_of(registered.begin(), registered.end(), [&](const Script& s) { return s.id == id; })) {
                promise.reject("Nonexistent script ID '" + id + "'");
                return;
            }
        }
    }
    std::erase_if(registered, [filter](const Script& s) { return selected(filter, s.id); });
    RegisteredContentScripts::instance().set(extension_id, std::move(registered));
    static_cast<WebExtensionsRuntimeImpl*>(this)->reconfigure_web_views(true);
    promise.resolve();
}

void
ScriptingV2Impl::updateContentScripts(
    v2::Promise<void> promise, const std::vector<v2::ScriptingRegisteredContentScript>& scripts)
{
    auto* runtime = static_cast<WebExtensionsRuntimeImpl*>(this);
    const std::string extension_id = promise.extension_id();
    auto extension = runtime->extension_for_id(orion::ExtensionId(extension_id));
    if(!extension) {
        promise.reject("Extension is not available.");
        return;
    }
    auto registered = RegisteredContentScripts::instance().get(extension_id);
    for(const auto& from : scripts) {
        auto it = std::find_if(registered.begin(), registered.end(), [&](const Script& s) { return s.id == from.id; });
        if(it == registered.end()) {
            promise.reject("Script with ID '" + from.id + "' does not exist or is not fully registered");
            return;
        }
        if(auto error = apply_fields(from, *extension, &*it)) {
            promise.reject(*error);
            return;
        }
    }
    RegisteredContentScripts::instance().set(extension_id, std::move(registered));
    runtime->reconfigure_web_views(true);
    promise.resolve();
}

std::string
ScriptingV2Impl::script_source_for_extension(WebExtension*)
{
    return R"v2scripting(
(function(){
    const implementations = window.__webextensions_v2_implementations__ =
        window.__webextensions_v2_implementations__ || {};
    // JSON.stringify drops functions: send func as its source text.
    implementations["Scripting.executeScript"] = (context) => {
        const injection = Object.assign({}, context.args.injection || {});
        const func = injection.func;
        delete injection.func;
        if(func !== undefined && typeof func !== "function") {
            return Promise.reject(new TypeError("'func' must be a function"));
        }
        return context.invokeNative("__executeScript",
            func ? {injection, func: func.toString()} : {injection});
    };
})();
)v2scripting";
}

void
ContentScriptsImpl::__register(
    v2::Promise<void> promise, const v2::ScriptingRegisteredContentScript& from)
{
    auto* runtime = static_cast<WebExtensionsRuntimeImpl*>(this);
    const std::string extension_id = promise.extension_id();
    if(!runtime->extension_for_id(orion::ExtensionId(extension_id))) {
        promise.reject("Extension is not available.");
        return;
    }
    Script script;
    script.id = from.id;
    if(from.matches) script.matches = *from.matches;
    if(from.excludeMatches) script.exclude_matches = *from.excludeMatches;
    if(from.js) script.js = *from.js;
    if(from.css) script.css = *from.css;
    if(from.allFrames) script.all_frames = *from.allFrames;
    if(from.runAt) script.run_at = *from.runAt;
    if(from.world) script.world = *from.world;
    script.persist_across_sessions = false;
    if(script.id.empty() || script.matches.empty() || (script.js.empty() && script.css.empty())) {
        promise.reject("contentScripts.register needs matches and at least one js or css entry.");
        return;
    }
    auto registered = RegisteredContentScripts::instance().get(extension_id);
    registered.push_back(std::move(script));
    RegisteredContentScripts::instance().set(extension_id, std::move(registered));
    runtime->reconfigure_web_views(true);
    promise.resolve();
}

void
ContentScriptsImpl::__unregister(v2::Promise<void> promise, const std::string& id)
{
    const std::string extension_id = promise.extension_id();
    auto registered = RegisteredContentScripts::instance().get(extension_id);
    std::erase_if(registered, [&id](const Script& s) { return s.id == id; });
    RegisteredContentScripts::instance().set(extension_id, std::move(registered));
    static_cast<WebExtensionsRuntimeImpl*>(this)->reconfigure_web_views(true);
    promise.resolve();
}

std::string
ContentScriptsImpl::script_source_for_extension(WebExtension*)
{
    return R"v2contentscripts(
(function(){
    const implementations = window.__webextensions_v2_implementations__ =
        window.__webextensions_v2_implementations__ || {};
    // Entries are {code} or {file}; the host takes strings, code behind a prefix.
    const entries = (list) => (list || []).map((entry) =>
        typeof entry.code === "string" ? "orion-inline-code:" + entry.code : entry.file);
    implementations["ContentScripts.register"] = (context) => {
        const options = context.args.options || {};
        const id = "cs-" + Math.random().toString(36).slice(2) + Date.now().toString(36);
        const script = {
            id,
            matches: options.matches,
            excludeMatches: options.excludeMatches,
            js: entries(options.js),
            css: entries(options.css),
            allFrames: Boolean(options.allFrames),
            runAt: options.runAt,
            world: options.world,
        };
        return context.invokeNative("__register", {script}).then(() => ({
            unregister: () => context.invokeNative("__unregister", {id}),
        }));
    };
})();
)v2contentscripts";
}

} // namespace WebExtensions
