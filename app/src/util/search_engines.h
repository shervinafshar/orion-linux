#pragma once

#include <string>
#include <core/settings.h>
#include <common/src/uri.h>
#include <core/core_api.h>
#include <core/private_mode.h>

namespace orion {

struct SearchEngineInfo {
    // Use %s in the URI templates to indicate where the search query should be inserted.
    std::string search_uri_template;

    // Use %s in the URI templates to indicate where the search query should be inserted.
    std::string suggestion_uri_template;
};

// Returns ErrorCode::not_found if the search engine info is unknown
Error get_search_engine_info(settings::SearchEngine engine, SearchEngineInfo* out_info);

// Expects %s in search_uri_template where the search query should be inserted
Uri get_search_uri(const std::string& search_uri_template, const std::string& query);

// The search engine to use in a window of the given profile. A private window
// uses the profile's private browsing search engine, unless "also use this
// search engine in private browsing" is on or no private engine is chosen;
// then it uses the normal one, as Orion for Windows does.
void get_search_engine_for_window(
    ProfileId profile_id, PrivateMode private_mode, Cb<GetSettingReply<settings::SearchEngine>> cb);

} // namespace orion