#pragma once

#include <string>
#include <string_view>

namespace orion {

// The name shown for a download in the Downloads panel. A download cancelled before
// a save location was chosen has no file name, so fall back to the last path segment of
// its address, then to the host, then to a generic label.
inline std::string
download_display_name(std::string_view name, std::string_view uri)
{
    if (!name.empty()) return std::string(name);

    std::string_view rest = uri;
    if (auto cut = rest.find_first_of("?#"); cut != std::string_view::npos) rest = rest.substr(0, cut);
    std::string_view host;
    if (auto scheme = rest.find("://"); scheme != std::string_view::npos) {
        rest = rest.substr(scheme + 3);
        auto slash = rest.find('/');
        host = rest.substr(0, slash);
        rest = slash == std::string_view::npos ? std::string_view() : rest.substr(slash);
    }
    if (auto slash = rest.rfind('/'); slash != std::string_view::npos) rest = rest.substr(slash + 1);

    std::string decoded;
    for (size_t i = 0; i < rest.size(); i++) {
        auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
        if (rest[i] == '%' && i + 2 < rest.size() && hex(rest[i + 1]) >= 0 && hex(rest[i + 2]) >= 0) {
            decoded += char(hex(rest[i + 1]) * 16 + hex(rest[i + 2]));
            i += 2;
        } else {
            decoded += rest[i];
        }
    }
    if (!decoded.empty()) return decoded;
    if (!host.empty()) return std::string(host);
    return "Download";
}

} // namespace orion
