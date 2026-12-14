#include "util/extension_updater.h"

#include <common/src/file_system.h>
#include <common/src/log.h>
#include <common/src/time_util.h>
#include <core/core_api.h>
#include <core/webextensions/extension.h>
#include <core/webextensions/repository.h>
#include <core/webextensions/runtime.h>

#include "app.h"
#include "window/main_window/main_window.h"

#include <libsoup/soup.h>
#include <rfl/json.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <vector>

namespace orion {

namespace {

constexpr guint default_first_check_delay_seconds = 120;
constexpr guint check_interval_seconds = 24 * 60 * 60;
// Same Chrome version the store installs use (util/extension_store.cpp,
// extension_list.json).
constexpr const char* chrome_product_version = "146.0.0.0";

// --- Versions --------------------------------------------------------------

std::vector<long>
version_parts(const std::string& version)
{
    std::vector<long> parts;
    std::stringstream stream(version);
    std::string part;
    while (std::getline(stream, part, '.')) parts.push_back(std::strtol(part.c_str(), nullptr, 10));
    return parts;
}

bool
is_newer_version(const std::string& candidate, const std::string& current)
{
    auto a = version_parts(candidate);
    auto b = version_parts(current);
    const size_t n = std::max(a.size(), b.size());
    a.resize(n, 0);
    b.resize(n, 0);
    return a > b;
}

// --- Chrome extension id from a CRX file -----------------------------------

std::string
chrome_id_from_bytes(const uint8_t* bytes)
{
    std::string id;
    for (int i = 0; i < 16; ++i) {
        id += static_cast<char>('a' + (bytes[i] >> 4));
        id += static_cast<char>('a' + (bytes[i] & 0xf));
    }
    return id;
}

bool
read_varint(const std::string& data, size_t* pos, uint64_t* value)
{
    *value = 0;
    for (int shift = 0; shift < 64 && *pos < data.size(); shift += 7) {
        const uint8_t byte = static_cast<uint8_t>(data[(*pos)++]);
        *value |= static_cast<uint64_t>(byte & 0x7f) << shift;
        if (!(byte & 0x80)) return true;
    }
    return false;
}

// The first length-delimited field with number field_number in a protobuf
// message.
std::optional<std::string>
protobuf_bytes_field(const std::string& message, uint64_t field_number)
{
    size_t pos = 0;
    while (pos < message.size()) {
        uint64_t key = 0;
        if (!read_varint(message, &pos, &key)) return std::nullopt;
        const uint64_t wire = key & 7;
        uint64_t value = 0;
        switch (wire) {
        case 0: if (!read_varint(message, &pos, &value)) return std::nullopt; break;
        case 1: pos += 8; break;
        case 5: pos += 4; break;
        case 2:
            if (!read_varint(message, &pos, &value) || value > message.size() - pos) return std::nullopt;
            if ((key >> 3) == field_number) return message.substr(pos, value);
            pos += value;
            break;
        default: return std::nullopt;
        }
    }
    return std::nullopt;
}

// The id the Chrome Web Store knows the package by, or nullopt for a plain
// .zip (no CRX header, so no store identity).
std::optional<std::string>
crx_extension_id(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    char magic[4];
    uint32_t version = 0;
    if (!in.read(magic, 4) || std::string(magic, 4) != "Cr24" || !in.read(reinterpret_cast<char*>(&version), 4)) {
        return std::nullopt;
    }
    if (version == 3) {
        // CrxFileHeader.signed_header_data (10000) -> SignedData.crx_id (1).
        uint32_t header_size = 0;
        if (!in.read(reinterpret_cast<char*>(&header_size), 4) || header_size > (1u << 20)) return std::nullopt;
        std::string header(header_size, '\0');
        if (!in.read(header.data(), header_size)) return std::nullopt;
        auto signed_data = protobuf_bytes_field(header, 10000);
        if (!signed_data) return std::nullopt;
        auto crx_id = protobuf_bytes_field(*signed_data, 1);
        if (!crx_id || crx_id->size() < 16) return std::nullopt;
        return chrome_id_from_bytes(reinterpret_cast<const uint8_t*>(crx_id->data()));
    }
    if (version == 2) {
        // The id is the start of SHA-256 of the public key.
        uint32_t key_size = 0, signature_size = 0;
        if (!in.read(reinterpret_cast<char*>(&key_size), 4) || !in.read(reinterpret_cast<char*>(&signature_size), 4)
            || key_size > (1u << 16)) {
            return std::nullopt;
        }
        std::string key(key_size, '\0');
        if (!in.read(key.data(), key_size)) return std::nullopt;
        GChecksum* checksum = g_checksum_new(G_CHECKSUM_SHA256);
        g_checksum_update(checksum, reinterpret_cast<const guchar*>(key.data()), key.size());
        guint8 digest[32];
        gsize digest_size = sizeof(digest);
        g_checksum_get_digest(checksum, digest, &digest_size);
        g_checksum_free(checksum);
        return chrome_id_from_bytes(digest);
    }
    return std::nullopt;
}

// --- Manifest --------------------------------------------------------------

std::optional<rfl::Object<rfl::Generic>>
manifest_object(const WebExtension& extension)
{
    auto data = extension.resources().data_for_path("manifest.json");
    if (!data || !data->data) return std::nullopt;
    auto parsed = rfl::json::read<rfl::Generic>(std::string(reinterpret_cast<const char*>(data->data), data->datalen));
    if (!parsed) return std::nullopt;
    auto object = parsed->to_object();
    return object ? std::optional<rfl::Object<rfl::Generic>>(*object) : std::nullopt;
}

std::optional<std::string>
string_at(const rfl::Object<rfl::Generic>& object, std::initializer_list<const char*> path)
{
    std::optional<rfl::Object<rfl::Generic>> current = object;
    std::optional<std::string> result;
    size_t i = 0;
    for (const char* key : path) {
        if (!current) return std::nullopt;
        auto value = current->get(key);
        if (!value) return std::nullopt;
        if (++i == path.size()) {
            auto s = value->to_string();
            return s ? std::optional<std::string>(*s) : std::nullopt;
        }
        auto next = value->to_object();
        current = next ? std::optional<rfl::Object<rfl::Generic>>(*next) : std::nullopt;
    }
    return result;
}

// --- HTTP ------------------------------------------------------------------

using HttpReply = std::function<void(guint status, GBytes* body)>;

SoupSession*
session()
{
    static SoupSession* session = soup_session_new_with_options("timeout", 60, NULL);
    return session;
}

void
http_get(const std::string& url, HttpReply reply)
{
    SoupMessage* message = soup_message_new("GET", url.c_str());
    if (!message) {
        reply(0, nullptr);
        return;
    }
    auto* data = new std::pair<HttpReply, SoupMessage*>(std::move(reply), message);
    soup_session_send_and_read_async(session(), message, G_PRIORITY_LOW, nullptr,
        [](GObject* source, GAsyncResult* result, gpointer user_data) {
            std::unique_ptr<std::pair<HttpReply, SoupMessage*>> data(static_cast<std::pair<HttpReply, SoupMessage*>*>(user_data));
            GError* error = nullptr;
            GBytes* body = soup_session_send_and_read_finish(SOUP_SESSION(source), result, &error);
            const guint status = soup_message_get_status(data->second);
            if (error) {
                log_info("extension update: request failed: %s", error->message);
                g_error_free(error);
            }
            data->first(body ? status : 0, body);
            if (body) g_bytes_unref(body);
            g_object_unref(data->second);
        },
        data);
}

std::string
bytes_text(GBytes* body)
{
    gsize size = 0;
    const char* text = body ? static_cast<const char*>(g_bytes_get_data(body, &size)) : nullptr;
    return text ? std::string(text, size) : std::string();
}

// --- Updating ----------------------------------------------------------------

struct Candidate {
    ExtensionDto extension;
    std::string current_version;
    std::string new_version;
    std::string download_url;
    std::string file_suffix; // ".crx" or ".xpi"
};

bool
is_inside(const std::filesystem::path& path, const std::filesystem::path& directory)
{
    const auto p = std::filesystem::weakly_canonical(path);
    const auto d = std::filesystem::weakly_canonical(directory);
    auto mismatch = std::mismatch(d.begin(), d.end(), p.begin(), p.end());
    return mismatch.first == d.end();
}

void
install_update(const Candidate& candidate)
{
    http_get(candidate.download_url, [candidate](guint status, GBytes* body) {
        if (status != 200 || !body || g_bytes_get_size(body) == 0) {
            log_info("extension update: download of %s failed (HTTP %u)", candidate.extension.name.c_str(), status);
            return;
        }
        const std::filesystem::path fetch_directory = get_extension_fetch_directory_path(global_core_api->app_id().c_str());
        const std::filesystem::path target = fetch_directory
            / (candidate.extension.sku.value + "-" + candidate.new_version + candidate.file_suffix);
        std::error_code ec;
        std::filesystem::create_directories(fetch_directory, ec);
        {
            std::ofstream out(target, std::ios::binary | std::ios::trunc);
            gsize size = 0;
            const void* data = g_bytes_get_data(body, &size);
            out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
            if (!out.good()) {
                log_info("extension update: cannot write %s", target.string().c_str());
                return;
            }
        }

        UpdateExtensionQuery query{};
        query.id = candidate.extension.id;
        query.file_path = target.string();
        query.update_file_path = true;
        query.version = candidate.new_version;
        query.update_version = true;
        query.last_updated_at = tm::unix_time_utc64_now();
        query.update_last_updated_at = true;
        const std::string old_path = candidate.extension.file_path;
        const std::string name = candidate.extension.name;
        const std::string from = candidate.current_version, to = candidate.new_version;
        global_core_api->update_extension(query, [old_path, target, fetch_directory, name, from, to](UpdateExtensionReply reply) {
            if (reply.err) {
                VERIFY_LOG(reply.err);
                return;
            }
            log_info("extension update: %s %s -> %s", name.c_str(), from.c_str(), to.c_str());
            // Remove the replaced package only when Orion downloaded it;
            // never a file the user installed from their own disk.
            std::error_code ec;
            if (old_path != target.string() && is_inside(old_path, fetch_directory)) {
                std::filesystem::remove(old_path, ec);
            }
        });
    });
}

void
check_chrome(const ExtensionDto& extension, const std::string& current_version)
{
    const auto id = crx_extension_id(extension.file_path);
    if (!id) return; // a .zip loaded from disk
    const std::string url = std::string("https://clients2.google.com/service/update2/crx?response=updatecheck"
        "&acceptformat=crx3&prodversion=") + chrome_product_version + "&x=id%3D" + *id + "%26v%3D" + current_version + "%26uc";
    http_get(url, [extension, current_version](guint status, GBytes* body) {
        if (status != 200) return;
        // <updatecheck codebase="https://...crx" version="1.2.3" status="ok"/>
        const std::string xml = bytes_text(body);
        std::smatch tag;
        if (!std::regex_search(xml, tag, std::regex(R"(<updatecheck\b[^>]*>)"))) return;
        const std::string attributes = tag.str();
        auto attribute = [&attributes](const char* name) -> std::string {
            std::smatch match;
            return std::regex_search(attributes, match, std::regex(std::string("\\b") + name + "=\"([^\"]*)\""))
                ? match[1].str() : std::string();
        };
        const std::string version = attribute("version");
        const std::string codebase = attribute("codebase");
        if (attribute("status") != "ok" || codebase.rfind("https://", 0) != 0 || !is_newer_version(version, current_version)) return;
        install_update(Candidate{extension, current_version, version, codebase, ".crx"});
    });
}

void
check_firefox(const ExtensionDto& extension, const std::string& current_version, const std::string& gecko_id)
{
    char* escaped = g_uri_escape_string(gecko_id.c_str(), nullptr, FALSE);
    const std::string url = std::string("https://addons.mozilla.org/api/v5/addons/addon/") + escaped + "/";
    g_free(escaped);
    http_get(url, [extension, current_version](guint status, GBytes* body) {
        if (status != 200) return;
        auto parsed = rfl::json::read<rfl::Generic>(bytes_text(body));
        if (!parsed) return;
        auto object = parsed->to_object();
        if (!object) return;
        const auto version = string_at(*object, {"current_version", "version"});
        const auto file_url = string_at(*object, {"current_version", "file", "url"});
        if (!version || !file_url || file_url->rfind("https://", 0) != 0 || !is_newer_version(*version, current_version)) return;
        install_update(Candidate{extension, current_version, *version, *file_url, ".xpi"});
    });
}

void
check_profile(ProfileId profile_id, gtk::WeakRefWrapper window)
{
    GetInstalledExtensionIdsQuery query{};
    query.profile_id = profile_id;
    global_core_api->get_installed_extensions_by_query(query, [window](GetInstalledExtensionsReply reply) {
        VERIFY_LOG(reply.err);
        auto ref = window.lock();
        if (!ref) return;
        WebExtensionsRuntime& runtime = main_window_get_current_extensions_runtime(MAIN_WINDOW(ref.get()));
        for (const auto& extension : reply.extensions) {
            if (extension.do_not_update) continue;
            if (extension.type != ExtensionType::chrome && extension.type != ExtensionType::firefox) continue;
            auto loaded = runtime.extension_for_id(extension.id);
            if (!loaded) continue;
            const auto manifest = manifest_object(*loaded);
            if (!manifest) continue;
            const auto version = string_at(*manifest, {"version"});
            if (!version) continue;
            if (extension.type == ExtensionType::chrome) {
                check_chrome(extension, *version);
            } else {
                auto gecko_id = string_at(*manifest, {"browser_specific_settings", "gecko", "id"});
                if (!gecko_id) gecko_id = string_at(*manifest, {"applications", "gecko", "id"});
                if (gecko_id) check_firefox(extension, *version, *gecko_id);
            }
        }
    });
}

gboolean
check_all(gpointer)
{
    log_info("extension update: checking");
    std::set<int64_t> seen;
    GApplication* app = g_application_get_default();
    if (!app) return G_SOURCE_CONTINUE;
    for (GList* l = gtk_application_get_windows(GTK_APPLICATION(app)); l; l = l->next) {
        if (!MAIN_IS_WINDOW(l->data)) continue;
        MainWindow* win = MAIN_WINDOW(l->data);
        const ProfileId profile_id = main_window_get_current_profile_id(win);
        if (main_window_get_private_mode(win) == PrivateMode::yes) continue;
        if (!seen.insert(profile_id.value).second) continue;
        check_profile(profile_id, gtk::WeakRefWrapper(win));
    }
    return G_SOURCE_CONTINUE;
}

} // namespace

void
extension_updater_start()
{
    guint delay = default_first_check_delay_seconds;
    if (const char* value = std::getenv("ORION_EXTENSION_UPDATE_DELAY")) {
        const long parsed = std::strtol(value, nullptr, 10);
        if (parsed > 0) delay = static_cast<guint>(parsed);
    }
    g_timeout_add_seconds(delay, [](gpointer) -> gboolean {
        check_all(nullptr);
        g_timeout_add_seconds(check_interval_seconds, check_all, nullptr);
        return G_SOURCE_REMOVE;
    }, nullptr);
}

} // namespace orion
