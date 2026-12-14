#pragma once

#include <gio/gio.h>

#include <core/notification_provider.h>

namespace orion {

class CoreApi;

// Desktop notifications through GNotification (the notification portal in a
// sandbox, org.freedesktop.Notifications otherwise). Clicks and button
// presses come back through an app action and are reported to the core with
// CoreApi::notification_event(). GNotification cannot observe dismissals, so
// no Closed event is reported for them.
NotificationProvider* app_notification_provider(GApplication* app, CoreApi* core_api);

} // namespace orion
