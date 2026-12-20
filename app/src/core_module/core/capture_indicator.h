#pragma once

// Pure logic for the camera and microphone "in use" indicator. No GTK or WebKit, so it can be
// unit tested (core/tests/capture_indicator_tests.cpp). The integer values match
// WebKitMediaCaptureState (NONE = 0, ACTIVE = 1, MUTED = 2).

namespace orion {

enum class CaptureState {
    none = 0,
    active = 1,
    muted = 2,
};

inline CaptureState
capture_state_from_int(int value)
{
    switch (value) {
        case 1: return CaptureState::active;
        case 2: return CaptureState::muted;
        default: return CaptureState::none;
    }
}

// The indicator stays visible while capture is muted so the user can unmute it.
inline bool
capture_indicator_visible(CaptureState state)
{
    return state != CaptureState::none;
}

// A click mutes active capture and unmutes muted capture. With no capture there is nothing to do.
inline CaptureState
capture_state_after_click(CaptureState state)
{
    switch (state) {
        case CaptureState::active: return CaptureState::muted;
        case CaptureState::muted: return CaptureState::active;
        default: return CaptureState::none;
    }
}

enum class CaptureDevice {
    camera,
    microphone,
};

inline const char*
capture_indicator_icon_name(CaptureDevice device, CaptureState state)
{
    bool muted = state == CaptureState::muted;
    if (device == CaptureDevice::camera)
        return muted ? "camera-disabled-symbolic" : "camera-web-symbolic";
    return muted ? "microphone-disabled-symbolic" : "audio-input-microphone-symbolic";
}

} // namespace orion
