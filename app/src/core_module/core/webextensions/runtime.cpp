#define ENABLE_VERBOSE_LOGS 0

#include <core/core_api.h>
#include <core/settings.h>
#include <common/src/coroutine.h>
#include <common/src/dispatch.h>
#include <common/src/log.h>
#include <common/src/uri.h>
#include <common/src/memory.h>
#include <core/webextensions/runtime.h>
#include <core/webextensions/extension.h>
#include <core/webextensions/repository.h>
#include <core/webextensions/registered_content_scripts.h>
#include <core/webextensions/runtime_impl.h>
#include <core/webextensions/private/runtime.h>
#include <core/webextensions/web_view.h>
#include <core/webkit_bridge/API/bridge.h>
#include <rfl/json.hpp>

#include <algorithm>
#include <cassert>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>

using namespace orion;

namespace WebExtensions {

struct NativeCallMessage {
    std::optional<int> version;
    rfl::Rename<"class", std::string> clazz;
    std::string function;
    std::string arguments;
    int promise = 0;
    std::optional<std::string> frame;
    // Reported by content scripts (frame_sender_shim).
    std::optional<int> frame_id;
    std::optional<int> parent_frame_id;
    std::optional<std::string> frame_url;
};

struct NativeEventMessage {
    std::optional<int> version;
    rfl::Rename<"class", std::string> clazz;
    std::string event;
    std::string command;
    std::optional<std::string> arguments;
    int listener = 0;
    std::optional<std::string> frame;
};

namespace {

std::string
content_script_world(const orion::ExtensionId& extension_id)
{
    return "WebExtensionContentScript:" + extension_id.value;
}

constexpr const char* kFrameWorldPrefix = "orion-frame:";
// Frame channel of an extension's content script frames; the "orion-frame:"
// start makes the host queue calls for the frame (see web_view_call).
constexpr const char* kContentFrameWorldPrefix = "orion-frame:cs:";

// For a frame channel context the script world is "orion-frame:<ext>:" and
// the message names its frame; the world then addresses that frame's queue.
bool
frame_script_world(const std::string& base, const std::optional<std::string>& frame, std::string& world)
{
    world = base;
    if(base.compare(0, 12, kFrameWorldPrefix) != 0) return true;
    if(!frame || frame->empty() || frame->size() > 64) return false;
    for(unsigned char c : *frame) {
        if(!std::isalnum(c)) return false;
    }
    world += *frame;
    return true;
}

std::string
content_frame_world_prefix_impl(const std::string& extension_id)
{
    return std::string(kContentFrameWorldPrefix) + extension_id + ":";
}

std::string
content_script_handler_name(const char* prefix, const orion::ExtensionId& extension_id)
{
    std::string result = prefix;
    result += '_';
    for(unsigned char character : extension_id.value) {
        result += std::isalnum(character) ? static_cast<char>(character) : '_';
    }
    return result;
}

const char*
security_profile_name(v2::SecurityProfile security_profile)
{
    switch(security_profile) {
        case v2::SecurityProfile::BackgroundScript: return "BackgroundScript";
        case v2::SecurityProfile::ExtensionPage: return "ExtensionPage";
        case v2::SecurityProfile::ContentScript: return "ContentScript";
    }
    return "ExtensionPage";
}

std::string
profile_handler_name(const char* prefix, v2::SecurityProfile security_profile)
{
    return std::string(prefix) + security_profile_name(security_profile);
}

// The host of a website setting key or URL authority, without a port.
std::string
site_host(std::string authority)
{
    const auto colon = authority.rfind(':');
    if(colon != std::string::npos && authority.find(']') == std::string::npos
        && authority.find_first_not_of("0123456789", colon + 1) == std::string::npos) {
        authority.erase(colon);
    }
    return authority;
}

const std::string compat_mode_key_prefix = "settings::website::specific::";

// Website of a per-website setting key ("<prefix><website>::<name>").
std::optional<std::string>
website_of_setting_key(const std::string& key)
{
    const auto delimiter = key.rfind("::");
    if(key.compare(0, compat_mode_key_prefix.size(), compat_mode_key_prefix) != 0
        || delimiter == std::string::npos || delimiter <= compat_mode_key_prefix.size()) {
        return std::nullopt;
    }
    return key.substr(
        compat_mode_key_prefix.size(), delimiter - compat_mode_key_prefix.size());
}

std::vector<std::string>
content_script_match_patterns(const std::vector<std::string>& matches)
{
    std::vector<std::string> result;
    for(const auto& match : matches) {
        if(match == "<all_urls>") {
            result.push_back("*://*/*");
            result.push_back("file://*/*");
            result.push_back("ftp://*/*");
        } else {
            result.push_back(match);
        }
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

// Code given to contentScripts.register is kept in the script's file list
// behind this prefix; `path` then becomes a name for the source URL.
std::optional<std::string>
content_script_resource(const WebExtension& extension, std::string& path)
{
    if(path.rfind(kInlineCodePrefix, 0) == 0) {
        std::string code = path.substr(std::strlen(kInlineCodePrefix));
        path = "contentScripts.register";
        return code;
    }
    auto resource = extension.resources().data_for_path(path);
    if(!resource) {
        orion::log_warning(
            "WebExtensions: content script resource not found for %s: %s",
            extension.extension_id().value.c_str(), path.c_str());
        return std::nullopt;
    }
    return std::string(reinterpret_cast<const char*>(resource->data), resource->datalen);
}

std::string
content_script_source_uri(const WebExtension& extension, const std::string& path)
{
    std::string normalized_path = path;
    while(!normalized_path.empty() && normalized_path.front() == '/') {
        normalized_path.erase(normalized_path.begin());
    }
    return extension.resources().scheme() + "://" + extension.extension_id().value + "/" + normalized_path;
}

std::string
javascript_content_script_source(
    const WebExtension& extension, const std::string& path, const std::string& source)
{
    return source + "\n//# sourceURL=" + content_script_source_uri(extension, path) + "\n";
}

std::string
css_content_script_source(
    const WebExtension& extension, const std::string& path, const std::string& source)
{
    return "(function(){const style=document.createElement(\"style\");"
        "style.textContent=" + rfl::json::write(source) + ";"
        "const target=document.head||document.documentElement;"
        "if(target)target.appendChild(style);})();\n//# sourceURL="
        + content_script_source_uri(extension, path) + "\n";
}

bool
uses_main_world(const WebExtensionContentScript& content_script)
{
    return content_script.world.value_or("ISOLATED") == "MAIN";
}

orion::WebViewScriptInjectionTime
content_script_injection_time(const WebExtensionContentScript& content_script)
{
    return content_script.run_at.value_or("document_idle") == "document_start"
        ? orion::WebViewScriptInjectionTime::document_start
        : orion::WebViewScriptInjectionTime::document_end;
}

orion::WebViewScriptFrames
content_script_frames(const WebExtensionContentScript& content_script)
{
    return content_script.all_frames
        ? orion::WebViewScriptFrames::all_frames
        : orion::WebViewScriptFrames::top_frame;
}

std::string
content_script_bridge_configuration(
    const std::string& native_call_handler, const std::string& native_event_handler)
{
    return "window.__webextensions_native_call_handler__="
        + rfl::json::write(native_call_handler)
        + ";window.__webextensions_native_event_handler__="
        + rfl::json::write(native_event_handler) + ";";
}

// Content scripts such as Return YouTube Dislike append
// <script src="<extension URL>"> to the page to run a web accessible file in
// the page's own world. WebKit applies the page's Content Security Policy to
// that load, and fires neither load nor error when it refuses, so the script
// never runs and the extension waits forever. Firefox exempts these loads.
// This shim (installed in the content script world) catches such a script
// element before it is inserted and asks the UI process to run the file in
// the page world, which user-script evaluation does without the page CSP,
// then fires load (or error) on the element.
// shortcut: main frame only (web_view_run_javascript has no frame target),
// and the file runs when the element is appended, not in document order
// with other scripts; upgrade with a frame-aware host call.
std::string
page_script_shim(const std::string& prefix, const std::string& handler)
{
    return "(function(){if(window.__orionPageScripts)return;"
        "const prefix=" + rfl::json::write(prefix) + ",handler=" + rfl::json::write(handler) + ";"
        "const pending=new Map();let next=1;"
        "window.__orionPageScripts={done(id,ok){const node=pending.get(id);if(!node)return;"
        "pending.delete(id);node.dispatchEvent(new Event(ok?\"load\":\"error\"));}};"
        "const intercept=function(node){"
        "if(!(node instanceof HTMLScriptElement)||node.__orionPageScript)return false;"
        "const src=node.src;if(!src||src.indexOf(prefix)!==0)return false;"
        "node.__orionPageScript=true;const id=next++;pending.set(id,node);"
        "window.webkit.messageHandlers[handler].postMessage(JSON.stringify("
        "{id:id,path:src.slice(prefix.length).split(/[?#]/)[0]}));return true;};"
        "const wrap=function(proto,name,single){const original=proto[name];if(!original)return;"
        "proto[name]=function(...args){"
        "if(single){if(intercept(args[0]))return args[0];return original.apply(this,args);}"
        "return original.apply(this,args.filter(function(arg){return !intercept(arg);}));};};"
        "wrap(Node.prototype,\"appendChild\",true);wrap(Node.prototype,\"insertBefore\",true);"
        "wrap(Element.prototype,\"append\",false);wrap(Element.prototype,\"prepend\",false);"
        "})();";
}

struct PageScriptContext {
    std::weak_ptr<orion::bridge::WebViewBridge> web_view;
    std::shared_ptr<WebExtension> extension;
    std::string script_world;
};

struct PageScriptRequest {
    int id = 0;
    std::string path;
};

void
on_page_script_request(const std::string& message_json, void* user_data)
{
    const auto* context = static_cast<std::shared_ptr<PageScriptContext>*>(user_data)->get();
    auto web_view = context->web_view.lock();
    auto request = rfl::json::read<PageScriptRequest>(message_json);
    if(!web_view || !request) return;
    const auto id = request->id;
    const auto world = context->script_world;
    auto done = [web_view, world, id](bool ok) {
        web_view->web_view_run_javascript(
            "window.__orionPageScripts&&window.__orionPageScripts.done("
                + std::to_string(id) + "," + (ok ? "true" : "false") + ")",
            false, world, [](bool, const std::string&) {});
    };
    std::string path = request->path;
    while(!path.empty() && path.front() == '/') path.erase(path.begin());
    if(!is_web_accessible_resource(context->extension->resources().manifest(), path)) {
        orion::log_warning("WebExtensions: page script %s is not web accessible", path.c_str());
        done(false);
        return;
    }
    auto source = content_script_resource(*context->extension, path);
    if(!source) {
        done(false);
        return;
    }
    *source += "\n//# sourceURL=" + content_script_source_uri(*context->extension, path);
    web_view->web_view_run_javascript(*source, false, std::string(),
        [done](bool ok, const std::string&) { done(ok); });
}

// An extension document inside a web page (for example Vimium's help dialog
// iframe) is a frame the host cannot address with web_view_call, and the
// message handlers cannot tell which frame posted. So such a frame (its URL
// matches the extension's own scheme and id, and its parent is cross-origin)
// talks to three handlers whose names carry a per-web-view, per-extension
// secret that only this script knows: calls and events post to two of them,
// replies and events come back by long-polling the third (a reply handler
// answers the frame that asked). The page cannot read the frame's script, so
// it cannot reach the handlers; shortcut: the names are not hidden from
// the page by a separate world, only unguessable.
std::string
frame_channel_shim(const std::string& call, const std::string& event, const std::string& poll)
{
    const std::string calls = rfl::json::write(std::vector<std::string>{
        profile_handler_name("nativeCallBridge", v2::SecurityProfile::ExtensionPage),
        profile_handler_name("nativeCallBridge", v2::SecurityProfile::BackgroundScript)});
    const std::string events = rfl::json::write(std::vector<std::string>{
        profile_handler_name("nativeEventBridge", v2::SecurityProfile::ExtensionPage),
        profile_handler_name("nativeEventBridge", v2::SecurityProfile::BackgroundScript)});
    return "(function(){let cross=false;try{void window.parent.location.href;}catch(e){cross=true;}"
        "if(window===window.top||!cross||!window.webkit||!window.webkit.messageHandlers)return;"
        "const real=window.webkit.messageHandlers;"
        "const CALL=" + rfl::json::write(call) + ",EVENT=" + rfl::json::write(event) + ",POLL=" + rfl::json::write(poll) + ";"
        "if(!real[CALL]||!real[POLL])return;"
        "const fid=Array.from(crypto.getRandomValues(new Uint8Array(12)),function(b){return b.toString(16).padStart(2,\"0\");}).join(\"\");"
        "const route=new Map();" + calls + ".forEach(function(n){if(real[n])route.set(real[n],real[CALL]);});"
        + events + ".forEach(function(n){if(real[n])route.set(real[n],real[EVENT]);});"
        "const proto=Object.getPrototypeOf(real[CALL]);const post=proto.postMessage;"
        "proto.postMessage=function(text){const target=route.get(this);if(!target)return post.call(this,text);"
        "const p=JSON.parse(text);p.frame=fid;return post.call(target,JSON.stringify(p));};"
        "const poll=function(){post.call(real[POLL],JSON.stringify({frame:fid})).then(function(r){"
        "if(r){const m=JSON.parse(r);const b=m.b.indexOf(\"__bridge_v2__\")===0?window.__bridge_v2__:window.__bridge__;"
        "if(b){if(m.b.indexOf(\"handleNotify\")>=0)b.handleNotify(m.a);else b.handlePromise(m.a);}}poll();},"
        "function(){setTimeout(poll,1000);});};poll();})();";
}

// Content scripts in iframes. The UI process only knows the web view, and a
// script run in a web view can only be called into its main frame, so a child
// frame cannot get replies, events or tabs.sendMessage through the shared
// handlers. This shim, which runs in the extension's isolated world and so
// cannot be reached by the page, does three things in a child frame:
// - It gives the frame an id (0 in the top frame, otherwise a random positive
//   31-bit number kept for the life of the document) and adds the id, the
//   parent id and the URL to each call of the content script. parentFrameId
//   is 0 when the parent is the top frame and left out when the parent is
//   deeper (its id is not visible from here).
// - It tells the host when the frame's document starts and ends
//   (__frameAnnounce and __frameGone, handled in NativeBridgeContext), which
//   is how webNavigation.getAllFrames learns the frames of a tab.
// - It moves the frame's calls and events to a frame channel (see
//   frame_channel_shim): handlers whose names carry a per-web-view secret,
//   tagged with the frame id, and a long poll that brings back replies and
//   events for that frame only.
// In the top frame it only adds the id.
std::string
frame_sender_shim(
    const std::string& call_handler, const std::string& event_handler,
    const std::string& channel_call, const std::string& channel_event,
    const std::string& channel_poll)
{
    return "(function(){const real=window.webkit&&window.webkit.messageHandlers;const h=real&&real["
        + rfl::json::write(call_handler) + "];if(!h||window.__orionFrameShim)return;window.__orionFrameShim=true;"
        "const top=window===window.top;"
        "const fid=top?0:(crypto.getRandomValues(new Uint32Array(1))[0]%2147483646)+1;"
        "const pid=top?-1:(window.parent===window.top?0:undefined);"
        "const tag=String(fid);"
        "const CALL=" + rfl::json::write(channel_call) + ",EVENT=" + rfl::json::write(channel_event)
        + ",POLL=" + rfl::json::write(channel_poll) + ";"
        "const ch=!top&&real[CALL]&&real[EVENT]&&real[POLL];"
        "const route=new Map();"
        "if(ch){route.set(h,real[CALL]);const e=real[" + rfl::json::write(event_handler) + "];if(e)route.set(e,real[EVENT]);}"
        "const proto=Object.getPrototypeOf(h);const post=proto.postMessage;"
        "proto.postMessage=function(text){let t=text;"
        "if(this===h){try{const p=JSON.parse(text);p.frame_id=fid;if(pid!==undefined)p.parent_frame_id=pid;"
        "p.frame_url=window.location.href;t=JSON.stringify(p);}catch(e){}}"
        "const target=route.get(this);"
        "if(target){try{const p=JSON.parse(t);p.frame=tag;return post.call(target,JSON.stringify(p));}catch(e){}}"
        "return post.call(this,t);};"
        "if(!ch)return;"
        "const note=function(name){try{post.call(real[CALL],JSON.stringify({version:2,class:\"Runtime\",function:name,"
        "arguments:\"{}\",promise:0,frame:tag,frame_id:fid,"
        "parent_frame_id:pid,frame_url:window.location.href}));}catch(e){}};"
        "note(\"__frameAnnounce\");"
        "window.addEventListener(\"pagehide\",function(){note(\"__frameGone\");});"
        "const poll=function(){post.call(real[POLL],JSON.stringify({frame:tag})).then(function(r){"
        "if(r){const m=JSON.parse(r);const b=m.b.indexOf(\"__bridge_v2__\")===0?window.__bridge_v2__:window.__bridge__;"
        "if(b){if(m.b.indexOf(\"handleNotify\")>=0)b.handleNotify(m.a);else b.handlePromise(m.a);}}poll();},"
        "function(){setTimeout(poll,1000);});};poll();})();";
}

std::string
random_hex(size_t bytes)
{
    std::random_device device;
    static const char digits[] = "0123456789abcdef";
    std::string result;
    for(size_t i = 0; i < bytes; ++i) {
        const unsigned value = device() & 0xff;
        result += digits[value >> 4];
        result += digits[value & 15];
    }
    return result;
}

} // namespace

std::string
content_frame_world_prefix(const std::string& extension_id)
{
    return content_frame_world_prefix_impl(extension_id);
}

class NativeBridgeContext {
public:
    NativeBridgeContext(
        orion::bridge::WebViewBridge& web_view_bridge,
        const WebExtensionList& extensions,
        std::weak_ptr<orion::bridge::ProfileWorld> profile_world,
        std::string script_world = {},
        std::optional<orion::ExtensionId> extension_id = std::nullopt,
        v2::SecurityProfile security_profile = v2::SecurityProfile::ExtensionPage);
public:

    void on_native_call(const std::string& message_json);
    void on_native_event(const std::string& message_json);

protected:
    void handle_error(const std::string& error);

    std::optional<orion::ExtensionId> current_extension(
        orion::bridge::WebViewBridge&);
    std::vector<std::string> permissions_for_extension(
        const orion::ExtensionId& extension_id) const;

private:
    std::weak_ptr<orion::bridge::WebViewBridge> m_web_view_bridge;
    std::optional<WebExtensionList> m_extensions;
    std::weak_ptr<orion::bridge::ProfileWorld> m_profile_world;
    std::string m_script_world;
    std::optional<orion::ExtensionId> m_extension_id;
    v2::SecurityProfile m_security_profile;
};

NativeBridgeContext::NativeBridgeContext(
    orion::bridge::WebViewBridge& web_view_bridge,
    const WebExtensionList& extensions,
    std::weak_ptr<orion::bridge::ProfileWorld> profile_world,
    std::string script_world,
    std::optional<orion::ExtensionId> extension_id,
    v2::SecurityProfile security_profile)
    : m_web_view_bridge(web_view_bridge.weak_from_this())
    , m_extensions(extensions)
    , m_profile_world(profile_world)
    , m_script_world(std::move(script_world))
    , m_extension_id(std::move(extension_id))
    , m_security_profile(security_profile)
{
}

void
NativeBridgeContext::handle_error(const std::string& error)
{
    orion::log_warning("WebExtensions: %s", error.c_str());
}

void
NativeBridgeContext::on_native_call(const std::string& message_json)
{
    auto profile_world = m_profile_world.lock();
    auto web_view_bridge = m_web_view_bridge.lock();
    auto* runtime = profile_world
        ? static_cast<WebExtensionsRuntimeImpl*>(profile_world->runtime())
        : nullptr;
    if(!runtime || !web_view_bridge) return;
    std::optional<orion::ExtensionId> extension_id =
        current_extension(*web_view_bridge);
    if(!extension_id) {
        handle_error("inaccessible context");
        return;
    }
    std::string error;
    auto parsed = WebExtensions::deserialize_json<NativeCallMessage>(message_json, &error);
    if(!parsed) {
#if defined(_DEBUG) && _DEBUG
        orion::log_debug("WebExtensions: received JSON: %s", message_json.c_str());
#endif
        handle_error("while parsing message: " + error);
        return;
    }
    const auto& payload = parsed.value();
    const int promise = payload.promise;
    const std::string clazz = payload.clazz.get();
    const std::string function = payload.function;
    const std::string arguments_json = payload.arguments;
#if _DEBUG
    if(function != "__sendNativeMessage") {
        //orion::log_debug("WebExtensions: received JSON: %s", message_json.c_str());
        orion::log_debug("WebExtensions: ->%s.%s(%s) -> Promise{%d}", clazz.c_str(), function.c_str(), arguments_json.c_str(), promise);
    }
#endif
    std::string script_world;
    if(!frame_script_world(m_script_world, payload.frame, script_world)) {
        handle_error("invalid frame");
        return;
    }
    // A content script frame reporting that its document started or went
    // away (frame_sender_shim). Not an API call: no reply, and only a frame
    // channel may send it.
    if(clazz == "Runtime" && (function == "__frameAnnounce" || function == "__frameGone")) {
        const auto tab_id = web_view_bridge->web_view_tab_id();
        if(m_security_profile == v2::SecurityProfile::ContentScript && tab_id && payload.frame
            && m_script_world.compare(0, std::char_traits<char>::length(kContentFrameWorldPrefix), kContentFrameWorldPrefix) == 0
            && payload.frame_id && *payload.frame_id > 0 && std::to_string(*payload.frame_id) == *payload.frame
            && payload.frame_url && payload.frame_url->size() <= 8192) {
            if(function == "__frameAnnounce") {
                runtime->add_child_frame(
                    *tab_id, *payload.frame_id, payload.parent_frame_id.value_or(0), *payload.frame_url);
            } else {
                runtime->remove_child_frame(*tab_id, *payload.frame_id);
            }
        }
        return;
    }
    const bool is_v2 = payload.version.value_or(1) == 2;
    const auto permissions = permissions_for_extension(*extension_id);
    const auto impls = WebExtensions::make_implementations(runtime);
    const auto impls_v2 = WebExtensions::v2::make_implementations(runtime);
    struct SenderFrameScope {
        explicit SenderFrameScope(std::optional<SenderFrame> frame) { set_current_sender_frame(std::move(frame)); }
        ~SenderFrameScope() { set_current_sender_frame(std::nullopt); }
    };
    std::optional<SenderFrame> sender_frame;
    if(m_security_profile == v2::SecurityProfile::ContentScript && payload.frame_id
        && *payload.frame_id >= 0 && payload.frame_url && payload.frame_url->size() <= 8192) {
        sender_frame = SenderFrame{*payload.frame_id, payload.parent_frame_id, *payload.frame_url};
    }
    SenderFrameScope sender_frame_scope(std::move(sender_frame));
    const bool handled = is_v2
        ? v2::native_call_bridge_received(promise, clazz, function, arguments_json, *web_view_bridge, extension_id->value, script_world, m_security_profile, permissions, impls_v2, error)
        : WebExtensions::native_call_bridge_received(promise, clazz, function, arguments_json, *web_view_bridge, extension_id->value, script_world, impls, error);
    if(!handled) {
        error = "while calling " + clazz + "." + function + "(" + arguments_json +  "): " + error;
        handle_error(error);
        // Settle the JS promise; without this the caller's await hangs forever
        // and the promise registry entry leaks.
        if(is_v2) {
            v2::Promise<void>{
                extension_id->value, *web_view_bridge, promise,
                script_world, m_security_profile}.reject(error);
        } else {
            WebExtensions::Promise<void>{
                *web_view_bridge, promise, script_world}.reject(error);
        }
        return;
    }
}

void
NativeBridgeContext::on_native_event(const std::string& message_json)
{
    auto profile_world = m_profile_world.lock();
    auto web_view_bridge = m_web_view_bridge.lock();
    auto* runtime = profile_world
        ? static_cast<WebExtensionsRuntimeImpl*>(profile_world->runtime())
        : nullptr;
    if(!runtime || !web_view_bridge) return;
    std::optional<orion::ExtensionId> extension_id =
        current_extension(*web_view_bridge);
    if(!extension_id) {
        handle_error("inaccessible context");
        return;
    }
    std::string error;
    auto parsed = WebExtensions::deserialize_json<NativeEventMessage>(message_json, &error);
    if(!parsed) {
#if defined(_DEBUG) && _DEBUG
        orion::log_debug("WebExtensions: received JSON: %s", message_json.c_str());
#endif
        handle_error("while parsing message: " + error);
        return;
    }
    const auto& payload = parsed.value();
    const int listener = payload.listener;
    const std::string clazz = payload.clazz.get();
    const std::string event = payload.event;
    const std::string command = payload.command;
    const std::string registration_arguments_json = payload.arguments.value_or("{}");
#if _DEBUG
    //orion::log_debug("WebExtensions: received JSON: %s", message_json.c_str());
    //orion::log_debug("WebExtensions: %s %s::%s -> Event{%d}", command.c_str(), clazz.c_str(), event.c_str(), listener);
#endif
    std::string script_world;
    if(!frame_script_world(m_script_world, payload.frame, script_world)) {
        handle_error("invalid frame");
        return;
    }
    const bool is_v2 = payload.version.value_or(1) == 2;
    const auto permissions = permissions_for_extension(*extension_id);
    const auto impls = WebExtensions::make_implementations(runtime);
    const auto impls_v2 = WebExtensions::v2::make_implementations(runtime);
    const bool handled = is_v2
        ? v2::native_event_bridge_received(listener, clazz, event, command, registration_arguments_json, *web_view_bridge, extension_id->value, script_world, m_security_profile, permissions, impls_v2, error)
        : WebExtensions::native_event_bridge_received(listener, clazz, event, command, *web_view_bridge, extension_id->value, script_world, impls, error);
    if(!handled) {
        error = "while calling " + clazz + "." + event + "." + command + "(" + std::to_string(listener) +  "): " + error;
        handle_error(error);
        return;
    }
}

std::optional<orion::ExtensionId>
NativeBridgeContext::current_extension(
    orion::bridge::WebViewBridge& web_view_bridge)
{
    if(m_extension_id) {
        return m_extension_id;
    }
    std::string security_origin_host =
        web_view_bridge.web_view_security_origin_get_host();
    for(auto& weakref : m_extensions.value_or(WebExtensionList())) {
        auto extension = weakref.lock();
        if(!extension) {
            continue;
        }
        if(extension->extension_id().value == security_origin_host) {
            return extension->extension_id();
        }
    }
    return std::nullopt;
}

std::vector<std::string>
NativeBridgeContext::permissions_for_extension(
    const orion::ExtensionId& extension_id) const
{
    for(const auto& weakref : m_extensions.value_or(WebExtensionList())) {
        auto extension = weakref.lock();
        if(extension && extension->extension_id() == extension_id) {
            return extension->permissions();
        }
    }
    return {};
}

WebExtensionsRuntimeImpl::WebExtensionsRuntimeImpl(
    orion::bridge::ProfileWorld& profile_world)
    : m_profile_world(profile_world.weak_from_this())
{
    orion::log_verbose(
        "WebExtensionsRuntime: profile_id=%d private=%d",
        profile_world.profile_id(),
        static_cast<int>(profile_world.private_mode())
    );
}

void
WebExtensionsRuntimeImpl::initialize()
{
    auto profile_world = m_profile_world.lock();
    if(!profile_world) return;
    auto* api = &profile_world->core_api();
    initialize_implementations(
        m_profile_world, static_cast<StorageV2Impl*>(this));
    m_extensions_change_id = api->extensions_change().add_observer(
    [profile_world=m_profile_world](const ExtensionsChange& extensions_change){
        auto world = profile_world.lock();
        auto* runtime = world
            ? static_cast<WebExtensionsRuntimeImpl*>(world->runtime())
            : nullptr;
        if(!runtime) return;
        runtime->on_extensions_change(extensions_change).detach();
    });
    m_settings_change_id = api->settings_change().add_observer(
    [profile_world=m_profile_world](const orion::SettingsChange& change){
        auto world = profile_world.lock();
        auto* runtime = world
            ? static_cast<WebExtensionsRuntimeImpl*>(world->runtime())
            : nullptr;
        if(runtime) runtime->on_settings_change(change);
    });
    load_compat_sites();
    reload_extensions();
}

void
WebExtensionsRuntimeImpl::load_compat_sites()
{
    auto profile_world = m_profile_world.lock();
    if(!profile_world) return;
    orion::GetAllValuesForWebsiteSettingQuery query{
        .profile_id = profile_world->profile_id(),
        .key_name = orion::settings::website::specific::enable_compatibility_mode.key_name(),
    };
    profile_world->core_api().get_all_values_for_website_setting(query,
    [world_weak=m_profile_world](orion::GetAllValuesForWebsiteSettingReply reply){
        auto world = world_weak.lock();
        auto* runtime = world
            ? static_cast<WebExtensionsRuntimeImpl*>(world->runtime())
            : nullptr;
        if(!runtime || reply.err) return;
        bool changed = false;
        for(const auto& setting : reply.settings) {
            auto website = website_of_setting_key(setting.key);
            bool on = false;
            if(!website || orion::settings::unmarshal_value(setting.value, &on) || !on) continue;
            changed |= runtime->m_compat_sites.insert(site_host(*website)).second;
        }
        if(changed) runtime->reconfigure_web_views();
    });
}

void
WebExtensionsRuntimeImpl::on_settings_change(const orion::SettingsChange& change)
{
    auto profile_world = m_profile_world.lock();
    if(!profile_world) return;
    bool changed = false;
    for(const auto& updated : change.updated) {
        if(updated.profile_id != profile_world->profile_id()
            || updated.key_name != orion::settings::website::specific::enable_compatibility_mode.key_name()) {
            continue;
        }
        auto website = website_of_setting_key(updated.key);
        bool on = false;
        if(!website || orion::settings::unmarshal_value(updated.new_value, &on)) continue;
        const std::string host = site_host(*website);
        if(on) changed |= m_compat_sites.insert(host).second;
        else changed |= m_compat_sites.erase(host) > 0;
    }
    // Scripts are fixed when a page loads: the change applies to the next
    // load or reload of the site.
    if(changed) reconfigure_web_views();
}

bool
WebExtensionsRuntimeImpl::compat_mode_for_url(const std::string& url) const
{
    if(m_compat_sites.empty()) return false;
    const std::string host =
        site_host(orion::Uri::parse(url.c_str()).authority());
    for(const auto& site : m_compat_sites) {
        if(host == site) return true;
        if(host.size() > site.size() && host.compare(host.size() - site.size(), site.size(), site) == 0
            && host[host.size() - site.size() - 1] == '.') {
            return true;
        }
    }
    return false;
}

WebExtensionsRuntimeImpl::~WebExtensionsRuntimeImpl()
{
    auto profile_world = m_profile_world.lock();
    if(profile_world) {
        profile_world->core_api().extensions_change().remove_observer(
            m_extensions_change_id);
        profile_world->core_api().settings_change().remove_observer(
            m_settings_change_id);
    }
    static_cast<ContextMenusV2Impl*>(this)->clear_all();

    if(profile_world) {
        orion::log_verbose(
            "~WebExtensionsRuntime: profile_id=%d private=%d",
            profile_world->profile_id(),
            static_cast<int>(profile_world->private_mode())
        );
    }
}

async_task<void>
WebExtensionsRuntimeImpl::on_extensions_change(ExtensionsChange extension_change)
{
    auto profile_world = m_profile_world;
    auto initial_world = profile_world.lock();
    if(!initial_world) co_return;
    const auto runtime_profile_id = initial_world->profile_id();
    initial_world.reset();
    bool changed = false;
    for(const auto& extension_info : extension_change.created) {
        if(extension_info.profile_id != runtime_profile_id || !extension_info.is_enabled) {
            continue;
        }
        auto world = profile_world.lock();
        auto* runtime = world
            ? static_cast<WebExtensionsRuntimeImpl*>(world->runtime())
            : nullptr;
        if(!runtime) co_return;
        std::shared_ptr<WebExtension> extension =
            co_await runtime->add_extension(extension_info, true);
        extension = nullptr;
        changed = true;
    }
    for(const auto& extension_id : extension_change.deleted) {
        auto world = profile_world.lock();
        auto* runtime = world
            ? static_cast<WebExtensionsRuntimeImpl*>(world->runtime())
            : nullptr;
        if(!runtime) co_return;
        if(runtime->remove_extension(extension_id)) {
            changed = true;
        }
    }
    for(const auto& extension_info : extension_change.updated) {
        const bool belongs_to_runtime =
            extension_info.profile_id == runtime_profile_id && extension_info.is_enabled;
        auto world = profile_world.lock();
        auto* runtime = world
            ? static_cast<WebExtensionsRuntimeImpl*>(world->runtime())
            : nullptr;
        if(!runtime) co_return;
        const bool is_loaded = runtime->m_extensions.contains(extension_info.id);
        if(!belongs_to_runtime) {
            if(runtime->remove_extension(extension_info.id)) {
                changed = true;
            }
            continue;
        }

        const bool resources_changed = extension_change.updated_file_path || extension_change.updated_type;
        if(!is_loaded || resources_changed) {
            std::shared_ptr<WebExtension> extension =
                co_await runtime->add_extension(extension_info);
            if(profile_world.expired()) co_return;
            extension = nullptr;
            changed = true;
        }
    }
    if(changed) {
        auto world = profile_world.lock();
        auto* runtime = world
            ? static_cast<WebExtensionsRuntimeImpl*>(world->runtime())
            : nullptr;
        if(!runtime) co_return;
        runtime->notify_update();
    }
    co_return;
}

async_task<std::shared_ptr<WebExtension>>
WebExtensionsRuntimeImpl::add_extension(const ExtensionDto& extension, bool hold_if_first_run)
{
    log_debug("WebExtensionsRuntime> Adding extension {%s} %s", extension.id.value.c_str(), extension.name.c_str());
    auto profile_world = m_profile_world;
    auto world = profile_world.lock();
    if(!world) co_return nullptr;
    auto* api = &world->core_api();
    world.reset();
    std::shared_ptr<WebExtensionResources> resources = co_await async(invoke(
        &api->repository(), &WebExtensionsRepository::get_extension_resources), extension);
    world = profile_world.lock();
    auto* runtime = world
        ? static_cast<WebExtensionsRuntimeImpl*>(world->runtime())
        : nullptr;
    if(!runtime) co_return nullptr;
    auto ext = make_extension(extension.id, resources, api->debug_mode());
    // First run of an extension: a freshly installed one (also when its
    // record was added while Orion was not running) has no ".seen" marker
    // next to its file. Its first requests are held for up to 5 s, see
    // WebRequestV2Impl::note_fresh_install. A restart finds the marker.
    // shortcut: profiles from before this change get one hold, once.
    if(!extension.file_path.empty()) {
        const std::filesystem::path marker = extension.file_path + ".seen";
        std::error_code ec;
        if(!std::filesystem::exists(marker, ec) && !ec) {
            if(hold_if_first_run) static_cast<WebRequestV2Impl*>(runtime)->note_fresh_install(extension.id.value);
            std::ofstream(marker).put('1');
        }
    }
    runtime->m_extensions[extension.id] = ext;
    co_return ext;
}

bool
WebExtensionsRuntimeImpl::remove_extension(const ExtensionId& extension_id)
{
    if(m_extensions.erase(extension_id)) {
        static_cast<ContextMenusV2Impl*>(this)->clear_extension(extension_id.value);
        log_debug("WebExtensionsRuntime> Removed extension {%s}", extension_id.value.c_str());
        return true;
    }
    return false;
}

void
WebExtensionsRuntimeImpl::notify_update()
{
    WebExtensionList extension_list;
    for(const auto& [extension_id, extension] : m_extensions) {
        extension_list.push_back(extension);
    }
    m_extension_list = extension_list;
    on_extensions_update(extension_list);
    reconfigure_web_views();

    std::vector<std::function<void()>> pending_ready_replies;
    pending_ready_replies.swap(m_pending_ready_replies);
    for(auto& reply : pending_ready_replies) {
        reply();
    }
}

detached_task
WebExtensionsRuntimeImpl::reload_extensions()
{
    auto profile_world = m_profile_world;
    auto world = profile_world.lock();
    if(!world) co_return;
    clear_extensions();
    GetInstalledExtensionIdsQuery extension_ids_query;
    extension_ids_query.profile_id = world->profile_id();
    auto* api = &world->core_api();
    world.reset();
    GetAllInstalledExtensionIdsReply extension_ids_reply = co_await async(
        invoke(api, &CoreApi::get_installed_extension_ids), extension_ids_query);
    if(profile_world.expired()) co_return;
    GetInstalledExtensionsQuery extensions_query;
    extensions_query.ids = extension_ids_reply.ids;
    GetInstalledExtensionsReply extensions_reply = co_await async(
        invoke(api, &CoreApi::get_installed_extensions), extensions_query);
    world = profile_world.lock();
    auto* runtime = world
        ? static_cast<WebExtensionsRuntimeImpl*>(world->runtime())
        : nullptr;
    if(!runtime) co_return;
    ExtensionsChange extension_change;
    extension_change.created = extensions_reply.extensions;
    runtime->m_extension_list = WebExtensionList();
    co_await runtime->on_extensions_change(extension_change);
    world = profile_world.lock();
    runtime = world
        ? static_cast<WebExtensionsRuntimeImpl*>(world->runtime())
        : nullptr;
    if(!runtime) co_return;
    runtime->m_installed_extensions_loaded = true;
    runtime->notify_update();
    co_return;
}

async_task<orion::Error>
WebExtensionsRuntimeImpl::reload_extension(const ExtensionId& extension_id)
{
    auto profile_world = m_profile_world;
    if (!m_extensions.contains(extension_id)) {
        co_return MAKE_ERROR(
            ErrorCode::not_found, "extension %s is not loaded",
            extension_id.value.c_str());
    }

    GetInstalledExtensionsQuery query;
    query.ids = {extension_id};
    auto world = profile_world.lock();
    if(!world) {
        co_return MAKE_ERROR(ErrorCode::invalid_state, "profile world was destroyed");
    }
    auto* api = &world->core_api();
    world.reset();
    const auto reply = co_await async(invoke(
        api, &CoreApi::get_installed_extensions), query);
    world = profile_world.lock();
    auto* runtime = world
        ? static_cast<WebExtensionsRuntimeImpl*>(world->runtime())
        : nullptr;
    if(!runtime) {
        co_return MAKE_ERROR(ErrorCode::invalid_state, "extension runtime was destroyed");
    }
    if (reply.err) {
        co_return reply.err;
    }
    if(reply.extensions.size() != 1
        || reply.extensions.front().profile_id != runtime->profile_id()
        || !reply.extensions.front().is_enabled) {
        co_return MAKE_ERROR(
            ErrorCode::not_found, "extension %s is not enabled in this runtime",
            extension_id.value.c_str());
    }

    static_cast<ContextMenusV2Impl*>(runtime)->clear_extension(extension_id.value);
    const auto extension = co_await runtime->add_extension(reply.extensions.front());
    if (!extension) {
        co_return MAKE_ERROR(ErrorCode::invalid_state, "extension runtime was destroyed");
    }
    world = profile_world.lock();
    runtime = world
        ? static_cast<WebExtensionsRuntimeImpl*>(world->runtime())
        : nullptr;
    if(!runtime) {
        co_return MAKE_ERROR(ErrorCode::invalid_state, "extension runtime was destroyed");
    }
    runtime->notify_update();
    co_return orion::Error{};
}

void WebExtensionsRuntimeImpl::clear_extensions()
{
    static_cast<ContextMenusV2Impl*>(this)->clear_all();
    m_extensions.clear();
}

ProfileId
WebExtensionsRuntimeImpl::profile_id()
{
    auto profile_world = m_profile_world.lock();
    assert(profile_world);
    return profile_world->profile_id();
}

orion::PrivateMode
WebExtensionsRuntimeImpl::private_mode()
{
    auto profile_world = m_profile_world.lock();
    assert(profile_world);
    return profile_world->private_mode();
}

std::optional<WebExtensionList>
WebExtensionsRuntimeImpl::get_extensions()
{
    return m_extension_list;
}

bool
WebExtensionsRuntimeImpl::is_ready() const
{
    return m_extension_list.has_value();
}

void
WebExtensionsRuntimeImpl::when_ready(std::function<void()> reply)
{
    if(is_ready()) {
        reply();
        return;
    }
    m_pending_ready_replies.push_back(std::move(reply));
}

std::shared_ptr<WebExtension>
WebExtensionsRuntimeImpl::extension_for_id(ExtensionId extension_id) const
{
    auto extension = m_extensions.find(extension_id);
    return extension == m_extensions.end() ? nullptr : extension->second;
}

void
WebExtensionsRuntimeImpl::action_clicked(orion::ExtensionId extension_id)
{
    ActionV2Impl::dispatch_click(extension_id.value);
}

std::optional<std::string>
WebExtensionsRuntimeImpl::document_uri(
    ExtensionId extension_id, WebExtensionDocumentKind kind) const
{
    auto extension = extension_for_id(extension_id);
    return extension ? extension->document_uri(kind) : std::nullopt;
}

std::vector<std::string>
WebExtensionsRuntimeImpl::script_source_for_extension(
    WebExtension* extension, v2::SecurityProfile security_profile)
{
    std::vector<std::string> scripts;
    scripts.reserve(ImplementsCount + 3);
    std::stringstream ss;
    ss << "(function(){" << std::endl;
    ss << "    window.__extern__ = {};" << std::endl;
    // WebKit has no requestIdleCallback; extensions written for Firefox
    // and Chrome call it unguarded (uBlock Origin's tab binding throws
    // without it, so it never starts filtering). Content scripts run in an
    // isolated world, so this does not change what the page sees.
    ss << "    if(typeof window.requestIdleCallback !== \"function\") {" << std::endl;
    ss << "        window.requestIdleCallback = function(callback) {" << std::endl;
    ss << "            const start = Date.now();" << std::endl;
    ss << "            return setTimeout(function() {" << std::endl;
    ss << "                callback({didTimeout: false, timeRemaining: function() { return Math.max(0, 50 - (Date.now() - start)); }});" << std::endl;
    ss << "            }, 1);" << std::endl;
    ss << "        };" << std::endl;
    ss << "        window.cancelIdleCallback = function(id) { clearTimeout(id); };" << std::endl;
    ss << "    }" << std::endl;
    ss << "})();" << std::endl;
    scripts.push_back(ss.str());
    gather_script_source_for_extension(scripts, extension);
    scripts.push_back(WebExtensions::native_bridge_script());
    scripts.push_back(WebExtensions::v2::native_bridge_script({
        .security_profile = security_profile,
        .permissions = extension->api_permissions(), // optional APIs too; calls check permissions()
    }));
    return scripts;
}

void
WebExtensionsRuntimeImpl::reconfigure_web_views(bool tabs_only)
{
    std::erase_if(m_configured_web_views,
        [](const auto& weak) { return weak.expired(); });
    // Copy: configure_web_view may append to the list.
    const auto web_views = m_configured_web_views;
    for(const auto& weak : web_views) {
        auto bridge = weak.lock();
        if(!bridge) continue;
        if(tabs_only && !bridge->web_view_tab_id()) continue;
        bridge->web_view_remove_extension_content();
        configure_web_view(*bridge);
    }
}

void
WebExtensionsRuntimeImpl::configure_web_view(
    orion::bridge::WebViewBridge& web_view_bridge)
{
    {
        auto self = web_view_bridge.weak_from_this();
        const bool known = std::any_of(
            m_configured_web_views.begin(), m_configured_web_views.end(),
            [&](const auto& weak) {
                return !weak.owner_before(self) && !self.owner_before(weak);
            });
        if(!known) m_configured_web_views.push_back(self);
    }

    // Added first so it wraps the bridge before any extension script calls it.
    struct FrameChannel {
        orion::ExtensionId extension_id;
        std::string call, event, poll, world_prefix;
    };
    std::vector<FrameChannel> frame_channels;
    for(const auto& weakref : m_extension_list.value_or(WebExtensionList())) {
        auto extension = weakref.lock();
        if(!extension) continue;
        const auto& id = extension->extension_id();
        const std::string suffix = content_script_handler_name("", id) + "_" + random_hex(16);
        FrameChannel channel{id, "orionFrameCall" + suffix, "orionFrameEvent" + suffix,
            "orionFramePoll" + suffix, std::string(kFrameWorldPrefix) + id.value + ":"};
        web_view_bridge.web_view_add_script(
            {extension->resources().scheme() + "://" + id.value + "/*"}, {},
            frame_channel_shim(channel.call, channel.event, channel.poll), {},
            WebViewScriptInjectionTime::document_start,
            WebViewScriptFrames::all_frames);
        frame_channels.push_back(std::move(channel));
    }

    // Websites with Compatibility Mode on: no content script runs there.
    std::vector<std::string> compat_block_list;
    for(const auto& site : m_compat_sites) {
        compat_block_list.push_back("*://" + site + "/*");
        compat_block_list.push_back("*://*." + site + "/*");
    }

    struct ContentScriptRegistration {
        orion::ExtensionId extension_id;
        std::string script_world;
        std::string native_call_handler;
        std::string native_event_handler;
        std::string page_script_handler;
        // Frame channel for the child frames of an all-frames content script
        // (empty when the extension has none).
        std::string frame_call_handler;
        std::string frame_event_handler;
        std::string frame_poll_handler;
        std::shared_ptr<WebExtension> extension;
    };

    auto profile_world = m_profile_world;
    const auto add_profile_scripts =
        [profile_world, &web_view_bridge](
            WebExtension* extension,
            v2::SecurityProfile security_profile,
            const std::vector<std::string>& allow_list,
            const std::vector<std::string>& block_list)
    {
        auto world = profile_world.lock();
        auto* runtime = world
            ? static_cast<WebExtensionsRuntimeImpl*>(world->runtime())
            : nullptr;
        if(!runtime) return;
        if(allow_list.empty()) return;
        const std::string native_call_handler =
            profile_handler_name("nativeCallBridge", security_profile);
        const std::string native_event_handler =
            profile_handler_name("nativeEventBridge", security_profile);
        web_view_bridge.web_view_add_script(
            allow_list, block_list,
            content_script_bridge_configuration(
                native_call_handler, native_event_handler));
        for(const auto& script :
            runtime->script_source_for_extension(extension, security_profile)) {
            web_view_bridge.web_view_add_script(
                allow_list, block_list, script, {},
                WebViewScriptInjectionTime::document_start,
                WebViewScriptFrames::all_frames);
        }
    };
    const auto append_document_match =
        [](std::vector<std::string>& matches,
            const std::optional<std::string>& document_uri)
    {
        if(document_uri) matches.push_back(*document_uri);
    };

    std::vector<std::string> extension_page_matches;
    std::vector<std::string> popup_matches;
    std::vector<std::string> sidebar_matches;
    std::vector<std::string> background_matches;
    std::vector<ContentScriptRegistration> content_script_bridges;
    for(const auto& weakref : m_extension_list.value_or(WebExtensionList())) {
        auto extension = weakref.lock();
        if(!extension) {
            continue;
        }

        const std::vector<std::string> extension_matches {
            extension->resources().scheme() + "://"
                + extension->extension_id().value + "/*"
        };
        extension_page_matches.push_back(extension_matches.front());

        std::vector<std::string> extension_background_matches;
        append_document_match(
            extension_background_matches, extension->background_page_uri());
        background_matches.insert(
            background_matches.end(),
            extension_background_matches.begin(),
            extension_background_matches.end());
        append_document_match(popup_matches, extension->default_popup_uri());
        append_document_match(sidebar_matches, extension->default_sidebar_uri());

        add_profile_scripts(
            extension.get(), v2::SecurityProfile::ExtensionPage,
            extension_matches, extension_background_matches);
        add_profile_scripts(
            extension.get(), v2::SecurityProfile::BackgroundScript,
            extension_background_matches, {});

        const auto content_scripts = extension->content_scripts();
        const std::string isolated_world =
            content_script_world(extension->extension_id());
        std::vector<std::string> isolated_api_matches;
        bool isolated_api_all_frames = false;
        for(const auto& content_script : content_scripts) {
            if(uses_main_world(content_script) || content_script.js.empty()) {
                continue;
            }
            auto matches =
                content_script_match_patterns(content_script.matches);
            isolated_api_matches.insert(
                isolated_api_matches.end(), matches.begin(), matches.end());
            isolated_api_all_frames =
                isolated_api_all_frames || content_script.all_frames;
        }
        std::sort(isolated_api_matches.begin(), isolated_api_matches.end());
        isolated_api_matches.erase(
            std::unique(
                isolated_api_matches.begin(), isolated_api_matches.end()),
            isolated_api_matches.end());

        // scripting.executeScript runs code in the isolated world of any
        // page, so its message handlers must exist even without content
        // scripts; the API itself is installed on demand (see
        // isolated_world_bootstrap).
        const auto extension_permissions = extension->permissions();
        const bool uses_scripting = std::find(extension_permissions.begin(),
            extension_permissions.end(), "scripting") != extension_permissions.end();
        std::string frame_call_handler, frame_event_handler, frame_poll_handler;
        if(!isolated_api_matches.empty() || uses_scripting) {
            const std::string native_call_handler =
                content_script_handler_name(
                    "nativeCallBridgeContentScript",
                    extension->extension_id());
            const std::string native_event_handler =
                content_script_handler_name(
                    "nativeEventBridgeContentScript",
                    extension->extension_id());
            const std::string page_script_handler = content_script_handler_name(
                "pageScriptBridgeContentScript", extension->extension_id());
            if(!isolated_api_matches.empty()) {
                const auto bridge_frames = isolated_api_all_frames
                    ? WebViewScriptFrames::all_frames
                    : WebViewScriptFrames::top_frame;
                web_view_bridge.web_view_add_script(
                    isolated_api_matches, compat_block_list,
                    content_script_bridge_configuration(
                        native_call_handler, native_event_handler),
                    isolated_world, WebViewScriptInjectionTime::document_start,
                    bridge_frames);
                for(const auto& script : script_source_for_extension(
                    extension.get(), v2::SecurityProfile::ContentScript)) {
                    web_view_bridge.web_view_add_script(
                        isolated_api_matches, compat_block_list, script, isolated_world,
                        WebViewScriptInjectionTime::document_start, bridge_frames);
                }
                if(isolated_api_all_frames) {
                    const std::string frame_suffix =
                        content_script_handler_name("", extension->extension_id()) + "_" + random_hex(16);
                    frame_call_handler = "orionCsFrameCall" + frame_suffix;
                    frame_event_handler = "orionCsFrameEvent" + frame_suffix;
                    frame_poll_handler = "orionCsFramePoll" + frame_suffix;
                    web_view_bridge.web_view_add_script(
                        isolated_api_matches, compat_block_list,
                        frame_sender_shim(
                            native_call_handler, native_event_handler,
                            frame_call_handler, frame_event_handler, frame_poll_handler),
                        isolated_world,
                        WebViewScriptInjectionTime::document_start, bridge_frames);
                }
                web_view_bridge.web_view_add_script(
                    isolated_api_matches, compat_block_list,
                    page_script_shim(content_script_source_uri(*extension, ""), page_script_handler),
                    isolated_world, WebViewScriptInjectionTime::document_start, bridge_frames);
            }
            content_script_bridges.push_back({
                .extension_id = extension->extension_id(),
                .script_world = isolated_world,
                .native_call_handler = native_call_handler,
                .native_event_handler = native_event_handler,
                .page_script_handler = page_script_handler,
                .frame_call_handler = frame_call_handler,
                .frame_event_handler = frame_event_handler,
                .frame_poll_handler = frame_poll_handler,
                .extension = extension,
            });
        }

        for(const auto& content_script : content_scripts) {
            const auto matches =
                content_script_match_patterns(content_script.matches);
            if(matches.empty()) {
                continue;
            }
            auto exclude_matches =
                content_script_match_patterns(content_script.exclude_matches);
            exclude_matches.insert(exclude_matches.end(),
                compat_block_list.begin(), compat_block_list.end());
            const std::string script_world = uses_main_world(content_script)
                ? std::string()
                : isolated_world;
            const auto frames = content_script_frames(content_script);

            for(auto path : content_script.css) {
                auto source = content_script_resource(*extension, path);
                if(!source) {
                    continue;
                }
                web_view_bridge.web_view_add_script(
                    matches, exclude_matches,
                    css_content_script_source(*extension, path, *source),
                    script_world, WebViewScriptInjectionTime::document_start,
                    frames);
            }
            for(auto path : content_script.js) {
                auto source = content_script_resource(*extension, path);
                if(!source) {
                    continue;
                }
                web_view_bridge.web_view_add_script(
                    matches, exclude_matches,
                    javascript_content_script_source(
                        *extension, path, *source),
                    script_world,
                    content_script_injection_time(content_script), frames);
            }
        }
    }

    const auto normalize_matches = [](std::vector<std::string>& matches) {
        std::sort(matches.begin(), matches.end());
        matches.erase(
            std::unique(matches.begin(), matches.end()), matches.end());
    };
    normalize_matches(extension_page_matches);
    normalize_matches(popup_matches);
    normalize_matches(sidebar_matches);
    normalize_matches(background_matches);

    std::vector<std::string> specialized_view_matches = popup_matches;
    specialized_view_matches.insert(
        specialized_view_matches.end(),
        sidebar_matches.begin(), sidebar_matches.end());
    specialized_view_matches.insert(
        specialized_view_matches.end(),
        background_matches.begin(), background_matches.end());
    normalize_matches(specialized_view_matches);

    const auto add_view_type_script =
        [&web_view_bridge](
            const std::vector<std::string>& allow_list,
            const std::vector<std::string>& block_list,
            const char* view_type)
    {
        if(allow_list.empty()) return;
        web_view_bridge.web_view_add_script(
            allow_list, block_list,
            "window.__orionWebExtensionViewType="
                + rfl::json::write(std::string(view_type)) + ";", {},
            WebViewScriptInjectionTime::document_start,
            WebViewScriptFrames::all_frames);
    };
    add_view_type_script(
        extension_page_matches, specialized_view_matches, "tab");
    add_view_type_script(popup_matches, {}, "popup");
    add_view_type_script(sidebar_matches, {}, "sidebar");
    add_view_type_script(background_matches, {}, "background");
    if(!extension_page_matches.empty()) {
        web_view_bridge.web_view_add_script(
            extension_page_matches, {}, extension_proxy_script_source(), {},
            WebViewScriptInjectionTime::document_start,
            WebViewScriptFrames::all_frames);
    }

    const auto extensions =
        get_extensions().value_or(WebExtensionList());
    auto destroy_data = [](void* context) {
        delete static_cast<std::shared_ptr<NativeBridgeContext>*>(context);
    };
    auto on_native_call =
        [](const std::string& message_json, void* context) {
            static_cast<std::shared_ptr<NativeBridgeContext>*>(context)
                ->get()->on_native_call(message_json);
        };
    auto on_native_event =
        [](const std::string& message_json, void* context) {
            static_cast<std::shared_ptr<NativeBridgeContext>*>(context)
                ->get()->on_native_event(message_json);
    };
    const auto register_profile_bridge =
        [profile_world, &web_view_bridge, &extensions,
            destroy_data, on_native_call, on_native_event](
            v2::SecurityProfile security_profile)
    {
        auto context = std::make_shared<NativeBridgeContext>(
            web_view_bridge, extensions, profile_world,
            std::string(), std::nullopt,
            security_profile);
        const std::string call_handler =
            profile_handler_name("nativeCallBridge", security_profile);
        const std::string event_handler =
            profile_handler_name("nativeEventBridge", security_profile);
        if(!web_view_bridge.web_view_register_script_message_handler(
            call_handler, on_native_call,
            new std::shared_ptr<NativeBridgeContext>(context), destroy_data)) {
            orion::log_debug(
                "WebExtensions: failed to register %s call handler",
                security_profile_name(security_profile));
        }
        if(!web_view_bridge.web_view_register_script_message_handler(
            event_handler, on_native_event,
            new std::shared_ptr<NativeBridgeContext>(context), destroy_data)) {
            orion::log_debug(
                "WebExtensions: failed to register %s event handler",
                security_profile_name(security_profile));
        }
    };
    register_profile_bridge(v2::SecurityProfile::ExtensionPage);
    register_profile_bridge(v2::SecurityProfile::BackgroundScript);

    // Frame channel for extension documents embedded in web pages.
    for(const auto& channel : frame_channels) {
        if(!web_view_bridge.web_view_register_frame_channel(channel.poll, channel.world_prefix)) continue;
        auto context = std::make_shared<NativeBridgeContext>(
            web_view_bridge, extensions, profile_world,
            channel.world_prefix, channel.extension_id, v2::SecurityProfile::ExtensionPage);
        web_view_bridge.web_view_register_script_message_handler(
            channel.call, on_native_call,
            new std::shared_ptr<NativeBridgeContext>(context), destroy_data);
        web_view_bridge.web_view_register_script_message_handler(
            channel.event, on_native_event,
            new std::shared_ptr<NativeBridgeContext>(context), destroy_data);
    }

    for(const auto& bridge : content_script_bridges) {
        if(!bridge.frame_poll_handler.empty()
            && web_view_bridge.web_view_register_frame_channel(
                bridge.frame_poll_handler,
                content_frame_world_prefix(bridge.extension_id.value), bridge.script_world)) {
            auto frame_context = std::make_shared<NativeBridgeContext>(
                web_view_bridge, extensions, profile_world,
                content_frame_world_prefix(bridge.extension_id.value),
                bridge.extension_id, v2::SecurityProfile::ContentScript);
            web_view_bridge.web_view_register_script_message_handler(
                bridge.frame_call_handler, on_native_call,
                new std::shared_ptr<NativeBridgeContext>(frame_context),
                destroy_data, bridge.script_world);
            web_view_bridge.web_view_register_script_message_handler(
                bridge.frame_event_handler, on_native_event,
                new std::shared_ptr<NativeBridgeContext>(frame_context),
                destroy_data, bridge.script_world);
        }
        auto content_context = std::make_shared<NativeBridgeContext>(
            web_view_bridge, extensions, profile_world, bridge.script_world,
            bridge.extension_id,
            v2::SecurityProfile::ContentScript);
        if(!web_view_bridge.web_view_register_script_message_handler(
            bridge.native_call_handler, on_native_call,
            new std::shared_ptr<NativeBridgeContext>(content_context),
            destroy_data, bridge.script_world)) {
            orion::log_debug(
                "WebExtensions: failed to register content-script call "
                "handler for %s",
                bridge.extension_id.value.c_str());
        }
        {
            auto page_context = std::make_shared<PageScriptContext>(PageScriptContext{
                web_view_bridge.weak_from_this(), bridge.extension, bridge.script_world});
            if(!web_view_bridge.web_view_register_script_message_handler(
                bridge.page_script_handler, on_page_script_request,
                new std::shared_ptr<PageScriptContext>(page_context),
                [](void* data) { delete static_cast<std::shared_ptr<PageScriptContext>*>(data); },
                bridge.script_world)) {
                orion::log_debug("WebExtensions: failed to register page script handler for %s",
                    bridge.extension_id.value.c_str());
            }
        }
        if(!web_view_bridge.web_view_register_script_message_handler(
            bridge.native_event_handler, on_native_event,
            new std::shared_ptr<NativeBridgeContext>(content_context),
            destroy_data, bridge.script_world)) {
            orion::log_debug(
                "WebExtensions: failed to register content-script event "
                "handler for %s",
                bridge.extension_id.value.c_str());
        }
    }
}

std::string
WebExtensionsRuntimeImpl::isolated_world_name(const orion::ExtensionId& extension_id)
{
    return content_script_world(extension_id);
}

std::string
WebExtensionsRuntimeImpl::isolated_world_bootstrap(WebExtension& extension)
{
    // The same sources configure_web_view installs for content scripts,
    // run once: a world that already has the API is left alone, so
    // existing listeners keep working. Indirect eval runs each source at
    // global scope, as a user script would.
    std::string source = "(function(){if(typeof chrome!==\"undefined\"&&chrome.runtime)return;"
        "const run=(0,eval);";
    std::vector<std::string> scripts;
    scripts.push_back(content_script_bridge_configuration(
        content_script_handler_name("nativeCallBridgeContentScript", extension.extension_id()),
        content_script_handler_name("nativeEventBridgeContentScript", extension.extension_id())));
    for(auto& script : script_source_for_extension(&extension, v2::SecurityProfile::ContentScript)) {
        scripts.push_back(std::move(script));
    }
    for(const auto& script : scripts) {
        source += "run(" + rfl::json::write(script) + ");";
    }
    source += "})();";
    return source;
}

std::shared_ptr<WebExtension>
WebExtensionsRuntime::make_extension(
    orion::ExtensionId extension_id,
    std::shared_ptr<WebExtensionResources> resources,
    bool debug_mode)
{
    return WebExtension::create(extension_id, resources, debug_mode);
}

std::unique_ptr<WebExtensionsRuntime>
WebExtensionsRuntime::create(orion::bridge::ProfileWorld& profile_world)
{
    return std::make_unique<WebExtensionsRuntimeImpl>(profile_world);
}

} // namespace WebExtensions
