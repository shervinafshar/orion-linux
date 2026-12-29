// Unit tests for pure-logic helpers in orion_common that util_tests.cpp does not reach:
// base64, JSON field escaping, JSON-array-to-CSV, CSV-to-HTML, more string helpers, Error,
// uuid, time helpers, Defer, StrongTypedef, coalesce, CrossThreadQueue
// and Observable bookkeeping. Registered with CTest as orion_common_logic_tests.
// No display, network, threads or sleeps.

#include <cstdio>
#include <cstring>
#include <chrono>
#include <functional>
#include <limits>
#include <optional>
#include <map>
#include <regex>
#include <stdexcept>
#include <string>
#include <thread>
#ifndef _WIN32
#include <poll.h>
#endif
#include <vector>

#include <src/coalesce.h>
#include <src/conversion_util.h>
#include <src/cross_thread_queue.h>
#include <src/csv_util.h>
#include <src/defer.h>
#include <src/error.h>
#include <src/https_upgrade_policy.h>
#include <src/json_util.h>
#include <src/observable.h>
#include <src/run_loop.h>
#include <src/single_thread_map.h>
#include <src/strong_types.h>
#include <src/string_util.h>
#include <src/time_util.h>
#include <src/uuid.h>

namespace {

struct TestCase {
    const char* name;
    std::function<std::string()> run; // empty string on success, failure message otherwise
};

#define CHECK_TRUE(cond) \
    do { if (!(cond)) return std::string(__func__) + ":" + std::to_string(__LINE__) + ": check failed: " #cond; } while (0)

#define CHECK_EQ(actual, expected) \
    do { \
        const auto a__ = (actual); const auto e__ = (expected); \
        if (!(a__ == e__)) return std::string(__func__) + ":" + std::to_string(__LINE__) + ": " #actual " != " #expected; \
    } while (0)

// ---- base64 ----------------------------------------------------------------------------------

std::string
test_base64_rfc4648_vectors()
{
    const std::pair<const char*, const char*> vectors[] = {
        {"", ""}, {"f", "Zg=="}, {"fo", "Zm8="}, {"foo", "Zm9v"},
        {"foob", "Zm9vYg=="}, {"fooba", "Zm9vYmE="}, {"foobar", "Zm9vYmFy"},
    };
    for (const auto& [plain, encoded] : vectors) {
        CHECK_EQ(orion::base64_encode(std::string(plain)), std::string(encoded));
        CHECK_EQ(orion::base64_decode(encoded), std::string(plain));
    }
    return {};
}

std::string
test_base64_binary_roundtrip_with_nul()
{
    std::string bin;
    for (int i = 0; i < 256; ++i) bin.push_back(static_cast<char>(i));
    bin.push_back('\0');
    const std::string enc = orion::base64_encode(bin);
    CHECK_EQ(enc.size() % 4, size_t(0));
    CHECK_EQ(orion::base64_decode(enc), bin);
    const unsigned char raw[] = {0x00, 0xff};
    CHECK_EQ(orion::base64_encode(raw, 2), std::string("AP8="));
    return {};
}

std::string
test_base64_decode_tolerates_noise()
{
    // whitespace and invalid characters are skipped, '=' ends the input
    CHECK_EQ(orion::base64_decode("Zm9v\nYmFy"), std::string("foobar"));
    CHECK_EQ(orion::base64_decode(" Z m 9 v "), std::string("foo"));
    CHECK_EQ(orion::base64_decode("Zg==Zm9v"), std::string("f"));
    CHECK_EQ(orion::base64_decode("!!!!"), std::string());
    return {};
}

std::string
test_base64url()
{
    const std::string bin("\xfb\xff", 2);
    CHECK_EQ(orion::base64_encode(bin), std::string("+/8="));
    CHECK_EQ(orion::base64url_encode(bin), std::string("-_8"));
    CHECK_EQ(orion::base64url_decode("-_8"), bin);
    // padding is restored for every remainder
    CHECK_EQ(orion::base64url_decode("Zg"), std::string("f"));
    CHECK_EQ(orion::base64url_decode("Zm8"), std::string("fo"));
    CHECK_EQ(orion::base64url_decode("Zm9v"), std::string("foo"));
    CHECK_EQ(orion::base64url_encode("f"), std::string("Zg"));
    CHECK_EQ(orion::base64url_encode(""), std::string());
    return {};
}

// ---- JSON field escaping ---------------------------------------------------------------------

std::string
test_json_escape_field()
{
    CHECK_EQ(orion::escape_json_field(""), std::string("\"\""));
    CHECK_EQ(orion::escape_json_field("plain"), std::string("\"plain\""));
    CHECK_EQ(orion::escape_json_field("a\"b\\c"), std::string("\"a\\\"b\\\\c\""));
    CHECK_EQ(orion::escape_json_field("\b\f\n\r\t"), std::string("\"\\b\\f\\n\\r\\t\""));
    CHECK_EQ(orion::escape_json_field(std::string("\x01\x1f", 2)), std::string("\"\\u0001\\u001f\""));
    // bytes >= 0x80 (UTF-8) are passed through untouched
    CHECK_EQ(orion::escape_json_field("caf\xc3\xa9"), std::string("\"caf\xc3\xa9\""));
    return {};
}

std::string
test_json_unescape_field()
{
    CHECK_EQ(orion::unescape_json_field("\"a\\\"b\\\\c\""), std::string("a\"b\\c"));
    CHECK_EQ(orion::unescape_json_field("a\\n\\t\\r\\b\\f\\/"), std::string("a\n\t\r\b\f/"));
    // quotes are only stripped when both are present
    CHECK_EQ(orion::unescape_json_field("\"abc"), std::string("\"abc"));
    CHECK_EQ(orion::unescape_json_field("\""), std::string("\""));
    CHECK_EQ(orion::unescape_json_field("\"\""), std::string());
    // unknown escape keeps the escaped character
    CHECK_EQ(orion::unescape_json_field("\\q"), std::string("q"));
    // trailing lone backslash is kept
    CHECK_EQ(orion::unescape_json_field("ab\\"), std::string("ab\\"));
    return {};
}

std::string
test_json_unescape_unicode()
{
    CHECK_EQ(orion::unescape_json_field("\\u0041"), std::string("A"));
    CHECK_EQ(orion::unescape_json_field("\"x\\u0041y\""), std::string("xAy"));
    CHECK_EQ(orion::unescape_json_field("\\u00e9"), std::string("\xc3\xa9"));      // 2-byte UTF-8
    CHECK_EQ(orion::unescape_json_field("\\u20ac"), std::string("\xe2\x82\xac")); // 3-byte UTF-8
    // truncated escape: literal 'u' followed by the remaining characters
    CHECK_EQ(orion::unescape_json_field("\\u12"), std::string("u12"));
    // non-hex digits cannot be parsed and become '?'
    CHECK_EQ(orion::unescape_json_field("\\uzzzz"), std::string("?"));
    return {};
}

std::string
test_json_escape_unescape_roundtrip()
{
    const std::string samples[] = {"", "x", "he said \"hi\"", "a\\b", "line1\nline2\ttab", std::string("\x02", 1)};
    for (const auto& s : samples) {
        CHECK_EQ(orion::unescape_json_field(orion::escape_json_field(s)), s);
    }
    return {};
}

std::string
test_json_unescape_char_plain_and_terminator()
{
    orion::UnescapeState st = orion::Normal;
    std::string hex;
    CHECK_EQ(orion::unescape_json_char('a', st, hex), 'a');
    CHECK_TRUE(st == orion::Normal);
    // a lone backslash only switches state
    CHECK_EQ(orion::unescape_json_char('\\', st, hex), '\0');
    CHECK_TRUE(st == orion::InEscape);
    // an unknown escape character returns itself and resets the state
    CHECK_EQ(orion::unescape_json_char('q', st, hex), 'q');
    CHECK_TRUE(st == orion::Normal);
    // an unescaped quote ends the string
    CHECK_EQ(orion::unescape_json_char('"', st, hex), '\0');
    CHECK_TRUE(st == orion::End);
    return {};
}

// ---- JSON 2D array to CSV --------------------------------------------------------------------

std::string
run_json_to_csv(const std::string& json, char delim, std::vector<std::string>* rows, orion::Error* err)
{
    *err = orion::json_array_to_csv(json, delim, [rows](const std::string& r) { rows->push_back(r); });
    return {};
}

std::string
test_json_array_to_csv_basic()
{
    std::vector<std::string> rows;
    orion::Error err;
    run_json_to_csv(R"([["name","age"],["bob","3"],["al","40"]])", ';', &rows, &err);
    CHECK_TRUE(!err);
    CHECK_EQ(rows.size(), size_t(3));
    CHECK_EQ(rows[0], std::string("name;age"));
    CHECK_EQ(rows[1], std::string("bob;3"));
    CHECK_EQ(rows[2], std::string("al;40"));
    return {};
}

std::string
test_json_array_to_csv_whitespace_unquoted_and_empty_values()
{
    std::vector<std::string> rows;
    orion::Error err;
    run_json_to_csv("[ [ \"a\" , \"b\" ] ,\n [ 1, \"\" ] ]", ',', &rows, &err);
    CHECK_TRUE(!err);
    CHECK_EQ(rows.size(), size_t(2));
    CHECK_EQ(rows[0], std::string("a,b"));
    CHECK_EQ(rows[1], std::string("1,"));
    return {};
}

std::string
test_json_array_to_csv_quotes_values_with_delimiter()
{
    std::vector<std::string> rows;
    orion::Error err;
    run_json_to_csv(R"([["h1","h2"],["a,b","c"]])", ',', &rows, &err);
    CHECK_TRUE(!err);
    CHECK_EQ(rows.size(), size_t(2));
    CHECK_EQ(rows[1], std::string("\"a,b\",c"));
    return {};
}

std::string
test_json_array_to_csv_errors()
{
    orion::Error err;
    std::vector<std::string> rows;
    run_json_to_csv("", ',', &rows, &err);
    CHECK_TRUE(err && err.code() == orion::ErrorCode::argument);
    run_json_to_csv("[[\"a\"],[\"b\"]", ',', &rows, &err); // unterminated outer array
    CHECK_TRUE(err && err.code() == orion::ErrorCode::invalid_format);
    run_json_to_csv("[[]]", ',', &rows, &err); // empty header row
    CHECK_TRUE(err && err.code() == orion::ErrorCode::invalid_format);
    run_json_to_csv("[[[\"a\"]]]", ',', &rows, &err); // 3 dimensions
    CHECK_TRUE(err && err.code() == orion::ErrorCode::invalid_format);
    run_json_to_csv("[[a b]]", ',', &rows, &err); // whitespace inside unquoted value
    CHECK_TRUE(err && err.code() == orion::ErrorCode::invalid_format);
    run_json_to_csv("[[ab\"c\"]]", ',', &rows, &err); // quote inside unquoted value
    CHECK_TRUE(err && err.code() == orion::ErrorCode::invalid_format);
    run_json_to_csv("x[[\"a\"]]", ',', &rows, &err); // junk before the array
    CHECK_TRUE(err && err.code() == orion::ErrorCode::invalid_format);
    // null callback is refused
    auto e = orion::json_array_to_csv("[[\"a\"]]", ',', nullptr);
    CHECK_TRUE(e && e.code() == orion::ErrorCode::assert);
    return {};
}

// ---- CSV to HTML -----------------------------------------------------------------------------

std::string
test_csv_to_html()
{
    orion::Error err;
    const std::string html = orion::csv_to_html("name,note\nbob,<b>&'\n\"say \"\"hi\"\"\",x\n\n", err);
    CHECK_TRUE(!err);
    CHECK_TRUE(html.find("<th>name</th>") != std::string::npos);
    CHECK_TRUE(html.find("<th>note</th>") != std::string::npos);
    CHECK_TRUE(html.find("<td>bob</td>") != std::string::npos);
    CHECK_TRUE(html.find("<td>&lt;b&gt;&amp;&#39;</td>") != std::string::npos);
    CHECK_TRUE(html.find("<td>say &quot;hi&quot;</td>") != std::string::npos);
    CHECK_TRUE(html.find("<thead>") != std::string::npos);
    CHECK_TRUE(html.find("</table>") != std::string::npos);
    // empty lines do not produce rows: header + two data rows only
    size_t trs = 0;
    for (size_t p = html.find("<tr>"); p != std::string::npos; p = html.find("<tr>", p + 1)) ++trs;
    CHECK_EQ(trs, size_t(3));
    return {};
}

std::string
test_csv_to_html_bad_input_reports_error()
{
    orion::Error err;
    const std::string html = orion::csv_to_html("a,b\n\"unclosed,2\n", err);
    CHECK_TRUE(err && err.code() == orion::ErrorCode::invalid_format);
    CHECK_TRUE(html.empty());
    return {};
}

// ---- more CSV edge cases ---------------------------------------------------------------------

std::string
test_csv_parse_edge_cases()
{
    std::vector<std::vector<std::string>> rows;
    CHECK_TRUE(!orion::parse_csv("a,b\r\nc,d\r\n", ',', &rows));
    CHECK_EQ(rows.size(), size_t(2));
    CHECK_EQ(rows[1][1], std::string("d"));

    rows.clear();
    CHECK_TRUE(!orion::parse_csv("a,,c\n,\n", ',', &rows)); // empty fields, empty rows skipped
    CHECK_EQ(rows.size(), size_t(2));
    CHECK_EQ(rows[0].size(), size_t(3));
    CHECK_EQ(rows[0][1], std::string());

    rows.clear();
    CHECK_TRUE(!orion::parse_csv("\"a\"\"b\",\"c\nd\"", ',', &rows));
    CHECK_EQ(rows.size(), size_t(1));
    CHECK_EQ(rows[0][0], std::string("a\"b"));
    CHECK_EQ(rows[0][1], std::string("c\nd"));

    rows.clear();
    auto e = orion::parse_csv("\"abc\"x,1", ',', &rows);
    CHECK_TRUE(e && e.code() == orion::ErrorCode::invalid_format);
    e = orion::parse_csv("ab\"c\",1", ',', &rows);
    CHECK_TRUE(e && e.code() == orion::ErrorCode::invalid_format);
    e = orion::parse_csv("\"open", ',', &rows);
    CHECK_TRUE(e && e.code() == orion::ErrorCode::invalid_format);
    e = orion::parse_csv("a", ',', static_cast<std::vector<std::vector<std::string>>*>(nullptr));
    CHECK_TRUE(e);

    // custom delimiter and escaping of CR
    rows.clear();
    CHECK_TRUE(!orion::parse_csv("a;b,c\n", ';', &rows));
    CHECK_EQ(rows[0][1], std::string("b,c"));
    CHECK_EQ(orion::escape_csv_field("a\rb", ','), std::string("\"a\rb\""));
    CHECK_EQ(orion::escape_csv_field("", ','), std::string());
    return {};
}

std::string
test_split_csv_to_rows()
{
    std::vector<std::string> rows;
    auto e = orion::split_csv_to_rows("h1,h2\nv1,v2\n", [&](const std::string& r) { rows.push_back(r); });
    CHECK_TRUE(!e);
    CHECK_TRUE(!rows.empty());
    CHECK_EQ(rows[0], std::string("h1,h2"));
    CHECK_EQ(rows[1], std::string("v1,v2"));

    // the callback variant with row number can stop the iteration with an error
    size_t seen = 0;
    e = orion::split_csv_to_rows("a\nb\nc\n", [&](const std::string&, size_t) -> orion::Error {
        ++seen;
        return seen == 2 ? MAKE_ERROR(orion::ErrorCode::cancelled, "stop") : OK;
    });
    CHECK_TRUE(e && e.code() == orion::ErrorCode::cancelled);
    CHECK_EQ(seen, size_t(2));
    return {};
}

// ---- string helpers --------------------------------------------------------------------------

std::string
test_str_format_repeat_join()
{
    CHECK_EQ(orion::str::format("%d-%s-%03d", 5, "x", 7), std::string("5-x-007"));
    CHECK_EQ(orion::str::format("%s", ""), std::string());
    const std::string big(2000, 'z');
    CHECK_EQ(orion::str::format("%s", big.c_str()), big);
    CHECK_EQ(orion::str::repeat("ab", 3), std::string("ababab"));
    CHECK_EQ(orion::str::repeat("ab", 0), std::string());
    CHECK_EQ(orion::str::repeat("", 5), std::string());
    CHECK_EQ(orion::str::join_strings({}, ","), std::string());
    CHECK_EQ(orion::str::join_strings({"a"}, ","), std::string("a"));
    CHECK_EQ(orion::str::join_strings({"a", "b", "c"}, ", "), std::string("a, b, c"));
    return {};
}

std::string
test_str_split_edge_cases()
{
    auto p = orion::str::split("a,,b", ',');
    CHECK_EQ(p.size(), size_t(3));
    CHECK_EQ(p[1], std::string());
    CHECK_EQ(orion::str::split("", ',').size(), size_t(0));
    // a trailing delimiter does not produce a trailing empty element
    CHECK_EQ(orion::str::split("a,b,", ',').size(), size_t(2));
    CHECK_EQ(orion::str::split(",a", ',').size(), size_t(2));
    CHECK_EQ(orion::str::join({}, ','), std::string());
    CHECK_EQ(orion::str::join({"x"}, ','), std::string("x"));
    CHECK_EQ(orion::str::join({"x", "", "y"}, '/'), std::string("x//y"));
    return {};
}

std::string
test_str_case_and_ascii()
{
    std::string s = "MiXed 123 \xc3\x89";
    orion::str::to_lower(&s);
    CHECK_EQ(s, std::string("mixed 123 \xc3\x89")); // non-ASCII bytes are untouched
    orion::str::to_upper(&s);
    CHECK_EQ(s, std::string("MIXED 123 \xc3\x89"));
    CHECK_TRUE(orion::str::is_ascii(""));
    CHECK_TRUE(orion::str::is_ascii("plain ascii 123"));
    CHECK_TRUE(!orion::str::is_ascii("caf\xc3\xa9"));
    CHECK_TRUE(orion::str::contains_case_insensitive("Hello", ""));
    CHECK_TRUE(!orion::str::contains_case_insensitive("", "a"));
    CHECK_TRUE(!orion::str::contains_case_insensitive("abc", "abcd"));
    CHECK_TRUE(!orion::str::equals_case_insensitive("abc", "abcd"));
    CHECK_TRUE(orion::str::equals_case_insensitive("", ""));
    return {};
}

std::string
test_str_try_parse_int64_edges()
{
    int64_t v = 0;
    CHECK_TRUE(!orion::str::try_parse_int64("+5", &v));
    CHECK_EQ(v, int64_t(5));
    CHECK_TRUE(!orion::str::try_parse_int64("-9223372036854775808", &v));
    CHECK_EQ(v, std::numeric_limits<int64_t>::min());
    CHECK_TRUE(!orion::str::try_parse_int64("9223372036854775807", &v));
    CHECK_EQ(v, std::numeric_limits<int64_t>::max());
    v = 77;
    CHECK_TRUE(orion::str::try_parse_int64("9223372036854775808", &v));
    CHECK_TRUE(orion::str::try_parse_int64("", &v));
    CHECK_TRUE(orion::str::try_parse_int64("12 ", &v));
    CHECK_TRUE(orion::str::try_parse_int64("0x10", &v));
    CHECK_TRUE(orion::str::try_parse_int64("1.5", &v));
    CHECK_EQ(v, int64_t(77)); // untouched on failure
    auto e = orion::str::try_parse_int64("1", nullptr);
    CHECK_TRUE(e && e.code() == orion::ErrorCode::argument);
    return {};
}

std::string
test_str_replace_and_remove()
{
    std::string s = "aaa";
    orion::str::replace_all(&s, "a", "aa"); // replacement contains the pattern: must not loop
    CHECK_EQ(s, std::string("aaaaaa"));
    orion::str::replace_all(&s, "", "x"); // empty pattern is a no-op
    CHECK_EQ(s, std::string("aaaaaa"));
    orion::str::replace_all(nullptr, "a", "b"); // must not crash
    s = "a.b.c";
    orion::str::replace_all(&s, ".", "");
    CHECK_EQ(s, std::string("abc"));

    CHECK_EQ(orion::str::remove_all_occurrences_of_substring_in_string("abcabc", "b"), std::string("acac"));
    CHECK_EQ(orion::str::remove_all_occurrences_of_substring_in_string("aaa", "aa"), std::string("a"));
    CHECK_EQ(orion::str::remove_all_occurrences_of_substring_in_string("abc", ""), std::string("abc"));
    CHECK_EQ(orion::str::remove_all_occurrences_of_substring_in_string("abc", "abc"), std::string());
    CHECK_EQ(orion::str::remove_all_occurrences_of_substring_in_string("abc", "zzz"), std::string("abc"));

    CHECK_EQ(orion::str::count_occurences_of_char("a,b,,c", ','), 3ul);
    CHECK_EQ(orion::str::count_occurences_of_char("", ','), 0ul);
    CHECK_EQ(orion::str::escape_regex("a.b*c(d)[e]{f}|g^h$i+j?k\\"),
        std::string("a\\.b\\*c\\(d\\)\\[e\\]\\{f\\}\\|g\\^h\\$i\\+j\\?k\\\\"));
    return {};
}

std::string
test_str_misc()
{
    CHECK_EQ(orion::str::ptr_to_hex(nullptr), std::string("0x0"));
    CHECK_EQ(orion::str::ptr_to_hex(reinterpret_cast<const void*>(0xabc)), std::string("0xabc"));
    CHECK_EQ(orion::str::strnlen0(nullptr, 5), size_t(0));
    CHECK_EQ(orion::str::strnlen0("abc", 2), size_t(2));
    CHECK_EQ(orion::str::strnlen0("abc", 10), size_t(3));
    CHECK_EQ(orion::str::strip_diacritics("plain ascii"), std::string("plain ascii"));

    CHECK_EQ(orion::str::copy_and_replace_newlines("a\r\nb\nc", '|'), std::string("|a|b|c"));
    CHECK_EQ(orion::str::copy_and_replace_newlines("", '|'), std::string());
    static_assert(orion::str::static_format_length("ab{}cd") == 4);
    static_assert(orion::str::static_format_length("{{x}}") == 3);
    static_assert(orion::str::static_format_length("a{b{c}d}e") == 2);
    static_assert(orion::str::static_format_length("") == 0);

    std::string t = " \t\r\n";
    orion::str::trim(&t);
    CHECK_EQ(t, std::string());
    std::string empty;
    orion::str::trim(&empty);
    CHECK_EQ(empty, std::string());
    return {};
}

std::string
test_str_escape_for_js()
{
    CHECK_EQ(orion::str::escape_string_for_js("abc"), std::string("\"abc\""));
    CHECK_EQ(orion::str::escape_string_for_js("a\"b\\c\nd"), std::string("\"a\\\"b\\\\c\\nd\""));
    CHECK_EQ(orion::str::escape_string_for_js(""), std::string("\"\""));
    return {};
}

std::string
test_str_placeholders()
{
    const orion::str::PlaceholderMap dict = {{"name", "World"}, {"x", "1"}};
    using orion::str::parse_string_prepend_append_and_replace_placeholders;
    CHECK_EQ(parse_string_prepend_append_and_replace_placeholders("Hello %name%!", "[", "]", dict, false),
        std::string("[Hello World!]"));
    CHECK_EQ(parse_string_prepend_append_and_replace_placeholders("%x%%x%", "", "", dict, false), std::string("11"));
    // unknown keys, over-long keys and unmatched percent signs are kept verbatim
    CHECK_EQ(parse_string_prepend_append_and_replace_placeholders("%zz% rest", "", "", dict, false), std::string("%zz% rest"));
    CHECK_EQ(parse_string_prepend_append_and_replace_placeholders("%toolongkey%", "", "", dict, false), std::string("%toolongkey%"));
    CHECK_EQ(parse_string_prepend_append_and_replace_placeholders("50% off", "", "", dict, false), std::string("50% off"));
    CHECK_EQ(parse_string_prepend_append_and_replace_placeholders("100% sure %name%", "", "", dict, false),
        std::string("100% sure World"));
    CHECK_EQ(parse_string_prepend_append_and_replace_placeholders("", "<", ">", dict, false), std::string("<>"));
    // empty dictionary: nothing can match
    CHECK_EQ(parse_string_prepend_append_and_replace_placeholders("%a%", "", "", {}, false), std::string("%a%"));
    // backticks are escaped in both the template and the substituted value
    const orion::str::PlaceholderMap bt = {{"v", "x`y"}};
    CHECK_EQ(parse_string_prepend_append_and_replace_placeholders("`a%v%`", "", "", bt, true),
        std::string("\\`ax\\`y\\`"));
    CHECK_EQ(parse_string_prepend_append_and_replace_placeholders("`a%v%`", "", "", bt, false),
        std::string("`ax`y`"));
    return {};
}

// ---- Error -----------------------------------------------------------------------------------

orion::Error
failing_inner()
{
    RAISE(orion::ErrorCode::not_found, "missing %d", 42);
}

orion::Error
failing_outer()
{
    VERIFY(failing_inner());
    SUCCEED();
}

orion::Error
check_positive(int x)
{
    RAISE_CHECK(x > 0, "x must be positive");
    SUCCEED();
}

std::string
test_error_basics()
{
    orion::Error ok;
    CHECK_TRUE(!ok);
    CHECK_TRUE(ok.code() == orion::ErrorCode::ok);
    CHECK_EQ(ok.code_name(), std::string("ErrorCode::ok"));
    CHECK_EQ(ok.to_string(), std::string("ErrorCode::ok"));
    CHECK_TRUE(!orion::Error::ok());

    auto e = failing_inner();
    CHECK_TRUE(e);
    CHECK_TRUE(e.code() == orion::ErrorCode::not_found);
    CHECK_EQ(e.message(), std::string("missing 42"));
    CHECK_EQ(e.code_name(), std::string("ErrorCode::not_found"));
    CHECK_EQ(e.trace().size(), size_t(1));
    CHECK_TRUE(e.to_string().find("missing 42") != std::string::npos);
    return {};
}

std::string
test_error_wrap_and_compare()
{
    auto inner = failing_inner();
    auto outer = failing_outer();
    CHECK_TRUE(outer);
    CHECK_EQ(outer.trace().size(), size_t(2)); // origin plus the VERIFY site
    CHECK_TRUE(outer == inner);                // trace is ignored by ==
    CHECK_TRUE(!(outer != inner));
    CHECK_TRUE(inner != orion::Error());
    auto other = orion::Error(orion::ErrorCode::not_found, std::string("different"), "f.cpp", 1);
    CHECK_TRUE(other != inner);
    auto code_only = orion::Error(orion::ErrorCode::io, std::string("missing 42"), "f.cpp", 1);
    CHECK_TRUE(code_only != inner);

    auto wrapped = orion::wrap_error(inner, "w.cpp", 9);
    CHECK_EQ(wrapped.trace().size(), size_t(2));
    CHECK_EQ(wrapped.trace().back().file, std::string("w.cpp"));
    CHECK_EQ(wrapped.trace().back().line, 9);
    CHECK_EQ(inner.trace().size(), size_t(1)); // original is not modified

    wrapped.set_message("changed");
    CHECK_EQ(wrapped.message(), std::string("changed"));
    return {};
}

std::string
test_error_code_names_and_checks()
{
    auto unknown = orion::Error(static_cast<orion::ErrorCode>(9999), std::string("x"), "f", 1);
    CHECK_EQ(unknown.code_name(), std::string("9999"));
    CHECK_TRUE(!check_positive(1));
    auto e = check_positive(0);
    CHECK_TRUE(e && e.code() == orion::ErrorCode::assert);
    CHECK_TRUE(e.message().find("x must be positive") != std::string::npos);
    CHECK_EQ(orion::sprintf_to_string("%s=%d", "a", 3), std::string("a=3"));
    CHECK_EQ(orion::sprintf_to_string("%s", ""), std::string());
    return {};
}

// ---- uuid ------------------------------------------------------------------------------------

std::string
test_uuid_shape_and_determinism()
{
    const std::regex shape("^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$");
    for (int i = 0; i < 20; ++i) {
        CHECK_TRUE(std::regex_match(orion::generate_uuid_v4(), shape));
    }
    CHECK_TRUE(orion::generate_uuid_v4() != orion::generate_uuid_v4());

    const std::string a = orion::generate_uuid_v4("seed");
    CHECK_TRUE(std::regex_match(a, shape));
    CHECK_EQ(a, orion::generate_uuid_v4("seed"));
    CHECK_TRUE(a != orion::generate_uuid_v4("seed2"));
    CHECK_TRUE(std::regex_match(orion::generate_uuid_v4(""), shape));
    // seeds longer than 16 bytes wrap around the buffer
    CHECK_TRUE(std::regex_match(orion::generate_uuid_v4(std::string(100, 'q')), shape));
    return {};
}

// ---- time ------------------------------------------------------------------------------------

std::string
test_time_day_helpers()
{
    using orion::UnixTimeUtc64;
    CHECK_EQ(orion::tm::to_day(UnixTimeUtc64(0)), int64_t(0));
    CHECK_EQ(orion::tm::to_day(UnixTimeUtc64(86399)), int64_t(0));
    CHECK_EQ(orion::tm::to_day(UnixTimeUtc64(86400)), int64_t(1));
    CHECK_EQ(orion::tm::to_day(UnixTimeUtc64(-1)), int64_t(-1)); // floors toward the past
    CHECK_EQ(orion::tm::to_day(UnixTimeUtc64(-86400)), int64_t(-1));
    CHECK_EQ(orion::tm::to_day(UnixTimeUtc64(-86401)), int64_t(-2));

    CHECK_TRUE(orion::tm::is_same_day(UnixTimeUtc64(0), UnixTimeUtc64(86399)));
    CHECK_TRUE(!orion::tm::is_same_day(UnixTimeUtc64(86399), UnixTimeUtc64(86400)));
    CHECK_TRUE(!orion::tm::is_same_day(UnixTimeUtc64(-1), UnixTimeUtc64(0)));

    CHECK_EQ(orion::tm::duration_seconds(UnixTimeUtc64(100), UnixTimeUtc64(40)), int64_t(60));
    CHECK_EQ(orion::tm::duration_seconds(UnixTimeUtc64(40), UnixTimeUtc64(100)), int64_t(-60));

    const auto now = orion::tm::unix_time_utc64_now();
    CHECK_TRUE(now.value > 1700000000); // after Nov 2023
    CHECK_TRUE(orion::tm::is_today_utc(now));
    CHECK_TRUE(!orion::tm::is_today_utc(UnixTimeUtc64(0)));
    CHECK_TRUE(orion::tm::is_same_day(now, now));
    return {};
}

// ---- Defer, StrongTypedef, coalesce ----------------------------------------------------------

std::string
test_defer()
{
    std::vector<int> order;
    {
        defer([&] { order.push_back(1); });
        defer([&] { order.push_back(2); });
        order.push_back(0);
    }
    // body first, then deferred calls in reverse order of declaration
    CHECK_EQ(order.size(), size_t(3));
    CHECK_EQ(order[0], 0);
    CHECK_EQ(order[1], 2);
    CHECK_EQ(order[2], 1);

    bool ran = false;
    {
        orion::Defer d([&] { ran = true; });
        d.cancel();
    }
    CHECK_TRUE(!ran);
    return {};
}

std::string
test_strong_typedef()
{
    using orion::UnixTimeUtc64;
    UnixTimeUtc64 a(5), b(7);
    CHECK_TRUE(a < b);
    CHECK_TRUE(a <= a);
    CHECK_TRUE(a != b);
    CHECK_TRUE(a == UnixTimeUtc64(5));
    a = int64_t(9);
    CHECK_EQ(a.value, int64_t(9));
    CHECK_EQ(static_cast<const int64_t&>(a), int64_t(9));
    CHECK_EQ(UnixTimeUtc64().value, int64_t(0) + UnixTimeUtc64().value); // default constructible
    CHECK_EQ(orion::UnixTimeUtc64Max.value, std::numeric_limits<int64_t>::max());
    // distinct tags are distinct types
    static_assert(!std::is_same_v<orion::FontSize, orion::BookmarkFolderId>);
    static_assert(!std::is_convertible_v<int64_t, orion::FontSize>); // construction is explicit
    return {};
}

std::string
test_coalesce_helpers()
{
    CHECK_EQ(coalesce(0, 0, 5, 7), 5);
    CHECK_EQ(coalesce(3), 3);
    CHECK_EQ(coalesce(0, 0), 0);
    const char* none = nullptr;
    CHECK_EQ(std::string(coalesce<const char*>(none, none, "x")), std::string("x"));

    std::optional<int> some = 4, empty;
    CHECK_EQ(value_or_default(some), 4);
    CHECK_EQ(value_or_default(empty), 0);
    auto v = vectorify(some);
    CHECK_TRUE(v.has_value() && v->size() == 1 && (*v)[0] == 4);
    CHECK_TRUE(!vectorify(empty).has_value());
    return {};
}

// ---- CrossThreadQueue (non-blocking paths only) ----------------------------------------------

std::string
test_cross_thread_queue()
{
    orion::CrossThreadQueue<int> q;
    CHECK_TRUE(q.empty());
    CHECK_EQ(q.pop(), 0);                       // empty: default value
    CHECK_EQ(q.peek(), 0);
    CHECK_EQ(q.wait_for_and_pop(std::chrono::milliseconds(0)), 0);
    CHECK_EQ(q.wait_for_a_peek(std::chrono::milliseconds(0)), 0);

    q.push(1);
    q.push(2);
    q.push(3);
    CHECK_TRUE(!q.empty());
    CHECK_EQ(q.peek(), 1);
    CHECK_EQ(q.wait_for_a_peek(std::chrono::milliseconds(0)), 1);
    CHECK_EQ(q.pop(), 1);                       // FIFO
    CHECK_EQ(q.pop([](int x) { return x * 10; }), 20);
    CHECK_EQ(q.wait_and_pop(), 3);              // returns immediately when non-empty
    CHECK_TRUE(q.empty());

    q.push(1);
    q.push(2);
    q.clear_and_push(9);
    CHECK_EQ(q.pop(), 9);
    CHECK_TRUE(q.empty());

    q.push(7);
    CHECK_EQ(q.wait_for_and_pop(std::chrono::milliseconds(0)), 7);
    return {};
}

// ---- Observable bookkeeping (no dispatch) ----------------------------------------------------

std::string
test_observable_registration()
{
    orion::Observable<int> obs;
    CHECK_EQ(obs.observer_count(), size_t(0));
    auto a = obs.add_observer([](const int&) {});
    auto b = obs.add_observer([](const int&) {});
    CHECK_TRUE(a.value != 0 && b.value != 0);
    CHECK_TRUE(a != b);
    CHECK_EQ(obs.observer_count(), size_t(2));
    auto ids = obs.observer_ids();
    CHECK_EQ(ids.size(), size_t(2));

    // re-registering the same id replaces the observer instead of adding another one
    obs.add_observer(a, [](const int&) {});
    CHECK_EQ(obs.observer_count(), size_t(2));

    obs.remove_observer(orion::ObserverId(0)); // id 0 is invalid and ignored
    CHECK_EQ(obs.observer_count(), size_t(2));
    obs.remove_observer(orion::ObserverId(999999999)); // unknown id is ignored
    CHECK_EQ(obs.observer_count(), size_t(2));

    obs.remove_observer(a);
    CHECK_EQ(obs.observer_count(), size_t(1));
    obs.clear_observer(&b);
    CHECK_EQ(b.value, size_t(0));
    CHECK_EQ(obs.observer_count(), size_t(0));
    obs.clear_observer(&b); // clearing an already cleared id is harmless
    obs.clear_observer(nullptr);
    CHECK_TRUE(obs.observer_ids().empty());

    // ids are unique across observables
    orion::Observable<> other;
    auto c = other.add_observer([]() {});
    auto d = obs.add_observer([](const int&) {});
    CHECK_TRUE(c != d);
    other.remove_observer_and_reset(&c);
    CHECK_EQ(c.value, size_t(0));
    obs.remove_observer(d);
    return {};
}

// Notification goes through dispatch() onto the observer's thread. The test thread is the main
// thread of a RunLoop created in main(), so notifications are delivered by pumping that loop.
void
pump_until(orion::RunLoop& loop, const std::function<bool()>& done)
{
    for (int i = 0; i < 1000 && !done(); ++i) {
        loop.pump();
    }
}

std::string
test_observable_notify_delivers_args_and_filters()
{
    auto& loop = orion::RunLoop::current();
    orion::Observable<int, std::string> obs;
    std::vector<std::string> got_a, got_b;
    auto a = obs.add_observer([&](const int& n, const std::string& s) { got_a.push_back(std::to_string(n) + s); });
    auto b = obs.add_observer(
        [&](const int& n, const std::string& s) { got_b.push_back(std::to_string(n) + s); },
        [](const int& n, const std::string&) { return n % 2 == 0; });
    obs.add_observer(orion::ObserverId(12345678), nullptr); // an observer without callback is skipped

    obs.notify(1, "x");
    obs.notify(2, "y");
    pump_until(loop, [&] { return got_a.size() == 2 && got_b.size() == 1; });
    CHECK_EQ(got_a.size(), size_t(2));
    CHECK_EQ(got_a[0], std::string("1x"));
    CHECK_EQ(got_a[1], std::string("2y"));
    CHECK_EQ(got_b.size(), size_t(1)); // the filter rejected the odd value
    CHECK_EQ(got_b[0], std::string("2y"));

    obs.remove_observer(a);
    obs.notify(4, "z");
    pump_until(loop, [&] { return got_b.size() == 2; });
    CHECK_EQ(got_a.size(), size_t(2)); // removed observer is not called any more
    CHECK_EQ(got_b.size(), size_t(2));
    obs.remove_observer(b);
    obs.remove_observer(orion::ObserverId(12345678));
    return {};
}

#ifndef _WIN32
// A foreign event loop (GLib) blocks on backend_fd(); a wakeup from another thread must make it
// readable, and pump() must drain it so an idle loop does not spin.
std::string
test_run_loop_backend_fd_wakes_on_cross_thread_wakeup()
{
    auto& loop = orion::RunLoop::current();
    for (int i = 0; i < 10; ++i) {
        loop.pump();
    }
    const int fd = loop.backend_fd();
    CHECK_TRUE(fd >= 0);
    CHECK_TRUE(loop.backend_timeout_ms() >= -1);
    pollfd pfd{fd, POLLIN, 0};
    CHECK_EQ(poll(&pfd, 1, 0), 0);

    std::thread([&loop] { loop.wakeup(); }).join();
    pfd.revents = 0;
    CHECK_EQ(poll(&pfd, 1, 2000), 1);
    CHECK_TRUE((pfd.revents & POLLIN) != 0);

    loop.pump();
    pfd.revents = 0;
    CHECK_EQ(poll(&pfd, 1, 0), 0);
    return {};
}
#endif

std::string
test_observable_notify_without_observers_and_void_args()
{
    auto& loop = orion::RunLoop::current();
    orion::Observable<> obs;
    obs.notify(); // nobody registered: no-op
    int calls = 0;
    auto id = obs.add_observer([&]() { ++calls; });
    obs.notify();
    pump_until(loop, [&] { return calls == 1; });
    CHECK_EQ(calls, 1);
    obs.remove_observer(id);
    return {};
}

std::string
test_run_loop_repository_skips_expired_run_loops()
{
    orion::RunLoopRepository repo;
    auto live = repo.add(uv_thread_self(), orion::ThreadType::disk);
    {
        auto gone = repo.add(uv_thread_self(), orion::ThreadType::network);
        CHECK_EQ(repo.all_run_loops().size(), (size_t)2);
    } // `gone` expires; the repository holds only a weak_ptr
    CHECK_EQ(repo.all_run_loops().size(), (size_t)1);
    CHECK_TRUE(repo.any(orion::ThreadType::network) == nullptr);
    CHECK_TRUE(repo.any(orion::ThreadType::disk) == live);
    repo.remove(live.get()); // also purges the expired entry
    CHECK_EQ(repo.all_run_loops().size(), (size_t)0);
    return {};
}

std::string
test_run_loop_destroyed_on_thread_without_run_loop()
{
    // A RunLoop may be destroyed on a thread that has no run loop bound (e.g. a plain std::thread,
    // or after the owning thread's loop is gone). The destructor must not dereference the
    // thread-local run loop.
    auto loop = orion::RunLoop::create(orion::ThreadType::cpu);
    std::thread([&loop] { loop.reset(); }).join();
    CHECK_TRUE(loop == nullptr);
    return {};
}

std::string
test_cross_thread_queue_wait_for_and_pop_applies_callback()
{
    // pop(cb) and wait_for_and_pop(timeout, cb) apply the callback whether or not they had to wait.
    orion::CrossThreadQueue<int> q;
    q.push(5);
    CHECK_EQ(q.wait_for_and_pop(std::chrono::milliseconds(0), [](int x) { return x + 1; }), 6);
    return {};
}

std::string
test_json_array_to_csv_space_before_comma_after_unquoted_value()
{
    // `[1 , 2]` is valid JSON: a space after an unquoted value is allowed.
    std::vector<std::string> rows;
    orion::Error err;
    run_json_to_csv("[[\"a\",\"b\"],[1 , 2]]", ',', &rows, &err);
    CHECK_TRUE(!err);
    CHECK_EQ(rows.size(), size_t(2));
    CHECK_EQ(rows[1], std::string("1,2"));
    // still rejected: a second value without a separator
    run_json_to_csv("[[\"a\"],[1 2]]", ',', &rows, &err);
    CHECK_TRUE(err && err.code() == orion::ErrorCode::invalid_format);
    // whitespace before the closing bracket
    run_json_to_csv("[[\"a\"],[1 ]]", ',', &rows, &err);
    CHECK_TRUE(!err);
    return {};
}

std::string
test_json_unescape_char_resets_state_after_escape()
{
    // After a complete escape such as \n the state machine must return to Normal.
    orion::UnescapeState st = orion::Normal;
    std::string hex;
    orion::unescape_json_char('\\', st, hex);
    CHECK_EQ(orion::unescape_json_char('n', st, hex), '\n');
    CHECK_TRUE(st == orion::Normal);
    return {};
}

std::string
test_json_array_to_csv_escaped_newline_then_b()
{
    // "a\nb" must decode to a, newline, b (the state returns to Normal after \n).
    std::vector<std::string> rows;
    orion::Error err;
    run_json_to_csv("[[\"h\"],[\"a\\nb\"]]", ',', &rows, &err);
    CHECK_TRUE(!err);
    CHECK_EQ(rows.size(), size_t(2));
    CHECK_EQ(rows[1], std::string("\"a\nb\""));
    return {};
}

std::string
test_json_unescape_char_unicode_escape()
{
    // \u0041 produces 'A' through the InHex state.
    orion::UnescapeState st = orion::Normal;
    std::string hex, out;
    for (char c : std::string("\\u0041")) {
        char r = orion::unescape_json_char(c, st, hex);
        if (r) out.push_back(r);
    }
    CHECK_EQ(out, std::string("A"));
    return {};
}

std::string
test_json_array_to_csv_unicode_escapes()
{
    // \u escapes decode to UTF-8 (1, 2 and 3 bytes) and the characters after them are kept.
    std::vector<std::string> rows;
    orion::Error err;
    run_json_to_csv("[[\"h\"],[\"A\\u0042\\u00e9\\u20acZ\"]]", ',', &rows, &err);
    CHECK_TRUE(!err);
    CHECK_EQ(rows.size(), size_t(2));
    CHECK_EQ(rows[1], std::string("AB\xc3\xa9\xe2\x82\xac" "Z"));
    return {};
}

std::string
test_uuid_v4_version_and_variant_bits()
{
    // RFC 4122: the 13th hex digit is the version (4) and the 17th is the variant (8, 9, a or b).
    for (int i = 0; i < 50; ++i) {
        const std::string u = orion::generate_uuid_v4();
        CHECK_EQ(u[14], '4');
        CHECK_TRUE(std::strchr("89ab", u[19]) != nullptr);
    }
    return {};
}

// ---- SingleThreadMap -------------------------------------------------------------------------

std::string
test_single_thread_map()
{
    int freed = 0;
    orion::SingleThreadMap<int, int*> m([]() { return static_cast<int*>(nullptr); }, [&freed](int*) { ++freed; });
    int a = 1, b = 2, c = 3;
    CHECK_TRUE(m.empty());
    m.insert(1, &a);
    m.insert(2, &b);
    m.insert(3, &c);
    CHECK_EQ(m.size(), size_t(3));
    CHECK_TRUE(m.find(2) == &b);
    CHECK_TRUE(m.find(9) == nullptr); // dummy value for a missing key

    // remove() releases the value and drops the entry; a missing key is a no-op
    m.remove(1);
    CHECK_EQ(freed, 1);
    CHECK_EQ(m.size(), size_t(2));
    CHECK_TRUE(m.find(1) == nullptr);
    m.remove(1);
    CHECK_EQ(freed, 1);

    // find_and_erase_entry() hands the value back without releasing it
    CHECK_TRUE(m.find_and_erase_entry(2) == &b);
    CHECK_EQ(freed, 1);
    CHECK_TRUE(m.find_and_erase_entry(2) == nullptr);

    size_t seen = 0;
    int seen_key = 0;
    m.for_each([&](const int& k, int* const&) { seen_key = k; ++seen; });
    CHECK_EQ(seen_key, 3);
    CHECK_EQ(seen, size_t(1));

    m.clear();
    CHECK_EQ(freed, 2);
    CHECK_TRUE(m.empty());
    return {};
}

} // namespace

std::string
test_https_upgrade_decision()
{
    using namespace orion::https_upgrade;
    UpgradeInput in;
    in.uri_is_http = true;
    CHECK_TRUE(decide_upgrade(in) == UpgradeAction::Upgrade);

    UpgradeInput off = in;
    off.setting_enabled = false;
    CHECK_TRUE(decide_upgrade(off) == UpgradeAction::LoadHttp);

    UpgradeInput unloaded = in;
    unloaded.setting_loaded = false;
    CHECK_TRUE(decide_upgrade(unloaded) == UpgradeAction::LoadHttp);

    UpgradeInput not_http = in;
    not_http.uri_is_http = false;
    CHECK_TRUE(decide_upgrade(not_http) == UpgradeAction::LoadHttp);

    UpgradeInput local = in;
    local.is_local_host = true;
    CHECK_TRUE(decide_upgrade(local) == UpgradeAction::LoadHttp);

    UpgradeInput ip = in;
    ip.is_ip_literal = true;
    CHECK_TRUE(decide_upgrade(ip) == UpgradeAction::LoadHttp);

    UpgradeInput port = in;
    port.has_default_port = false;
    CHECK_TRUE(decide_upgrade(port) == UpgradeAction::LoadHttp);

    UpgradeInput remembered = in;
    remembered.host_is_http_only = true;
    CHECK_TRUE(decide_upgrade(remembered) == UpgradeAction::LoadHttp);
    return {};
}

std::string
test_https_upgrade_redirect_back_to_http_does_not_loop()
{
    using namespace orion::https_upgrade;
    UpgradeInput in;
    in.uri_is_http = true;
    in.is_redirect = true;
    in.redirect_is_from_our_upgrade = true;
    CHECK_TRUE(decide_upgrade(in) == UpgradeAction::RememberHttpOnlyAndLoadHttp);

    // Once remembered, the next decision for that host is a plain http load.
    in.host_is_http_only = true;
    CHECK_TRUE(decide_upgrade(in) == UpgradeAction::LoadHttp);

    // A redirect to http that did not come from our upgrade may still upgrade.
    UpgradeInput other;
    other.uri_is_http = true;
    other.is_redirect = true;
    CHECK_TRUE(decide_upgrade(other) == UpgradeAction::Upgrade);

    // Setting off wins over the redirect rule.
    UpgradeInput off = in;
    off.host_is_http_only = false;
    off.setting_enabled = false;
    CHECK_TRUE(decide_upgrade(off) == UpgradeAction::LoadHttp);
    return {};
}

std::string
test_https_upgrade_certificate_error_never_downgrades()
{
    using namespace orion::https_upgrade;
    CHECK_TRUE(should_fall_back_after_failure(FailureKind::Network));
    CHECK_TRUE(!should_fall_back_after_failure(FailureKind::Certificate));
    return {};
}

std::string
test_https_upgrade_fallback_timer_decision()
{
    using namespace orion::https_upgrade;
    CHECK_TRUE(kFallbackTimeoutMs == 4000);
    CHECK_TRUE(should_fall_back_on_timeout(false, true, false));
    // The load started in time.
    CHECK_TRUE(!should_fall_back_on_timeout(true, true, false));
    // The user navigated elsewhere.
    CHECK_TRUE(!should_fall_back_on_timeout(false, false, false));
    // A certificate error already ended the load; keep showing it.
    CHECK_TRUE(!should_fall_back_on_timeout(false, true, true));
    return {};
}

int
main()
{
    std::vector<TestCase> tests = {
        {"base64_rfc4648_vectors", test_base64_rfc4648_vectors},
        {"base64_binary_roundtrip_with_nul", test_base64_binary_roundtrip_with_nul},
        {"base64_decode_tolerates_noise", test_base64_decode_tolerates_noise},
        {"base64url", test_base64url},
        {"json_escape_field", test_json_escape_field},
        {"json_unescape_field", test_json_unescape_field},
        {"json_unescape_unicode", test_json_unescape_unicode},
        {"json_escape_unescape_roundtrip", test_json_escape_unescape_roundtrip},
        {"json_unescape_char_plain_and_terminator", test_json_unescape_char_plain_and_terminator},
        {"json_array_to_csv_basic", test_json_array_to_csv_basic},
        {"json_array_to_csv_whitespace_unquoted_and_empty_values", test_json_array_to_csv_whitespace_unquoted_and_empty_values},
        {"json_array_to_csv_quotes_values_with_delimiter", test_json_array_to_csv_quotes_values_with_delimiter},
        {"json_array_to_csv_errors", test_json_array_to_csv_errors},
        {"csv_to_html", test_csv_to_html},
        {"csv_to_html_bad_input_reports_error", test_csv_to_html_bad_input_reports_error},
        {"csv_parse_edge_cases", test_csv_parse_edge_cases},
        {"split_csv_to_rows", test_split_csv_to_rows},
        {"str_format_repeat_join", test_str_format_repeat_join},
        {"str_split_edge_cases", test_str_split_edge_cases},
        {"str_case_and_ascii", test_str_case_and_ascii},
        {"str_try_parse_int64_edges", test_str_try_parse_int64_edges},
        {"str_replace_and_remove", test_str_replace_and_remove},
        {"str_misc", test_str_misc},
        {"str_escape_for_js", test_str_escape_for_js},
        {"str_placeholders", test_str_placeholders},
        {"error_basics", test_error_basics},
        {"error_wrap_and_compare", test_error_wrap_and_compare},
        {"error_code_names_and_checks", test_error_code_names_and_checks},
        {"uuid_shape_and_determinism", test_uuid_shape_and_determinism},
        {"time_day_helpers", test_time_day_helpers},
        {"defer", test_defer},
        {"strong_typedef", test_strong_typedef},
        {"coalesce_helpers", test_coalesce_helpers},
        {"cross_thread_queue", test_cross_thread_queue},
        {"observable_registration", test_observable_registration},
        {"observable_notify_delivers_args_and_filters", test_observable_notify_delivers_args_and_filters},
        {"observable_notify_without_observers_and_void_args", test_observable_notify_without_observers_and_void_args},
#ifndef _WIN32
        {"run_loop_backend_fd_wakes_on_cross_thread_wakeup", test_run_loop_backend_fd_wakes_on_cross_thread_wakeup},
#endif
        {"json_unescape_char_resets_state_after_escape", test_json_unescape_char_resets_state_after_escape},
        {"json_array_to_csv_escaped_newline_then_b", test_json_array_to_csv_escaped_newline_then_b},
        {"json_unescape_char_unicode_escape", test_json_unescape_char_unicode_escape},
        {"json_array_to_csv_unicode_escapes", test_json_array_to_csv_unicode_escapes},
        {"json_array_to_csv_space_before_comma_after_unquoted_value", test_json_array_to_csv_space_before_comma_after_unquoted_value},
        {"cross_thread_queue_wait_for_and_pop_applies_callback", test_cross_thread_queue_wait_for_and_pop_applies_callback},
        {"uuid_v4_version_and_variant_bits", test_uuid_v4_version_and_variant_bits},
        {"single_thread_map", test_single_thread_map},
        {"run_loop_repository_skips_expired_run_loops", test_run_loop_repository_skips_expired_run_loops},
        {"run_loop_destroyed_on_thread_without_run_loop", test_run_loop_destroyed_on_thread_without_run_loop},
        {"https_upgrade_decision", test_https_upgrade_decision},
        {"https_upgrade_redirect_back_to_http_does_not_loop", test_https_upgrade_redirect_back_to_http_does_not_loop},
        {"https_upgrade_certificate_error_never_downgrades", test_https_upgrade_certificate_error_never_downgrades},
        {"https_upgrade_fallback_timer_decision", test_https_upgrade_fallback_timer_decision},
    };

    // Observable tests need a run loop on this thread (it becomes the "main" thread).
    auto run_loop = orion::RunLoop::init_main_loop();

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

    // Stop the background run loops cleanly before exiting.
    run_loop->request_stop_main([] {});
    while (run_loop->pump()) {
    }
    return failed == 0 ? 0 : 1;
}
