#include "picture_in_picture.h"

namespace orion {

const char*
pip_toggle_script()
{
    return R"JS((function () {
  if (document.pictureInPictureElement && document.exitPictureInPicture) {
    document.exitPictureInPicture().catch(function () {});
    return 'exited';
  }
  var best = null, bestScore = -1;
  var videos = document.querySelectorAll('video');
  for (var i = 0; i < videos.length; i++) {
    var v = videos[i];
    var r = v.getBoundingClientRect();
    var w = Math.max(0, Math.min(r.right, window.innerWidth) - Math.max(r.left, 0));
    var h = Math.max(0, Math.min(r.bottom, window.innerHeight) - Math.max(r.top, 0));
    if (w * h <= 0 || v.disablePictureInPicture) continue;
    var playing = !v.paused && !v.ended && v.readyState > 2;
    var score = w * h + (playing ? 1e12 : 0);
    if (score > bestScore) { best = v; bestScore = score; }
  }
  if (!best) return 'no-video';
  if (document.pictureInPictureEnabled && best.requestPictureInPicture) {
    best.requestPictureInPicture().catch(function () {});
    return 'entered';
  }
  if (best.webkitSupportsPresentationMode && best.webkitSetPresentationMode &&
      best.webkitSupportsPresentationMode('picture-in-picture')) {
    best.webkitSetPresentationMode('picture-in-picture');
    return 'entered';
  }
  return 'unsupported';
})())JS";
}

PipResult
parse_pip_result(const std::string& script_result)
{
    if (script_result == "entered") return PipResult::Entered;
    if (script_result == "exited") return PipResult::Exited;
    if (script_result == "no-video") return PipResult::NoVideo;
    if (script_result == "unsupported") return PipResult::Unsupported;
    return PipResult::Unknown;
}

} // namespace orion
