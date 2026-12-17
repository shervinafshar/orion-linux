// Unit tests for pure-logic helpers in orion_common (strings, CSV, URI, number formatting).
// Registered with CTest as orion_common_util_tests; no display or network needed.

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include <src/csv_util.h>
#include <src/format_util.h>
#include <src/string_util.h>
#include <src/uri.h>

namespace {

struct TestCase {
    const char* name;
    std::function<std::string()> run; // empty string on success, failure message otherwise
};

std::string
expect_eq(const char* what, const std::string& actual, const std::string& expected)
{
    if (actual == expected) return {};
    return std::string(what) + ": got '" + actual + "', expected '" + expected + "'";
}

std::string
test_str_trim()
{
    std::string s = "  \t hello world \n";
    orion::str::trim(&s);
    if (auto e = expect_eq("trim", s, "hello world"); !e.empty()) return e;
    std::string l = "  x ";
    orion::str::ltrim(&l);
    if (auto e = expect_eq("ltrim", l, "x "); !e.empty()) return e;
    std::string r = "  x ";
    orion::str::rtrim(&r);
    return expect_eq("rtrim", r, "  x");
}

std::string
test_str_split_join_roundtrip()
{
    auto parts = orion::str::split("a,b,,c", ',');
    if (parts.size() != 4) return "split: expected 4 parts, got " + std::to_string(parts.size());
    if (parts[2] != "") return "split: middle part should be empty";
    return expect_eq("join", orion::str::join(parts, ','), "a,b,,c");
}

std::string
test_str_case_insensitive()
{
    if (!orion::str::equals_case_insensitive("Orion", "oRION")) return "equals_case_insensitive should match";
    if (orion::str::equals_case_insensitive("Orion", "Orions")) return "different lengths must not be equal";
    if (!orion::str::contains_case_insensitive("Hello World", "lo wo")) return "contains_case_insensitive should match";
    if (orion::str::contains_case_insensitive("Hello", "xyz")) return "contains_case_insensitive false positive";
    return {};
}

std::string
test_str_escape_regex_and_replace_all()
{
    if (auto e = expect_eq("escape_regex", orion::str::escape_regex("a.b*c"), "a\\.b\\*c"); !e.empty()) return e;
    std::string s = "aXbXc";
    orion::str::replace_all(&s, "X", "--");
    return expect_eq("replace_all", s, "a--b--c");
}

std::string
test_str_try_parse_int64()
{
    int64_t v = 0;
    if (orion::str::try_parse_int64("-1234", &v)) return "valid integer should parse";
    if (v != -1234) return "parsed value mismatch: " + std::to_string(v);
    if (!orion::str::try_parse_int64("12abc", &v)) return "trailing garbage should fail";
    if (!orion::str::try_parse_int64("", &v)) return "empty string should fail";
    return {};
}

std::string
test_csv_escape_field()
{
    if (auto e = expect_eq("plain", orion::escape_csv_field("abc", ','), "abc"); !e.empty()) return e;
    if (auto e = expect_eq("delimiter", orion::escape_csv_field("a,b", ','), "\"a,b\""); !e.empty()) return e;
    return expect_eq("quote", orion::escape_csv_field("say \"hi\"", ','), "\"say \"\"hi\"\"\"");
}

std::string
test_csv_parse_quoted_rows()
{
    std::vector<std::vector<std::string>> rows;
    const std::string input = "name,note\r\n\"Doe, J\",\"line1\nline2\"\n\"q\"\"x\",plain\n";
    if (auto err = orion::parse_csv(input, ',', &rows)) return err.to_string();
    if (rows.size() != 3) return "expected 3 rows, got " + std::to_string(rows.size());
    if (auto e = expect_eq("quoted comma", rows[1][0], "Doe, J"); !e.empty()) return e;
    if (auto e = expect_eq("embedded newline", rows[1][1], "line1\nline2"); !e.empty()) return e;
    return expect_eq("escaped quote", rows[2][0], "q\"x");
}

std::string
test_csv_escape_parse_roundtrip()
{
    const std::string fields[] = {"plain", "with;semi", "with \"quote\"", "multi\nline"};
    std::string line;
    for (size_t i = 0; i < 4; ++i) {
        if (i) line += ';';
        line += orion::escape_csv_field(fields[i], ';');
    }
    line += '\n';
    std::vector<std::vector<std::string>> rows;
    if (auto err = orion::parse_csv(line, ';', &rows)) return err.to_string();
    if (rows.size() != 1 || rows[0].size() != 4) return "roundtrip: unexpected shape";
    for (size_t i = 0; i < 4; ++i) {
        if (rows[0][i] != fields[i]) return "roundtrip mismatch at field " + std::to_string(i);
    }
    return {};
}

std::string
test_format_integer_non_breaking_spaces()
{
    using orion::format::format_integer_with_non_breaking_spaces;
    if (auto e = expect_eq("small", format_integer_with_non_breaking_spaces(999), "999"); !e.empty()) return e;
    if (auto e = expect_eq("thousands", format_integer_with_non_breaking_spaces(1234567),
                           "1\xC2\xA0" "234\xC2\xA0" "567");
        !e.empty())
        return e;
    return expect_eq("negative", format_integer_with_non_breaking_spaces(-1000), "-1\xC2\xA0" "000");
}

std::string
test_uri_parse_components()
{
    auto uri = orion::Uri::parse_strict("https://www.example.com/path/to?key=value&a=b#section");
    if (auto e = expect_eq("scheme", uri.scheme(), "https"); !e.empty()) return e;
    if (auto e = expect_eq("authority", uri.authority(), "www.example.com"); !e.empty()) return e;
    if (auto e = expect_eq("path", uri.path(), "/path/to"); !e.empty()) return e;
    if (auto e = expect_eq("query", uri.query(), "key=value&a=b"); !e.empty()) return e;
    if (auto e = expect_eq("fragment", uri.fragment(), "section"); !e.empty()) return e;
    if (uri.known_scheme() != orion::Uri::Scheme::https) return "known_scheme should be https";
    return {};
}

std::string
test_uri_known_schemes()
{
    using S = orion::Uri::Scheme;
    if (orion::Uri::parse_strict("http://a.com/").known_scheme() != S::http) return "http";
    if (orion::Uri::parse_strict("file:///tmp/x.txt").known_scheme() != S::file) return "file";
    if (orion::Uri::parse_strict("moz-extension://abc/page.html").known_scheme() != S::moz_extension)
        return "moz-extension";
    if (orion::Uri::parse_strict("chrome-extension://abc/page.html").known_scheme() != S::chrome_extension)
        return "chrome-extension";
    return {};
}

std::string
test_uri_encode_and_copy_with_path()
{
    if (auto e = expect_eq("encode", orion::Uri::encode("a b&c"), "a%20b%26c"); !e.empty()) return e;
    auto base = orion::Uri::parse_strict("https://example.com/old?x=1");
    auto copy = base.copy_with_path("/new");
    if (auto e = expect_eq("copy path", copy.path(), "/new"); !e.empty()) return e;
    return expect_eq("copy authority", copy.authority(), "example.com");
}

} // namespace

int
main()
{
    const std::vector<TestCase> tests = {
        {"str_trim", test_str_trim},
        {"str_split_join_roundtrip", test_str_split_join_roundtrip},
        {"str_case_insensitive", test_str_case_insensitive},
        {"str_escape_regex_and_replace_all", test_str_escape_regex_and_replace_all},
        {"str_try_parse_int64", test_str_try_parse_int64},
        {"csv_escape_field", test_csv_escape_field},
        {"csv_parse_quoted_rows", test_csv_parse_quoted_rows},
        {"csv_escape_parse_roundtrip", test_csv_escape_parse_roundtrip},
        {"format_integer_non_breaking_spaces", test_format_integer_non_breaking_spaces},
        {"uri_parse_components", test_uri_parse_components},
        {"uri_known_schemes", test_uri_known_schemes},
        {"uri_encode_and_copy_with_path", test_uri_encode_and_copy_with_path},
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
