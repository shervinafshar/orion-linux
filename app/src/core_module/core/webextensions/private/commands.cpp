#include <core/webextensions/private/commands.h>

namespace WebExtensions {

std::string
CommandsImpl::script_source_for_extension(WebExtension*)
{
    return R"v2commands(
(function(){
    const implementations = window.__webextensions_v2_implementations__ =
        window.__webextensions_v2_implementations__ || {};
    // The shortcut of the current platform, as Chrome reports it.
    const platformKey = () => /Mac/.test(navigator.platform) ? "mac"
        : /Win/.test(navigator.platform) ? "windows"
        : /Linux/.test(navigator.platform) ? "linux" : "default";
    implementations["Commands.getAll"] = () => {
        const manifest = implementations["Runtime.getManifest"]();
        const commands = (manifest && manifest.commands) || {};
        return Promise.resolve(Object.entries(commands).map(([name, command]) => {
            const keys = (command && command.suggested_key) || {};
            const shortcut = typeof keys === "string" ? keys
                : (keys[platformKey()] || keys.default || "");
            return {name, description: (command && command.description) || "", shortcut};
        }));
    };
})();
)v2commands";
}

} // namespace WebExtensions
