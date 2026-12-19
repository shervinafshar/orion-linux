#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include <map>
#include <optional>
#include <memory>

#include <common/src/coroutine.h>
#include <core/core_api.h>

namespace WebExtensions {

class WebExtensionsRuntimeImpl;

// Frame a content script message came from, set by the native call bridge
// for the duration of one synchronous dispatch. Web views are not frames, so
// the content script reports its own frame (see frame_sender_shim).
struct SenderFrame {
    int frame_id = 0;
    std::optional<int> parent_frame_id;
    std::string url;
};
// Script world prefix of the frame channel of an extension's content script
// frames (see
// frame_sender_shim); the world of one frame is the prefix plus its frame id.
std::string content_frame_world_prefix(const std::string& extension_id);

const std::optional<SenderFrame>& current_sender_frame();
void set_current_sender_frame(std::optional<SenderFrame> frame);

class RuntimeImpl : public v2::Runtime {
public:
    static std::string script_source_for_extension(WebExtension* extension);
    void set_profile_world(std::weak_ptr<orion::bridge::ProfileWorld> profile_world);
    void __sendMessageLocal(v2::Promise<rfl::Generic> promise, const rfl::Generic& message, const v2::SendMessageOptions* options) override;
    void __sendMessageExternal(v2::Promise<rfl::Generic> promise, const std::string& extension_id, const rfl::Generic& message, const v2::SendMessageOptions* options) override;
    void __sendMessageResponse(v2::Promise<void> promise, const std::string& request_id, const bool& responded, const rfl::Generic* response, const std::string* error) override;
    void __sendNativeMessage(v2::Promise<rfl::Generic> promise, const std::string& application, const rfl::Generic& message) override;
    void __portConnect(v2::Promise<void> promise, const std::string& socket, const v2::ConnectInfo* connect_info) override;
    void __portConnectExternal(v2::Promise<void> promise, const std::string& socket, const std::string& extension_id, const v2::ConnectInfo* connect_info) override;
    void __portConnectNative(v2::Promise<void> promise, const std::string& socket, const std::string& application) override;
    void __portReplayConnections(v2::Promise<std::vector<v2::RuntimeInternalMessageSender>> promise, const bool& external) override;
    void __portTakePendingMessages(v2::Promise<std::vector<rfl::Generic>> promise, const std::string& socket) override;
    void __portDisconnect(v2::Promise<void> promise, const std::string& socket) override;
    void __portPostMessage(v2::Promise<void> promise, const std::string& socket, const rfl::Generic& message) override;
    void setUninstallURL(v2::Promise<void> promise, const std::string* url) override;
    void getPlatformInfo(v2::Promise<v2::PlatformInfo> promise) override;
    void getBrowserInfo(v2::Promise<v2::BrowserInfo> promise) override;
    void reload(v2::Promise<void> promise) override;
    void openOptionsPage(v2::Promise<void> promise) override;

    // tabs.sendMessage: delivers to the calling extension's content scripts
    // in one frame of the given tab and resolves with the first response.
    // frame_id 0 or none is the top frame; a child frame (SenderFrame::frame_id)
    // must have reported itself and have a listener.
    void send_message_to_tab(
        v2::Promise<rfl::Generic> promise, int64_t tab_id, const rfl::Generic& message,
        std::optional<int> frame_id = std::nullopt);

private:
    detached_task reload_extension(
        std::weak_ptr<orion::bridge::ProfileWorld> profile_world,
        v2::Promise<void> promise);
    struct PendingMessage {
        v2::Promise<rfl::Generic> promise;
        size_t remaining_listeners;
        std::string target_extension_id;
    };
    struct PortConnection {
        std::string source_extension_id;
        std::string target_extension_id;
        std::weak_ptr<orion::bridge::WebViewBridge> source_webview;
        std::string source_script_world;
        v2::RuntimeInternalMessageSenderStorage sender;
        std::vector<rfl::Generic> pending_messages;
    };

    bool has_extension(const std::string& extension_id) const;
    v2::RuntimeInternalMessageSenderStorage sender_for(
        const std::string& extension_id,
        orion::bridge::WebViewBridge& webview) const;

    // Native messaging (runtime.connectNative / sendNativeMessage) through
    // CoreApi::native_messaging_provider().
    struct NativePort {
        std::string extension_id;
        std::shared_ptr<orion::NativeMessagingConnection> connection; // null while the host starts
        std::vector<std::string> outgoing;                            // posted before it started
    };
    using NativeMessageHandler = std::function<void(const rfl::Generic& message)>;
    using NativeClosedHandler = std::function<void(const std::string& error)>;
    // Starts application for extension_id; handlers run on the main thread
    // and are dropped once the runtime is gone.
    void start_native_host(
        const std::string& extension_id, const std::string& application,
        NativeMessageHandler on_message, NativeClosedHandler on_closed,
        std::function<void(std::shared_ptr<orion::NativeMessagingConnection>)> on_started);
    void close_native_port(const std::string& socket, const std::string& error, bool notify);

    std::weak_ptr<orion::bridge::ProfileWorld> m_profile_world;
    uint64_t m_next_request_id = 1;
    std::map<std::string, PendingMessage> m_pending_messages;
    std::map<std::string, PortConnection> m_ports;
    std::map<std::string, NativePort> m_native_ports; // by socket
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);

public:
    ~RuntimeImpl();
};

} // namespace WebExtensions
