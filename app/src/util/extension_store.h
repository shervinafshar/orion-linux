#pragma once

#include <optional>
#include <string>

#include <core/core_api.h>

namespace orion {

// An extension detail page on the Chrome Web Store or Firefox Add-ons.
struct StoreExtensionPage {
    ExtensionType type = ExtensionType::not_set;
    std::string id; // Chrome: the 32-letter extension id; Firefox: the add-on slug
};

// The extension a store detail page is about, or nullopt for any other URL.
std::optional<StoreExtensionPage> store_extension_page_for_uri(const std::string& uri);

// The package to download for that page, named after the page title
// ("Dark Reader - Chrome Web Store" -> "Dark Reader").
WebExtensions::ExtensionInfo store_extension_info(const StoreExtensionPage& page, const std::string& page_title);

} // namespace orion
