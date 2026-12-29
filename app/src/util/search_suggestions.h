#pragma once

#include <string>
#include <vector>

namespace orion {

// Pure logic for search-engine suggestions in the address bar. No network, GTK or database access,
// so it can be unit tested without a display.

// Longest typed text that is sent to a suggestion service, in bytes. Longer text is not sent.
inline constexpr size_t kMaxSuggestionQueryBytes = 128;

// Most suggestions kept from one response.
inline constexpr size_t kMaxSuggestionRows = 6;

// True when `text` may be sent to the search engine for suggestions: not empty or blank, not
// longer than kMaxSuggestionQueryBytes, and not something that is_probably_url() treats as an
// address. Typed addresses are never sent out.
bool should_fetch_search_suggestions(const std::string& text);

// Replaces the first "%s" of `url_template` with the percent-encoded `query`. Returns an empty
// string when the template has no "%s" or is not an http(s) URL, or when `query` is blank.
std::string build_search_suggestions_url(const std::string& url_template, const std::string& query);

// Parses an OpenSearch suggestions response, `[query, [suggestion, ...], ...]`, and returns the
// non-empty string entries of the second element (at most kMaxSuggestionRows). Entries equal to
// `query` (case-insensitive) are dropped. Returns an empty list for any other shape or invalid JSON.
std::vector<std::string> parse_search_suggestions(const std::string& body, const std::string& query);

} // namespace orion
