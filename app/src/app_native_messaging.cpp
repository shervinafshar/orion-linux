#include "app_native_messaging.h"

#include <common/src/log.h>

#include "util/crx_util.h"

#include <gio/gio.h>
#include <rfl/json.hpp>

#include <algorithm>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <cstdint>
#include <memory>
#include <optional>
#include <regex>
#include <sstream>
#include <vector>

namespace orion {

namespace {

// Chrome limits host -> browser messages to 1 MB.
constexpr uint32_t max_incoming_message_size = 1024 * 1024;
// Chrome allows browser -> host messages up to 4 GiB, the most a 32 bit length prefix can express.
// Queued, not yet written bytes are capped separately so a stalled host cannot make us buffer without bound.
constexpr uint64_t max_outgoing_message_size = UINT32_MAX;
constexpr size_t max_outgoing_queue_bytes = 64 * 1024 * 1024;

std::optional<std::string>
read_file(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

std::vector<std::filesystem::path>
host_directories(ExtensionType type)
{
    const std::filesystem::path home = g_get_home_dir();
    const std::filesystem::path config = g_get_user_config_dir();
    if (type == ExtensionType::firefox) {
        return {
            home / ".mozilla/native-messaging-hosts",
            "/usr/lib/mozilla/native-messaging-hosts",
            "/usr/lib64/mozilla/native-messaging-hosts",
            "/usr/share/mozilla/native-messaging-hosts",
        };
    }
    return {
        config / "google-chrome/NativeMessagingHosts",
        config / "chromium/NativeMessagingHosts",
        "/etc/opt/chrome/native-messaging-hosts",
        "/etc/chromium/native-messaging-hosts",
    };
}

std::optional<std::string>
string_member(const rfl::Object<rfl::Generic>& object, const char* key)
{
    auto value = object.get(key);
    if (!value) return std::nullopt;
    auto s = value->to_string();
    return s ? std::optional<std::string>(*s) : std::nullopt;
}

std::vector<std::string>
string_list(const rfl::Object<rfl::Generic>& object, const char* key)
{
    std::vector<std::string> list;
    auto value = object.get(key);
    if (!value) return list;
    auto array = value->to_array();
    if (!array) return list;
    for (const auto& item : *array) {
        if (auto s = item.to_string()) list.push_back(*s);
    }
    return list;
}

std::optional<std::string>
gecko_id(const std::string& manifest_json)
{
    auto parsed = rfl::json::read<rfl::Generic>(manifest_json);
    if (!parsed) return std::nullopt;
    auto manifest = parsed->to_object();
    if (!manifest) return std::nullopt;
    for (const char* section : {"browser_specific_settings", "applications"}) {
        auto settings = manifest->get(section).and_then([](const rfl::Generic& g) { return g.to_object(); });
        if (!settings) continue;
        auto gecko = settings->get("gecko").and_then([](const rfl::Generic& g) { return g.to_object(); });
        if (!gecko) continue;
        if (auto id = string_member(*gecko, "id")) return id;
    }
    return std::nullopt;
}

class HostConnection final : public NativeMessagingConnection, public std::enable_shared_from_this<HostConnection> {
public:
    HostConnection(GSubprocess* process, NativeMessagingCallbacks callbacks)
        : m_process(process), m_callbacks(std::move(callbacks)), m_cancellable(g_cancellable_new())
    {
        m_stdin = g_subprocess_get_stdin_pipe(process);
        m_stdout = g_subprocess_get_stdout_pipe(process);
    }

    ~HostConnection() override
    {
        stop();
        g_object_unref(m_cancellable);
        g_object_unref(m_process);
    }

    void start() { read_more(); }

    void post(const std::string& json) override
    {
        if (m_closed) return;
        if (json.size() > max_outgoing_message_size) {
            fail("Message to the native host is too large.");
            return;
        }
        const size_t frame_size = json.size() + 4; // length header + payload; cannot overflow after the check above
        if (frame_size > max_outgoing_queue_bytes || m_outgoing_bytes > max_outgoing_queue_bytes - frame_size) {
            fail("Too much data is waiting to be written to the native host.");
            return;
        }
        const uint32_t size = static_cast<uint32_t>(json.size());
        std::string frame(4, '\0');
        std::memcpy(frame.data(), &size, 4); // native byte order, as Chrome
        frame += json;
        m_outgoing_bytes += frame.size();
        m_outgoing.push_back(std::move(frame));
        if (!m_writing) write_next();
    }

    void close() override
    {
        m_closed = true; // no callbacks after close()
        stop();
    }

private:
    using Weak = std::weak_ptr<HostConnection>;

    void stop()
    {
        g_cancellable_cancel(m_cancellable);
        if (!m_exited) g_subprocess_force_exit(m_process);
        m_exited = true;
        // Drop queued frames, but keep the front one while a write is in flight: the
        // pending async write still reads from its buffer.
        if (m_outgoing.size() > (m_writing ? 1u : 0u))
            m_outgoing.erase(m_outgoing.begin() + (m_writing ? 1 : 0), m_outgoing.end());
        if (!m_writing) m_outgoing.clear();
        m_outgoing_bytes = m_writing && !m_outgoing.empty() ? m_outgoing.front().size() : 0;
    }

    void fail(const std::string& error)
    {
        if (m_closed) return;
        m_closed = true;
        stop();
        if (m_callbacks.on_closed) m_callbacks.on_closed(error);
    }

    void read_more()
    {
        g_input_stream_read_bytes_async(m_stdout, 65536, G_PRIORITY_DEFAULT, m_cancellable,
            [](GObject* source, GAsyncResult* result, gpointer data) {
                std::unique_ptr<Weak> weak(static_cast<Weak*>(data));
                GError* error = nullptr;
                GBytes* bytes = g_input_stream_read_bytes_finish(G_INPUT_STREAM(source), result, &error);
                auto self = weak->lock();
                if (!self) {
                    if (bytes) g_bytes_unref(bytes);
                    g_clear_error(&error);
                    return;
                }
                if (!bytes) {
                    self->fail(error ? error->message : "Native host has exited.");
                    g_clear_error(&error);
                    return;
                }
                gsize size = 0;
                const char* data_ptr = static_cast<const char*>(g_bytes_get_data(bytes, &size));
                if (size == 0) {
                    g_bytes_unref(bytes);
                    self->fail("Native host has exited.");
                    return;
                }
                self->m_incoming.append(data_ptr, size);
                g_bytes_unref(bytes);
                self->deliver_frames();
                if (!self->m_closed) self->read_more();
            },
            new Weak(weak_from_this()));
    }

    void deliver_frames()
    {
        while (!m_closed && m_incoming.size() >= 4) {
            uint32_t size = 0;
            std::memcpy(&size, m_incoming.data(), 4);
            if (size > max_incoming_message_size) {
                fail("Native host message is too large.");
                return;
            }
            if (m_incoming.size() < 4 + static_cast<size_t>(size)) return;
            const std::string json = m_incoming.substr(4, size);
            m_incoming.erase(0, 4 + static_cast<size_t>(size));
            if (m_callbacks.on_message) m_callbacks.on_message(json);
        }
    }

    void write_next()
    {
        if (m_closed || m_outgoing.empty()) {
            m_writing = false;
            return;
        }
        m_writing = true;
        const std::string& frame = m_outgoing.front();
        g_output_stream_write_all_async(m_stdin, frame.data(), frame.size(), G_PRIORITY_DEFAULT, m_cancellable,
            [](GObject* source, GAsyncResult* result, gpointer data) {
                std::unique_ptr<Weak> weak(static_cast<Weak*>(data));
                GError* error = nullptr;
                const gboolean ok = g_output_stream_write_all_finish(G_OUTPUT_STREAM(source), result, nullptr, &error);
                auto self = weak->lock();
                if (!self) {
                    g_clear_error(&error);
                    return;
                }
                if (!ok) {
                    self->fail(error ? error->message : "Could not write to the native host.");
                    g_clear_error(&error);
                    return;
                }
                self->m_outgoing_bytes -= self->m_outgoing.front().size();
                self->m_outgoing.pop_front(); // the frame stays alive until written
                self->write_next();
            },
            new Weak(weak_from_this()));
    }

    GSubprocess* m_process;
    NativeMessagingCallbacks m_callbacks;
    GCancellable* m_cancellable;
    GOutputStream* m_stdin = nullptr;
    GInputStream* m_stdout = nullptr;
    std::string m_incoming;
    std::deque<std::string> m_outgoing;
    size_t m_outgoing_bytes = 0;
    bool m_writing = false;
    bool m_closed = false;
    bool m_exited = false;
};

class AppNativeMessagingProvider final : public NativeMessagingProvider {
public:
    std::shared_ptr<NativeMessagingConnection>
    connect(const NativeMessagingRequest& request, NativeMessagingCallbacks callbacks, std::string* error) override
    {
        // Host names are lowercase dotted identifiers (Chrome's rule), which
        // also keeps them from naming paths.
        static const std::regex valid_name(R"(^[a-z0-9_]+(\.[a-z0-9_]+)*$)");
        if (!std::regex_match(request.application, valid_name)) {
            *error = "Invalid native messaging host name specified.";
            return nullptr;
        }

        // The extension's identity as the host's manifest names it.
        std::string extension_identity;
        if (request.extension_type == ExtensionType::chrome) {
            auto id = crx_extension_id(request.extension_package_path);
            if (!id) {
                *error = "Access to the specified native messaging host is forbidden.";
                return nullptr; // not from the store, so it has no id a host can allow
            }
            extension_identity = "chrome-extension://" + *id + "/";
        } else if (request.extension_type == ExtensionType::firefox) {
            auto id = gecko_id(request.manifest_json);
            if (!id) {
                *error = "Access to the specified native messaging host is forbidden.";
                return nullptr;
            }
            extension_identity = *id;
        } else {
            *error = "Native messaging is not supported for this extension.";
            return nullptr;
        }

        for (const auto& directory : host_directories(request.extension_type)) {
            const std::filesystem::path manifest_path = directory / (request.application + ".json");
            auto text = read_file(manifest_path);
            if (!text) continue;
            auto parsed = rfl::json::read<rfl::Generic>(*text);
            if (!parsed) continue;
            auto manifest = parsed->to_object();
            if (!manifest) continue;
            if (string_member(*manifest, "name").value_or("") != request.application
                || string_member(*manifest, "type").value_or("") != "stdio") {
                continue;
            }
            const auto allowed = string_list(*manifest,
                request.extension_type == ExtensionType::chrome ? "allowed_origins" : "allowed_extensions");
            if (std::find(allowed.begin(), allowed.end(), extension_identity) == allowed.end()) {
                *error = "Access to the specified native messaging host is forbidden.";
                return nullptr;
            }
            const std::string program = string_member(*manifest, "path").value_or("");
            if (program.empty() || program.front() != '/') {
                *error = "Invalid native messaging host manifest.";
                return nullptr;
            }

            // Chrome passes the caller's origin; Firefox the manifest path
            // and the add-on id.
            std::vector<const char*> argv{program.c_str()};
            const std::string manifest_arg = manifest_path.string();
            if (request.extension_type == ExtensionType::chrome) {
                argv.push_back(extension_identity.c_str());
            } else {
                argv.push_back(manifest_arg.c_str());
                argv.push_back(extension_identity.c_str());
            }
            argv.push_back(nullptr);
            GError* spawn_error = nullptr;
            GSubprocess* process = g_subprocess_newv(argv.data(),
                static_cast<GSubprocessFlags>(G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE),
                &spawn_error);
            if (!process) {
                *error = std::string("Failed to start native messaging host: ")
                    + (spawn_error ? spawn_error->message : "unknown error");
                g_clear_error(&spawn_error);
                return nullptr;
            }
            log_info("native messaging: started %s for %s", request.application.c_str(), extension_identity.c_str());
            auto connection = std::make_shared<HostConnection>(process, std::move(callbacks));
            connection->start();
            return connection;
        }
        *error = "Specified native messaging host not found.";
        return nullptr;
    }
};

} // namespace

NativeMessagingProvider*
app_native_messaging_provider()
{
    static AppNativeMessagingProvider provider;
    return &provider;
}

} // namespace orion
