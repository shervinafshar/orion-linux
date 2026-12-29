#pragma once

// Pure decision logic for the automatic HTTPS upgrade. No GLib, WebKit or
// settings access, so it can be unit tested (tests/logic_tests.cpp).

namespace orion::https_upgrade {

// How long an upgraded https:// load may take to start (first response bytes,
// i.e. WebKit's "committed" event) before the original http:// URI is loaded
// instead.
//
// 4 s: a healthy https server answers within one or two round trips (TCP + TLS
// handshake + first byte), well under a second on ordinary links. Hosts that
// do not listen on 443 usually drop the packets, and the OS connect timeout is
// 60 s or longer. 4 s is long enough that a slow mobile link or a distant
// server is not misread as "no https", and short enough that a typed http://
// URL does not look hung. It only applies to URLs the user typed as http://.
inline constexpr unsigned kFallbackTimeoutMs = 4000;

enum class UpgradeAction {
    // Load the URI as given.
    LoadHttp,
    // Load the https:// version.
    Upgrade,
    // The upgraded https:// load redirected back to http://. Remember the host
    // as http-only and load the http:// URI (prevents a redirect loop).
    RememberHttpOnlyAndLoadHttp,
};

struct UpgradeInput {
    bool uri_is_http{false};              // scheme is exactly http
    bool setting_enabled{true};           // browsing.automatic_https_upgrade
    bool setting_loaded{true};            // the setting was read; before that its value is unknown
    bool is_local_host{false};            // localhost, .local, private ranges
    bool is_ip_literal{false};
    bool has_default_port{true};          // no port, or port 80
    bool host_is_http_only{false};        // https failed earlier this session
    bool is_redirect{false};              // the navigation is a redirect
    bool redirect_is_from_our_upgrade{false}; // same host as the https URI we loaded
};

inline UpgradeAction
decide_upgrade(const UpgradeInput& in)
{
    if (!in.uri_is_http) return UpgradeAction::LoadHttp;
    if (!in.setting_loaded) return UpgradeAction::LoadHttp; // unknown: never upgrade (restored tabs load before the read returns)
    if (!in.setting_enabled) return UpgradeAction::LoadHttp;
    if (in.is_local_host || in.is_ip_literal || !in.has_default_port) return UpgradeAction::LoadHttp;
    if (in.host_is_http_only) return UpgradeAction::LoadHttp;
    if (in.is_redirect && in.redirect_is_from_our_upgrade) return UpgradeAction::RememberHttpOnlyAndLoadHttp;
    return UpgradeAction::Upgrade;
}

enum class FailureKind {
    // Connection refused, DNS failure, timeout, protocol error: https is not available.
    Network,
    // The server answered but its certificate is bad. Never downgrade: the
    // user must see the normal certificate error.
    Certificate,
};

inline bool
should_fall_back_after_failure(FailureKind kind)
{
    return kind == FailureKind::Network;
}

// Whether the fallback timer firing should load the http:// URI.
// load_started: the upgraded load has been committed (response received).
// upgrade_still_pending: the view is still on the upgraded URI (user did not navigate away).
// certificate_error_shown: a certificate error already ended the upgraded load.
inline bool
should_fall_back_on_timeout(bool load_started, bool upgrade_still_pending, bool certificate_error_shown)
{
    return !load_started && upgrade_still_pending && !certificate_error_shown;
}

} // namespace orion::https_upgrade
