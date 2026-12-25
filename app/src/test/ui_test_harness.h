#pragma once

// Minimal harness for the UI-layer unit tests (no display, no GTK main loop). Each test returns ""
// on success or a failure message. Same shape as orion_common_util_tests.

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace orion::test {

struct TestCase {
    const char* name;
    std::function<std::string()> run;
};

inline std::string
expect_eq(const char* what, const std::string& actual, const std::string& expected)
{
    if (actual == expected) return {};
    return std::string(what) + ": got '" + actual + "', expected '" + expected + "'";
}

inline std::string
expect_eq(const char* what, long long actual, long long expected)
{
    if (actual == expected) return {};
    return std::string(what) + ": got " + std::to_string(actual) + ", expected " + std::to_string(expected);
}

inline std::string
expect_true(const char* what, bool value)
{
    return value ? std::string() : std::string(what) + ": expected true";
}

inline std::string
expect_false(const char* what, bool value)
{
    return value ? std::string(what) + ": expected false" : std::string();
}

// Returns the message of the first failing check from the enclosing test
#define ORION_CHECK(expr) do { if (auto orion_e = (expr); !orion_e.empty()) return orion_e; } while (0)

inline int
run_all(const std::vector<TestCase>& tests)
{
    int failed = 0;
    for (const TestCase& test : tests) {
        std::string error = test.run();
        if (error.empty()) {
            std::printf("PASS %s\n", test.name);
        } else {
            std::printf("FAIL %s: %s\n", test.name, error.c_str());
            failed++;
        }
    }
    std::printf("%zu tests, %d failed\n", tests.size(), failed);
    return failed ? 1 : 0;
}

} // namespace orion::test
