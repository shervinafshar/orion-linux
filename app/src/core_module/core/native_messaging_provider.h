#pragma once

#include <functional>
#include <memory>
#include <string>

#include <core/dto/extension_dto.h>

namespace orion {

// What an extension asked for with runtime.connectNative/sendNativeMessage.
// The host decides whether a native messaging host of that name exists and
// allows this extension (Chrome allowed_origins / Firefox allowed_extensions).
struct NativeMessagingRequest {
    std::string application;            // host name, e.g. "org.keepassxc.keepassxc_browser"
    ExtensionType extension_type = ExtensionType::not_set;
    std::string extension_package_path; // the installed .crx/.xpi/.zip
    std::string manifest_json;          // the extension's manifest.json
};

// One running native host. Messages are JSON texts.
class NativeMessagingConnection {
public:
    virtual ~NativeMessagingConnection() = default;
    virtual void post(const std::string& json) = 0;
    // Stops the host. on_closed is not called after close().
    virtual void close() = 0;
};

struct NativeMessagingCallbacks {
    std::function<void(const std::string& json)> on_message;
    std::function<void(const std::string& error)> on_closed; // the host exited or failed
};

// Host-implemented native messaging (same pattern as NotificationProvider),
// set with CoreApi::set_native_messaging_provider. Calls and callbacks run on
// the core main thread.
class NativeMessagingProvider {
public:
    virtual ~NativeMessagingProvider() = default;
    // Starts the host, or returns null with error set (no such host, or the
    // host does not allow this extension).
    virtual std::shared_ptr<NativeMessagingConnection> connect(
        const NativeMessagingRequest& request, NativeMessagingCallbacks callbacks, std::string* error) = 0;
};

} // namespace orion
