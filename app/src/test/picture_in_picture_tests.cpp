// Unit tests for the picture-in-picture helper. Registered with CTest as
// orion_ui_picture_in_picture_tests; no display needed.

#include "ui_test_harness.h"
#include "util/picture_in_picture.h"

using namespace orion;
using namespace orion::test;

namespace {

std::string
test_parse()
{
    ORION_CHECK(expect_true("entered", parse_pip_result("entered") == PipResult::Entered));
    ORION_CHECK(expect_true("exited", parse_pip_result("exited") == PipResult::Exited));
    ORION_CHECK(expect_true("no-video", parse_pip_result("no-video") == PipResult::NoVideo));
    ORION_CHECK(expect_true("unsupported", parse_pip_result("unsupported") == PipResult::Unsupported));
    ORION_CHECK(expect_true("empty", parse_pip_result("") == PipResult::Unknown));
    return expect_true("garbage", parse_pip_result("Entered ") == PipResult::Unknown);
}

std::string
test_script_shape()
{
    std::string s = pip_toggle_script();
    ORION_CHECK(expect_true("is an expression", s.rfind("(function", 0) == 0));
    ORION_CHECK(expect_true("ends called", s.size() > 4 && s.substr(s.size() - 4) == "})()"));
    for (const char* word : {"'entered'", "'exited'", "'no-video'", "'unsupported'", "requestPictureInPicture"}) {
        ORION_CHECK(expect_true(word, s.find(word) != std::string::npos));
    }
    // Every result string the script can return must parse to a known value.
    for (const char* r : {"entered", "exited", "no-video", "unsupported"}) {
        ORION_CHECK(expect_true(r, parse_pip_result(r) != PipResult::Unknown));
    }
    return {};
}

} // namespace

int
main()
{
    return run_all({
        {"parse", test_parse},
        {"script_shape", test_script_shape},
    });
}
