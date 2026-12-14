#include "app_notification_provider.h"

#include <string>

#include <common/src/log.h>
#include <core/core_api.h>

namespace orion {

namespace {

constexpr const char* activate_action_name = "notification-activate";
// (source, source_id, notification_id, button_index); button_index -1 is a
// click on the notification body.
constexpr const char* activate_action_type = "(issi)";

std::string
gnotification_id(NotificationSource source, const std::string& source_id, const std::string& notification_id)
{
    return std::to_string(static_cast<int>(source)) + ":" + source_id + ":" + notification_id;
}

GVariant*
activate_target(const NotificationRequest& request, int button_index)
{
    return g_variant_new(activate_action_type,
        static_cast<int>(request.source),
        request.source_id.c_str(),
        request.notification_id.c_str(),
        button_index);
}

std::string
body_for(const NotificationRequest& request)
{
    std::string body = request.message;
    auto add_line = [&body](const std::string& line) {
        if (line.empty()) return;
        if (!body.empty()) body += "\n";
        body += line;
    };
    if (request.type == "list") {
        for (const auto& item : request.items) {
            add_line(item.title + ": " + item.message);
        }
    }
    if (request.type == "progress" && request.progress) {
        add_line(std::to_string(*request.progress) + "%");
    }
    add_line(request.context_message);
    return body;
}

GNotificationPriority
priority_for(const NotificationRequest& request)
{
    if (request.require_interaction || request.priority >= 2) return G_NOTIFICATION_PRIORITY_HIGH;
    if (request.priority < 0) return G_NOTIFICATION_PRIORITY_LOW;
    return G_NOTIFICATION_PRIORITY_NORMAL;
}

class GNotificationProvider final : public NotificationProvider {
public:
    GNotificationProvider(GApplication* app, CoreApi* core_api)
        : m_app(app), m_core_api(core_api)
    {
        GSimpleAction* action = g_simple_action_new(activate_action_name, G_VARIANT_TYPE(activate_action_type));
        g_signal_connect(action, "activate", G_CALLBACK(on_activate), this);
        g_action_map_add_action(G_ACTION_MAP(app), G_ACTION(action));
        g_object_unref(action);
    }

    Error
    show(const NotificationRequest& request) override
    {
        const std::string title = request.title.empty() ? std::string("Orion") : request.title;
        GNotification* notification = g_notification_new(title.c_str());
        const std::string body = body_for(request);
        if (!body.empty()) {
            g_notification_set_body(notification, body.c_str());
        }
        // http(s) icons would need a download; only local files are used.
        if (!request.icon_path.empty() && request.icon_path.front() == '/') {
            GFile* file = g_file_new_for_path(request.icon_path.c_str());
            GIcon* icon = g_file_icon_new(file);
            g_notification_set_icon(notification, icon);
            g_object_unref(icon);
            g_object_unref(file);
        }
        g_notification_set_priority(notification, priority_for(request));

        const std::string action = std::string("app.") + activate_action_name;
        g_notification_set_default_action_and_target_value(
            notification, action.c_str(), activate_target(request, -1));
        // Chrome allows two buttons.
        for (size_t i = 0; i < request.buttons.size() && i < 2; ++i) {
            g_notification_add_button_with_target_value(notification,
                request.buttons[i].title.c_str(), action.c_str(),
                activate_target(request, static_cast<int>(i)));
        }

        const std::string id = gnotification_id(request.source, request.source_id, request.notification_id);
        g_application_send_notification(m_app, id.c_str(), notification);
        g_object_unref(notification);

        // GNotification has no delivery confirmation; report it as shown.
        m_core_api->notification_event().notify(NotificationEvent{
            .type = NotificationEventType::Shown,
            .source = request.source,
            .source_id = request.source_id,
            .notification_id = request.notification_id,
            .button_index = -1,
            .by_user = false,
        });
        SUCCEED();
    }

    Error
    clear(NotificationSource source, const std::string& source_id, const std::string& notification_id) override
    {
        const std::string id = gnotification_id(source, source_id, notification_id);
        g_application_withdraw_notification(m_app, id.c_str());
        SUCCEED();
    }

private:
    static void
    on_activate(GSimpleAction*, GVariant* parameter, gpointer user_data)
    {
        auto* self = static_cast<GNotificationProvider*>(user_data);
        gint32 source = 0;
        const char* source_id = nullptr;
        const char* notification_id = nullptr;
        gint32 button_index = -1;
        g_variant_get(parameter, "(i&s&si)", &source, &source_id, &notification_id, &button_index);
        if (source < static_cast<int>(NotificationSource::Extension)
            || source > static_cast<int>(NotificationSource::Browser)) {
            return;
        }
        self->m_core_api->notification_event().notify(NotificationEvent{
            .type = button_index >= 0 ? NotificationEventType::ButtonClicked : NotificationEventType::Clicked,
            .source = static_cast<NotificationSource>(source),
            .source_id = source_id,
            .notification_id = notification_id,
            .button_index = button_index,
            .by_user = true,
        });
    }

    GApplication* m_app;
    CoreApi* m_core_api;
};

} // namespace

NotificationProvider*
app_notification_provider(GApplication* app, CoreApi* core_api)
{
    // Lives for the rest of the process, like the CoreApi it reports to.
    static GNotificationProvider* provider = new GNotificationProvider(app, core_api);
    return provider;
}

} // namespace orion
