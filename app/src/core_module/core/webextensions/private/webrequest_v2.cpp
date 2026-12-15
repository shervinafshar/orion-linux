#include <core/webextensions/private/webrequest_v2.h>

namespace WebExtensions {

std::string
WebRequestV2Impl::script_source_for_extension(WebExtension*)
{
    // Chrome's names; each value is the extraInfoSpec string.
    return R"v2webrequest(
(function(){
    const implementations = window.__webextensions_v2_implementations__ =
        window.__webextensions_v2_implementations__ || {};
    const options = {
        OnBeforeRequestOptions: ["BLOCKING", "REQUEST_BODY", "EXTRA_HEADERS"],
        OnBeforeSendHeadersOptions: ["REQUEST_HEADERS", "BLOCKING", "EXTRA_HEADERS"],
        OnSendHeadersOptions: ["REQUEST_HEADERS", "EXTRA_HEADERS"],
        OnHeadersReceivedOptions: ["BLOCKING", "RESPONSE_HEADERS", "EXTRA_HEADERS"],
        OnAuthRequiredOptions: ["RESPONSE_HEADERS", "BLOCKING", "ASYNC_BLOCKING", "EXTRA_HEADERS"],
        OnResponseStartedOptions: ["RESPONSE_HEADERS", "EXTRA_HEADERS"],
        OnBeforeRedirectOptions: ["RESPONSE_HEADERS", "EXTRA_HEADERS"],
        OnCompletedOptions: ["RESPONSE_HEADERS", "EXTRA_HEADERS"],
        OnErrorOccurredOptions: ["EXTRA_HEADERS"]
    };
    for(const [name, keys] of Object.entries(options)) {
        implementations["WebRequest." + name] = () => {
            const result = {};
            for(const key of keys) {
                result[key] = key.toLowerCase().replace(/_([a-z])/g, (m, c) => c.toUpperCase());
            }
            return result;
        };
    }
    implementations["WebRequest.MAX_HANDLER_BEHAVIOR_CHANGED_CALLS_PER_10_MINUTES"] = () => 20;
})();
)v2webrequest";
}

} // namespace WebExtensions
