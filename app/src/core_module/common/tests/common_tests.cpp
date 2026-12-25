// Standalone runner for orion_common unit tests, registered with CTest.
// Each test returns success/failure synchronously; the process exits
// non-zero if any test fails.

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include <src/error.h>
#include <src/crypto_test.h>
#include <src/enum_reflect_test.h>
#include <src/punycode_test.h>
#include <src/run_loop.h>

namespace {

struct TestCase {
    const char* name;
    std::function<std::string()> run; // returns empty string on success, failure message otherwise
};

std::string
from_error(const orion::Error& err)
{
    return err ? err.to_string() : std::string();
}

std::string
run_loop_repository_skips_expired_impl()
{
    orion::RunLoopRepository repo;
    auto live = repo.add(uv_thread_self(), orion::ThreadType::disk);
    {
        auto gone = repo.add(uv_thread_self(), orion::ThreadType::network);
        if (repo.all_run_loops().size() != 2) return "expected 2 live run loops";
    } // `gone` expires; the repository holds only a weak_ptr
    if (repo.all_run_loops().size() != 1) return "expired run loop was not skipped";
    if (repo.any(orion::ThreadType::network)) return "any() returned an expired run loop";
    if (repo.any(orion::ThreadType::disk) != live) return "any() lost the live run loop";
    repo.remove(live.get()); // also purges the expired entry
    if (!repo.all_run_loops().empty()) return "remove() left entries behind";
    return {};
}

// RunLoop's destructor reads tls_thread_type(), so this thread needs a run loop.
std::string
run_loop_repository_skips_expired()
{
    auto main_loop = orion::RunLoop::init_main_loop();
    std::string failure = run_loop_repository_skips_expired_impl();
    main_loop->request_stop_main([] {});
    while (main_loop->pump()) {
    }
    return failure;
}

} // namespace

int
main()
{
    const std::vector<TestCase> tests = {
        {"punycode", [] { return from_error(orion::punycode::run_punycode_tests()); }},
        {"crypto", [] { return from_error(orion::crypto::run_crypto_tests()); }},
        {"run_loop_repository_skips_expired", run_loop_repository_skips_expired},
        {"enum_reflect", [] {
            return orion::enum_reflect::enum_reflect_test() == 0 ? std::string() : std::string("returned non-zero");
        }},
    };

    int failed = 0;
    for (const auto& test : tests) {
        const std::string failure = test.run();
        if (failure.empty()) {
            std::printf("[PASS] %s\n", test.name);
        } else {
            std::printf("[FAIL] %s: %s\n", test.name, failure.c_str());
            ++failed;
        }
    }

    std::printf("%zu passed, %d failed\n", tests.size() - failed, failed);
    return failed == 0 ? 0 : 1;
}
