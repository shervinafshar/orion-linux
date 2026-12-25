// Unit tests for orion::is_probably_url (the address bar's URL-or-search rule).
// Registered with CTest as orion_ui_url_detector_tests; no display needed.

#include "ui_test_harness.h"
#include "util/url_or_search_detector.h"

using namespace orion::test;

namespace {

std::string
all_urls(const std::vector<const char*>& inputs)
{
    for (const char* in : inputs) {
        if (!orion::is_probably_url(in)) return std::string("expected URL: '") + in + "'";
    }
    return {};
}

std::string
all_searches(const std::vector<const char*>& inputs)
{
    for (const char* in : inputs) {
        if (orion::is_probably_url(in)) return std::string("expected search: '") + in + "'";
    }
    return {};
}

std::string
test_schemes() { return all_urls({"https://example.com", "http://a", "ftp://host/file", "foo://bar", "file:///tmp/x"}); }

std::string
test_hostnames()
{
    return all_urls({"example.com", "www.example.com/path?q=1#f", "sub.domain.co.uk:8080", "a-b.example.org/x"});
}

std::string
test_ip_addresses() { return all_urls({"127.0.0.1", "192.168.1.1:8080", "[::1]", "::1", "2001:db8::1", "[2001:db8::1]"}); }

std::string
test_localhost() { return all_urls({"localhost", "localhost:3000", "localhost/path"}); }

std::string
test_searches()
{
    return all_searches({"", "hello", "hello world", "example.com is down", "what is c++", "foo.", ".com", "a.b",
        "1.2.3", "hello: world", "12345"});
}

std::string
test_space_wins_over_scheme() { return all_searches({"https://example.com is slow", " example.com"}); }

std::string
test_non_ipv6_colon_text() { return all_searches({"abc:def", "note:todo", "1:2:3"}); }

} // namespace

int
main()
{
    return run_all({
        {"schemes", test_schemes},
        {"hostnames", test_hostnames},
        {"ip_addresses", test_ip_addresses},
        {"localhost", test_localhost},
        {"searches", test_searches},
        {"space_wins_over_scheme", test_space_wins_over_scheme},
        {"non_ipv6_colon_text", test_non_ipv6_colon_text},
    });
}
