// Unit tests for the "Reopen All Windows from Last Session" selection logic.
// Registered with CTest as orion_ui_last_session_tests; no display needed.

#include "ui_test_harness.h"
#include "util/last_session.h"

using namespace orion::test;

namespace {

struct W {
    int id;
    bool is_private = false;
    bool has_ui_window = false;
};

std::string
ids_of(const std::vector<W>& ws)
{
    std::string s;
    for (const W& w : ws) s += std::to_string(w.id) + ",";
    return s;
}

std::string
test_remember_skips_private_and_closed()
{
    std::vector<W> ws = {{1, false, true}, {2, true, true}, {3, false, false}, {4, false, true}};
    auto ids = orion::select_last_session_window_ids(ws);
    ORION_CHECK(expect_eq("count", (long long)ids.size(), 2));
    ORION_CHECK(expect_eq("first", ids[0], 1));
    return expect_eq("second", ids[1], 4);
}

std::string
test_reopen_skips_open_private_unknown()
{
    std::vector<W> existing = {{1}, {2}, {3, true}, {4}, {5}};
    std::vector<int> remembered = {1, 2, 3, 4};
    auto open = [](int id){ return id == 2; };
    auto out = orion::select_last_session_windows_to_reopen(existing, remembered, open);
    return expect_eq("reopened", ids_of(out), "1,4,");
}

std::string
test_reopen_no_duplicates_and_empty()
{
    std::vector<W> existing = {{1}, {1}};
    auto out = orion::select_last_session_windows_to_reopen(existing, std::vector<int>{1}, [](int){ return false; });
    ORION_CHECK(expect_eq("dedupe", (long long)out.size(), 1));
    auto none = orion::select_last_session_windows_to_reopen(existing, std::vector<int>{}, [](int){ return false; });
    return expect_eq("empty", (long long)none.size(), 0);
}

} // namespace

int
main()
{
    return run_all({
        {"remember_skips_private_and_closed", test_remember_skips_private_and_closed},
        {"reopen_skips_open_private_unknown", test_reopen_skips_open_private_unknown},
        {"reopen_no_duplicates_and_empty", test_reopen_no_duplicates_and_empty},
    });
}
