#pragma once

#include <string>

#include <core/core_api.h>

namespace WebExtensions {

class WebExtension;

// chrome.commands: getAll lists the manifest's "commands". Shortcuts are
// not bound to keys, so onCommand never fires.
class CommandsImpl : public v2::Commands {
public:
    static std::string script_source_for_extension(WebExtension* extension);
};

} // namespace WebExtensions
