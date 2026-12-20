#pragma once

// Pure decision logic for getUserMedia permission requests. No GTK or WebKit, so it
// can be unit tested (core/tests/small_logic_tests.cpp).

#include <core/dto/settings_dto.h>

namespace orion {

enum class UserMediaDecision {
    allow,
    deny,
    ask,
};

inline UserMediaDecision
user_media_decision_for_camera(settings::CameraWebsiteSetting setting)
{
    switch (setting) {
        case settings::CameraWebsiteSetting::allow: return UserMediaDecision::allow;
        case settings::CameraWebsiteSetting::deny: return UserMediaDecision::deny;
        default: return UserMediaDecision::ask;
    }
}

inline UserMediaDecision
user_media_decision_for_microphone(settings::MicrophoneWebsiteSetting setting)
{
    switch (setting) {
        case settings::MicrophoneWebsiteSetting::allow: return UserMediaDecision::allow;
        case settings::MicrophoneWebsiteSetting::deny: return UserMediaDecision::deny;
        default: return UserMediaDecision::ask;
    }
}

// A request for camera and microphone together. WebKit cannot grant only one track of a
// request, so a stored deny for either device denies the whole request. Both stored as
// allow grants without a prompt. Anything else (unset or ask for either one) prompts once.
inline UserMediaDecision
combine_camera_and_microphone_decisions(UserMediaDecision camera, UserMediaDecision microphone)
{
    if (camera == UserMediaDecision::deny || microphone == UserMediaDecision::deny) {
        return UserMediaDecision::deny;
    }
    if (camera == UserMediaDecision::allow && microphone == UserMediaDecision::allow) {
        return UserMediaDecision::allow;
    }
    return UserMediaDecision::ask;
}

inline UserMediaDecision
decide_user_media_request(
    bool wants_camera, bool wants_microphone,
    settings::CameraWebsiteSetting camera, settings::MicrophoneWebsiteSetting microphone)
{
    if (wants_camera && wants_microphone) {
        return combine_camera_and_microphone_decisions(
            user_media_decision_for_camera(camera), user_media_decision_for_microphone(microphone));
    }
    if (wants_camera) return user_media_decision_for_camera(camera);
    if (wants_microphone) return user_media_decision_for_microphone(microphone);
    return UserMediaDecision::ask;
}

// What "Always Allow" and "Never" store for a request: the camera setting, the microphone
// setting, or both for a combined request.
struct UserMediaPersistTargets {
    bool camera = false;
    bool microphone = false;
};

inline UserMediaPersistTargets
user_media_persist_targets(bool wants_camera, bool wants_microphone)
{
    return { wants_camera, wants_microphone };
}

} // namespace orion
