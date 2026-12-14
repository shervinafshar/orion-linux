#pragma once

#include <core/native_messaging_provider.h>

namespace orion {

// Native messaging hosts as Chrome and Firefox find them on Linux: a JSON
// manifest named <host>.json in the browsers' NativeMessagingHosts /
// native-messaging-hosts folders, naming the program to start and the
// extensions it accepts. Chrome Web Store extensions are matched by their
// CRX id against allowed_origins, Firefox extensions by their add-on id
// against allowed_extensions. The host speaks length-prefixed JSON over
// stdin/stdout.
NativeMessagingProvider* app_native_messaging_provider();

} // namespace orion
