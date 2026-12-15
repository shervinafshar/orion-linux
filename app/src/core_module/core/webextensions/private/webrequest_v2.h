#pragma once

#include <core/core_api.h>

#include <string>

namespace WebExtensions {

class WebExtension;

class WebRequestV2Impl : public v2::WebRequest {
public:
    // The webRequest.On*Options and MAX_HANDLER_BEHAVIOR_CHANGED_CALLS_PER_10_MINUTES
    // constants. Extensions read them to feature-detect (Privacy Badger).
    static std::string script_source_for_extension(WebExtension* extension);
};

} // namespace WebExtensions
