// Unit tests for the Float on Top helper. Registered with CTest as orion_ui_float_on_top_tests;
// no display needed.

#include "ui_test_harness.h"
#include "util/float_on_top.h"

#include <cstring>

using namespace orion;
using namespace orion::test;

namespace {

std::string
test_add()
{
    NetWmStateData d = net_wm_state_message(321, true);
    ORION_CHECK(expect_eq("action", d.l[0], 1));
    ORION_CHECK(expect_eq("atom", d.l[1], 321));
    ORION_CHECK(expect_eq("second property", d.l[2], 0));
    ORION_CHECK(expect_eq("source is application", d.l[3], 1));
    return expect_eq("unused", d.l[4], 0);
}

std::string
test_remove()
{
    NetWmStateData d = net_wm_state_message(321, false);
    ORION_CHECK(expect_eq("action", d.l[0], 0));
    return expect_eq("atom", d.l[1], 321);
}

std::string
test_text()
{
    ORION_CHECK(expect_true("heading", std::strlen(float_on_top_unsupported_heading()) > 0));
    std::string body = float_on_top_unsupported_body();
    return expect_true("mentions Always on Top", body.find("Always on Top") != std::string::npos);
}

} // namespace

int
main()
{
    return run_all({
        {"add", test_add},
        {"remove", test_remove},
        {"text", test_text},
    });
}
