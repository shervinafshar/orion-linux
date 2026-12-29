#pragma once

#include <string>

namespace orion {

// Outcome of running pip_toggle_script() in a page.
enum class PipResult {
    Entered,     // requestPictureInPicture() was called on the chosen <video>
    Exited,      // a picture-in-picture video was open and was closed
    NoVideo,     // the page has no usable <video>
    Unsupported, // the engine has no picture-in-picture API (WebKitGTK today)
    Unknown,     // the script returned something unexpected
};

// JavaScript for the current page. Returns "entered", "exited", "no-video" or "unsupported".
// Picks the playing <video> with the largest visible area, else the largest visible one.
const char* pip_toggle_script();

PipResult parse_pip_result(const std::string& script_result);

} // namespace orion
