// Tests for the camera and microphone capture indicator logic.

#include <string>

#include <core/capture_indicator.h>

#include "test_harness.h"

using namespace orion;

TEST(capture_state_from_int_maps_webkit_values)
{
    CHECK(capture_state_from_int(0) == CaptureState::none);
    CHECK(capture_state_from_int(1) == CaptureState::active);
    CHECK(capture_state_from_int(2) == CaptureState::muted);
    CHECK(capture_state_from_int(7) == CaptureState::none);
    CHECK(capture_state_from_int(-1) == CaptureState::none);
}

TEST(capture_indicator_visible_unless_none)
{
    CHECK(!capture_indicator_visible(CaptureState::none));
    CHECK(capture_indicator_visible(CaptureState::active));
    CHECK(capture_indicator_visible(CaptureState::muted));
}

TEST(capture_click_toggles_between_active_and_muted)
{
    CHECK(capture_state_after_click(CaptureState::active) == CaptureState::muted);
    CHECK(capture_state_after_click(CaptureState::muted) == CaptureState::active);
    CHECK(capture_state_after_click(CaptureState::none) == CaptureState::none);
}

TEST(capture_indicator_icons_differ_by_state)
{
    CHECK_EQ(std::string(capture_indicator_icon_name(CaptureDevice::camera, CaptureState::active)),
             std::string("camera-web-symbolic"));
    CHECK_EQ(std::string(capture_indicator_icon_name(CaptureDevice::camera, CaptureState::muted)),
             std::string("camera-disabled-symbolic"));
    CHECK_EQ(std::string(capture_indicator_icon_name(CaptureDevice::microphone, CaptureState::active)),
             std::string("audio-input-microphone-symbolic"));
    CHECK_EQ(std::string(capture_indicator_icon_name(CaptureDevice::microphone, CaptureState::muted)),
             std::string("microphone-disabled-symbolic"));
}
