#pragma once

// The parts of favicon loading that need neither a window nor the network: reading icon links out
// of HTML, resolving them against the page, and refusing oversized images. Split from
// favicon_util.cpp so they can be unit tested.

#include <glib.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace orion::gtk {

// Larger images are refused before decoding: a small compressed file can declare a huge canvas
constexpr int k_max_icon_side = 1024;

// Reads the image size from its header only. False when the image is too large; true when it is
// small enough or no loader knows the format (GTK's own decoders then get their chance).
bool favicon_dimensions_ok(const uint8_t* data, size_t size);

std::string ascii_lower(std::string s);

// Value of attr_name in an HTML tag; lower_tag is the tag in lower case. "" when absent.
std::string extract_attr(const std::string& tag, const std::string& lower_tag, const char* attr_name);

// href made absolute against base_uri (or fallback_base when base_uri is null). "" when it cannot be.
std::string resolve_relative_url(GUri* base_uri, const std::string& fallback_base, const std::string& href);

// Extracts icon URLs from HTML <head>, ordered best-first
std::vector<std::string> extract_html_icon_urls(
    const char* html_data, size_t html_len, GUri* base_uri, const std::string& fallback_base);

} // namespace orion::gtk
