// Unit tests for util/search_suggestions: when text may be sent for suggestions, building the
// suggestions URL, and parsing OpenSearch JSON responses. Registered with CTest as
// orion_ui_search_suggestions_tests; no display and no network.

#include "ui_test_harness.h"
#include "util/search_suggestions.h"

using namespace orion::test;
using orion::build_search_suggestions_url;
using orion::parse_search_suggestions;
using orion::should_fetch_search_suggestions;

namespace {

std::string
join(const std::vector<std::string>& items)
{
    std::string out;
    for (const auto& item : items) out += (out.empty() ? "" : "|") + item;
    return out;
}

std::string
test_should_fetch()
{
    ORION_CHECK(expect_true("plain word", should_fetch_search_suggestions("hello")));
    ORION_CHECK(expect_true("words", should_fetch_search_suggestions("what is c++")));
    ORION_CHECK(expect_false("empty", should_fetch_search_suggestions("")));
    ORION_CHECK(expect_false("blank", should_fetch_search_suggestions("   \t")));
    ORION_CHECK(expect_false("url", should_fetch_search_suggestions("https://example.com/a?b=1")));
    ORION_CHECK(expect_false("host", should_fetch_search_suggestions("example.com")));
    ORION_CHECK(expect_false("localhost", should_fetch_search_suggestions("localhost:3000")));
    ORION_CHECK(expect_false("ip", should_fetch_search_suggestions("192.168.0.1")));
    ORION_CHECK(expect_false("about:blank", should_fetch_search_suggestions("about:blank")));
    ORION_CHECK(expect_false("about:", should_fetch_search_suggestions("about:")));
    ORION_CHECK(expect_false("orion://", should_fetch_search_suggestions("orion://")));
    ORION_CHECK(expect_false("orion://settings", should_fetch_search_suggestions("orion://settings")));
    ORION_CHECK(expect_false("file:", should_fetch_search_suggestions("file:")));
    ORION_CHECK(expect_false("file path", should_fetch_search_suggestions("file:/etc/hosts")));
    ORION_CHECK(expect_false("data:", should_fetch_search_suggestions("data:text/html,hi")));
    ORION_CHECK(expect_false("javascript:", should_fetch_search_suggestions("javascript:alert(1)")));
    ORION_CHECK(expect_false("view-source:", should_fetch_search_suggestions("view-source:https")));
    ORION_CHECK(expect_false("chrome://", should_fetch_search_suggestions("chrome://version")));
    ORION_CHECK(expect_false("mailto:", should_fetch_search_suggestions("mailto:a@b.example")));
    ORION_CHECK(expect_false("upper-case scheme", should_fetch_search_suggestions("ABOUT:blank")));
    ORION_CHECK(expect_false("leading space", should_fetch_search_suggestions("  about:blank")));
    ORION_CHECK(expect_false("unknown scheme", should_fetch_search_suggestions("foo+bar.baz:thing")));
    ORION_CHECK(expect_true("text with colon and space", should_fetch_search_suggestions("note: buy milk")));
    ORION_CHECK(expect_true("digit first", should_fetch_search_suggestions("3:00 train")));
    ORION_CHECK(expect_true("about as a word", should_fetch_search_suggestions("about blank")));
    ORION_CHECK(expect_false("too long", should_fetch_search_suggestions(std::string(200, 'a'))));
    return expect_false("invalid utf-8", should_fetch_search_suggestions("abc\xff\xfe"));
}

std::string
test_build_url()
{
    ORION_CHECK(expect_eq("simple", build_search_suggestions_url("https://s.example/suggest?q=%s", "cats"),
        "https://s.example/suggest?q=cats"));
    ORION_CHECK(expect_eq("escapes reserved", build_search_suggestions_url("https://s.example/?q=%s&x=1", "a b&c=d#e/f"),
        "https://s.example/?q=a%20b%26c%3Dd%23e%2Ff&x=1"));
    ORION_CHECK(expect_eq("escapes percent and plus", build_search_suggestions_url("https://s.example/?q=%s", "100% c++"),
        "https://s.example/?q=100%25%20c%2B%2B"));
    ORION_CHECK(expect_eq("utf-8", build_search_suggestions_url("https://s.example/?q=%s", "caf\xc3\xa9"),
        "https://s.example/?q=caf%C3%A9"));
    ORION_CHECK(expect_eq("only first placeholder", build_search_suggestions_url("https://s.example/?q=%s&r=%s", "x"),
        "https://s.example/?q=x&r=%s"));
    ORION_CHECK(expect_eq("http allowed", build_search_suggestions_url("http://s.example/?q=%s", "x"),
        "http://s.example/?q=x"));
    return {};
}

std::string
test_build_url_refused()
{
    ORION_CHECK(expect_eq("no placeholder", build_search_suggestions_url("https://s.example/?q=", "x"), ""));
    ORION_CHECK(expect_eq("empty template", build_search_suggestions_url("", "x"), ""));
    ORION_CHECK(expect_eq("file scheme", build_search_suggestions_url("file:///etc/%s", "x"), ""));
    ORION_CHECK(expect_eq("javascript scheme", build_search_suggestions_url("javascript:%s", "x"), ""));
    ORION_CHECK(expect_eq("blank query", build_search_suggestions_url("https://s.example/?q=%s", "  "), ""));
    return {};
}

std::string
test_parse_opensearch()
{
    ORION_CHECK(expect_eq("basic", join(parse_search_suggestions(R"(["ca",["cat","car","cab"]])", "ca")), "cat|car|cab"));
    ORION_CHECK(expect_eq("extra elements ignored",
        join(parse_search_suggestions(R"(["ca",["cat","car"],["d1","d2"],["u1","u2"]])", "ca")), "cat|car"));
    ORION_CHECK(expect_eq("whitespace", join(parse_search_suggestions(" [ \"ca\" , [ \"cat\" ,\n\"car\" ] ] ", "ca")), "cat|car"));
    ORION_CHECK(expect_eq("empty list", join(parse_search_suggestions(R"(["ca",[]])", "ca")), ""));
    ORION_CHECK(expect_eq("echo dropped, case-insensitive", join(parse_search_suggestions(R"(["Ca",["CA","cat"]])", "ca")), "cat"));
    ORION_CHECK(expect_eq("empty and blank entries dropped", join(parse_search_suggestions(R"(["a",["", "  ","ab"]])", "a")), "ab"));
    ORION_CHECK(expect_eq("non-string entries skipped",
        join(parse_search_suggestions(R"(["a",["ab",1,null,{"k":[1,2]},["x"],"ac"]])", "a")), "ab|ac"));
    ORION_CHECK(expect_eq("query not a string", join(parse_search_suggestions(R"([null,["ab"]])", "a")), "ab"));
    return {};
}

std::string
test_parse_escapes()
{
    ORION_CHECK(expect_eq("quote and backslash", join(parse_search_suggestions(R"(["a",["a\"b","c\\d"]])", "a")), "a\"b|c\\d"));
    ORION_CHECK(expect_eq("slash and newline", join(parse_search_suggestions(R"(["a",["a\/b","c\nd"]])", "a")), "a/b|c\nd"));
    ORION_CHECK(expect_eq("unicode escape", join(parse_search_suggestions(R"(["a",["caf\u00e9"]])", "a")), "caf\xc3\xa9"));
    ORION_CHECK(expect_eq("surrogate pair", join(parse_search_suggestions(R"(["a",["\ud83d\ude00"]])", "a")), "\xf0\x9f\x98\x80"));
    ORION_CHECK(expect_eq("lone surrogate rejects all", join(parse_search_suggestions(R"(["a",["\ud83d"]])", "a")), ""));
    return expect_eq("raw utf-8 kept", join(parse_search_suggestions("[\"a\",[\"caf\xc3\xa9\"]]", "a")), "caf\xc3\xa9");
}

