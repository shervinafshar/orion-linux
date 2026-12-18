#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "test_harness.h"

namespace orion_test {

std::vector<Case>&
registry()
{
    static std::vector<Case> cases;
    return cases;
}

namespace {
int g_failures_in_case = 0;
}

void
fail(const std::string& message, const char* file, int line)
{
    g_failures_in_case++;
    std::fprintf(stderr, "  %s:%d: %s\n", file, line, message.c_str());
}

int failure_count() { return g_failures_in_case; }

} // namespace orion_test

int
main(int argc, char** argv)
{
    int failed = 0;
    int ran = 0;
    int skipped = 0;
    for (const auto& c : orion_test::registry()) {
        if (argc > 1 && std::strstr(c.name.c_str(), argv[1]) == nullptr) continue;
        if (c.name.rfind("DISABLED_", 0) == 0 && std::getenv("ORION_TEST_RUN_DISABLED") == nullptr) { std::printf("skip %s\n", c.name.c_str()); skipped++; continue; }
        const int before = orion_test::failure_count();
        c.fn();
        ran++;
        if (orion_test::failure_count() != before) {
            failed++;
            std::fprintf(stderr, "FAIL %s\n", c.name.c_str());
        } else {
            std::printf("ok   %s\n", c.name.c_str());
        }
    }
    std::printf("%d tests, %d failed, %d disabled\n", ran, failed, skipped);
    return failed == 0 && ran > 0 ? 0 : 1;
}
