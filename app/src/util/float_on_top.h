#pragma once

// Float on Top: keep a window above others.
//
// X11: the window manager honors a _NET_WM_STATE client message with _NET_WM_STATE_ABOVE
// (EWMH). Wayland: no xdg-shell request, portal or GTK4 API lets a client ask for
// always-on-top, so the feature is unavailable there. Only the display-independent parts are
// here so they can be unit tested without a display.

namespace orion {

// EWMH _NET_WM_STATE actions (data.l[0] of the client message).
constexpr long NET_WM_STATE_REMOVE = 0;
constexpr long NET_WM_STATE_ADD = 1;

struct NetWmStateData {
    long l[5];
};

// Payload of the _NET_WM_STATE client message that adds or removes `state_atom`
// (here _NET_WM_STATE_ABOVE). Source indication 1 = normal application.
NetWmStateData net_wm_state_message(unsigned long state_atom, bool enable);

// Short text for the dialog shown once when the compositor has no always-on-top API.
const char* float_on_top_unsupported_heading();
const char* float_on_top_unsupported_body();

} // namespace orion
