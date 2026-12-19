#include <core/webextensions/locale.h>
#include <core/webextensions/extension.h>
#include <core/webextensions/repository.h>

#include <rfl/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <optional>

namespace WebExtensions {

namespace {

// "fr_CA.UTF-8@euro" -> "fr_CA"; "C" and "POSIX" -> "".
std::string
normalize_locale(std::string value)
{
    value = value.substr(0, value.find_first_of(".@"));
    if(value == "C" || value == "POSIX") return "";
    std::replace(value.begin(), value.end(), '-', '_');
    return value;
}

const char*
non_empty_env(const char* name)
{
    const char* value = std::getenv(name);
    return value && *value ? value : nullptr;
}

std::optional<std::string>
read_resource(const WebExtension& extension, const std::string& path)
{
    auto data = extension.resources().data_for_path(path);
    if(!data || !data->data) return std::nullopt;
    return std::string(reinterpret_cast<const char*>(data->data), data->datalen);
}

std::string
lower(std::string s)
{
    for(auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// Adds _locales/<locale>/messages.json entries, overriding earlier ones.
void
merge_messages(const WebExtension& extension, const std::string& locale,
    std::map<std::string, std::string>& messages)
{
    if(locale.empty()) return;
    auto text = read_resource(extension, "_locales/" + locale + "/messages.json");
    if(!text) return;
    auto parsed = rfl::json::read<rfl::Generic>(*text);
    if(!parsed) return;
    auto object = parsed->to_object();
    if(!object) return;
    for(const auto& [name, record] : *object) {
        messages[lower(name)] = rfl::json::write(record);
    }
}

} // namespace

std::vector<std::string>
preferred_locales()
{
    std::vector<std::string> locales;
    auto add = [&locales](const std::string& locale) {
        if(locale.empty()) return;
        if(std::find(locales.begin(), locales.end(), locale) == locales.end()) locales.push_back(locale);
    };
    const char* main = non_empty_env("LC_ALL");
    if(!main) main = non_empty_env("LC_MESSAGES");
    if(!main) main = non_empty_env("LANG");
    const std::string main_locale = main ? normalize_locale(main) : "";

    std::vector<std::string> ordered;
    // GNU gettext ignores LANGUAGE when the locale is C/POSIX.
    if(const char* language = non_empty_env("LANGUAGE"); language && !main_locale.empty()) {
        std::string list = language;
        size_t start = 0;
        while(start <= list.size()) {
            const size_t end = list.find(':', start);
            ordered.push_back(normalize_locale(list.substr(start, end == std::string::npos ? std::string::npos : end - start)));
            if(end == std::string::npos) break;
            start = end + 1;
        }
    }
    ordered.push_back(main_locale);
    for(const auto& locale : ordered) {
        add(locale);
        if(const size_t underscore = locale.find('_'); underscore != std::string::npos) add(locale.substr(0, underscore));
    }
    if(locales.empty()) {
        add("en_US");
        add("en");
    }
    return locales;
}

std::string
ui_locale()
{
    return preferred_locales().front();
}

std::map<std::string, std::string>
extension_messages_json(const WebExtension& extension)
{
    std::map<std::string, std::string> messages;
    // Chrome uses only the UI locale and its language before falling back
    // to default_locale (and its language), not the whole preference list.
    // Later merges override earlier ones, so go from the least to the most
    // specific: default language, default locale, UI language, UI locale.
    const auto language_of = [](const std::string& locale) {
        return locale.substr(0, locale.find('_'));
    };
    const std::string default_locale = extension.default_locale().value_or("");
    const std::string locale = ui_locale();
    merge_messages(extension, language_of(default_locale), messages);
    merge_messages(extension, default_locale, messages);
    merge_messages(extension, language_of(locale), messages);
    merge_messages(extension, locale, messages);
    return messages;
}

std::string
localize_manifest_string(const WebExtension& extension, const std::string& text, bool json_escape)
{
    if(text.find("__MSG_") == std::string::npos) return text;
    const auto messages = extension_messages_json(extension);
    std::string result;
    size_t position = 0;
    while(true) {
        const size_t start = text.find("__MSG_", position);
        if(start == std::string::npos) break;
        const size_t end = text.find("__", start + 6);
        if(end == std::string::npos) break;
        result += text.substr(position, start - position);
        const std::string name = lower(text.substr(start + 6, end - start - 6));
        std::string message;
        if(auto it = messages.find(name); it != messages.end()) {
            if(auto record = rfl::json::read<rfl::Generic>(it->second)) {
                if(auto object = record->to_object()) {
                    if(auto value = object->get("message")) {
                        if(auto s = value->to_string()) message = *s;
                    }
                }
            }
        }
        if(json_escape) {
            // Inside a JSON string: keep quotes and newlines escaped.
            message = rfl::json::write(message);
            message = message.substr(1, message.size() - 2);
        }
        result += message;
        position = end + 2;
    }
    result += text.substr(position);
    return result;
}

} // namespace WebExtensions
