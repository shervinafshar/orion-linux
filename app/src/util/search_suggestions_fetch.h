#pragma once

#include <gio/gio.h>

#include <functional>
#include <string>
#include <vector>

namespace orion {

// Requests suggestions for `query` from the search engine whose suggestions URL template is
// `url_template` (see build_search_suggestions_url). Only the typed `query` is sent: no cookies,
// no referrer, no credentials. A short timeout applies, and a failed or invalid response gives an
// empty list.
//
// Returns a new GCancellable that the caller owns (g_object_unref it). `done` runs on the main
// loop with the parsed suggestions, unless the cancellable was cancelled first, in which case it
// is not called. Returns nullptr and does not call `done` when no request could be built.
GCancellable* fetch_search_suggestions(
    const std::string& url_template,
    const std::string& query,
    std::function<void(std::vector<std::string>)> done);

} // namespace orion