std::string
test_parse_limit()
{
    std::string body = R"(["a",[)";
    for (int i = 0; i < 20; i++) body += (i ? "," : "") + std::string("\"s") + std::to_string(i) + "\"";
    body += "]]";
    return expect_eq("capped", parse_search_suggestions(body, "a").size(), (long long)orion::kMaxSuggestionRows);
}

std::string
test_parse_invalid()
{
    for (const char* body : {"", "[]", "{}", "null", "\"x\"", "[\"a\"]", "[\"a\",\"b\"]", "[\"a\",{}]", "[\"a\",[\"b\"",
             "[\"a\",[\"b\",]]", "[\"a\",[\"b\" \"c\"]]", "[\"a\",[\"b\\x\"]]", "<html>not json</html>",
             "{\"suggestions\":[\"a\"]}"}) {
        auto result = parse_search_suggestions(body, "a");
        if (!result.empty()) return std::string("accepted invalid body: ") + body;
    }
    // deeply nested input must not overflow the stack
    std::string deep = "[\"a\",[" + std::string(10000, '[') + std::string(10000, ']') + "]]";
    return expect_eq("deep nesting", join(parse_search_suggestions(deep, "a")), "");
}

} // namespace

int
main()
{
    return run_all({
        {"should_fetch", test_should_fetch},
        {"build_url", test_build_url},
        {"build_url_refused", test_build_url_refused},
        {"parse_opensearch", test_parse_opensearch},
        {"parse_escapes", test_parse_escapes},
        {"parse_limit", test_parse_limit},
        {"parse_invalid", test_parse_invalid},
    });
}
