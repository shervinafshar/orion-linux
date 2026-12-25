// Unit tests for the command bar ranking (util/command_bar_search) and the page-key helpers of
// util/design_util it builds on. Registered with CTest as orion_ui_command_bar_tests; no display.

#include <glib.h>

#include "ui_test_harness.h"
#include "util/command_bar_search.h"
#include "util/design_util.h"

using namespace orion::test;
namespace cb = orion::command_bar;

namespace {

cb::Candidate
make(cb::Kind kind, const std::string& title, const std::string& url, uint64_t tag = 0)
{
    cb::Candidate c;
    c.kind = kind;
    c.title = title;
    c.url = url;
    c.tag = tag;
    return c;
}

cb::Candidate
action(const std::string& title, cb::Action what, const std::string& keywords = "")
{
    cb::Candidate c;
    c.kind = cb::Kind::action;
    c.title = title;
    c.action = what;
    c.keywords = keywords;
    return c;
}

const cb::GroupResult*
find_group(const std::vector<cb::GroupResult>& groups, cb::Kind kind)
{
    for (const auto& g : groups) if (g.kind == kind) return &g;
    return nullptr;
}

// ---- score ----

std::string
test_score_title_and_host()
{
    auto page = make(cb::Kind::history, "GitHub", "https://github.com/orion");
    ORION_CHECK(expect_true("title prefix matches", cb::score(page, "git") > 0));
    ORION_CHECK(expect_true("host prefix matches", cb::score(make(cb::Kind::history, "x", "https://github.com/"), "git") > 0));
    ORION_CHECK(expect_eq("no match", cb::score(page, "zzz"), 0));
    ORION_CHECK(expect_eq("empty query", cb::score(page, "   "), 0));
    return expect_eq("one failing token rejects", cb::score(page, "git zzz"), 0);
}

std::string
test_score_word_prefix_beats_substring()
{
    auto prefix = make(cb::Kind::history, "Rust book", "");
    auto inner = make(cb::Kind::history, "Trust fall", "");
    return expect_true("word prefix scores higher", cb::score(prefix, "rus") > cb::score(inner, "rus"));
}

std::string
test_score_single_char_needs_word_start()
{
    auto c = make(cb::Kind::history, "Banana", "");
    ORION_CHECK(expect_eq("1 char inside a word", cb::score(c, "n"), 0));
    return expect_true("1 char at word start", cb::score(c, "b") > 0);
}

std::string
test_score_case_and_www()
{
    auto c = make(cb::Kind::history, "", "https://WWW.Example.com/");
    ORION_CHECK(expect_true("host ignores case and www", cb::score(c, "EXAMPLE") > 0));
    return expect_eq("www itself is not host text", cb::score(c, "www"), 0);
}

std::string
test_score_path_needs_three_chars()
{
    auto c = make(cb::Kind::history, "", "https://example.com/pricing");
    ORION_CHECK(expect_true("3 chars in path", cb::score(c, "pri") > 0));
    // Two characters only count in the title or host, never in the path
    return expect_eq("2 chars only in path", cb::score(make(cb::Kind::history, "", "https://example.com/zqx"), "qx"), 0);
}

std::string
test_score_kind_bias()
{
    auto tab = make(cb::Kind::tab, "Docs", "");
    auto bookmark = make(cb::Kind::bookmark, "Docs", "");
    auto history = make(cb::Kind::history, "Docs", "");
    ORION_CHECK(expect_true("tab > bookmark", cb::score(tab, "docs") > cb::score(bookmark, "docs")));
    ORION_CHECK(expect_true("bookmark > history", cb::score(bookmark, "docs") > cb::score(history, "docs")));
    history.visits = 4;
    ORION_CHECK(expect_eq("visits add up to 3", cb::score(history, "docs") - cb::score(make(cb::Kind::history, "Docs", ""), "docs"), 3));
    history.visits = 1000;
    return expect_eq("visit bonus is capped at 6", cb::score(history, "docs") - cb::score(make(cb::Kind::history, "Docs", ""), "docs"), 6);
}

std::string
test_score_action_keywords()
{
    auto settings = action("Settings", cb::Action::settings, "preferences options");
    ORION_CHECK(expect_true("keyword match", cb::score(settings, "prefer") > 0));
    // A history row's keywords are not searched
    auto page = make(cb::Kind::history, "Settings", "");
    page.keywords = "preferences";
    return expect_eq("keywords only count for actions", cb::score(page, "prefer"), 0);
}

std::string
test_score_non_ascii_title()
{
    auto c = make(cb::Kind::history, "Über uns", "");
    return expect_true("case-folds non-ASCII", cb::score(c, "über") > 0);
}

// ---- rank ----

std::string
test_rank_empty_query_lists_tabs_history_actions()
{
    std::vector<cb::Candidate> tabs{make(cb::Kind::tab, "A", "https://a.com/", 1), make(cb::Kind::tab, "B", "https://b.com/", 2)};
    std::vector<cb::Candidate> history{make(cb::Kind::history, "A again", "https://a.com"), make(cb::Kind::history, "C", "https://c.com/")};
    std::vector<cb::Candidate> actions{action("New tab", cb::Action::new_tab)};
    cb::RankOptions options;
    options.active_tab = 1;
    auto groups = cb::rank("", tabs, history, {}, actions, options);
    ORION_CHECK(expect_eq("groups", groups.size(), 3));
    ORION_CHECK(expect_true("tabs first", groups[0].kind == cb::Kind::tab));
    ORION_CHECK(expect_eq("active tab left out", groups[0].matches.size(), 1));
    ORION_CHECK(expect_eq("remaining tab", groups[0].matches[0].candidate.title, "B"));
    // a.com is open in a tab, so its history row is hidden
    ORION_CHECK(expect_eq("history without open pages", groups[1].matches.size(), 1));
    return expect_eq("history row", groups[1].matches[0].candidate.title, "C");
}

std::string
test_rank_new_tab_mode_leads_with_actions()
{
    cb::RankOptions options;
    options.new_tab_mode = true;
    auto groups = cb::rank("  ", {make(cb::Kind::tab, "A", "https://a.com/", 1)}, {}, {}, {action("New tab", cb::Action::new_tab)}, options);
    ORION_CHECK(expect_eq("groups", groups.size(), 2));
    return expect_true("actions first", groups[0].kind == cb::Kind::action);
}

std::string
test_rank_query_always_offers_search_web()
{
    auto groups = cb::rank("zzzz nothing", {}, {}, {}, {}, cb::RankOptions{});
    ORION_CHECK(expect_eq("one group", groups.size(), 1));
    ORION_CHECK(expect_true("actions", groups[0].kind == cb::Kind::action));
    ORION_CHECK(expect_eq("one row", groups[0].matches.size(), 1));
    ORION_CHECK(expect_true("search_web", groups[0].matches[0].candidate.action == cb::Action::search_web));
    ORION_CHECK(expect_eq("query is the search text", groups[0].matches[0].candidate.url, "zzzz nothing"));
    return expect_eq("baseline score", groups[0].matches[0].score, cb::search_web_score);
}

std::string
test_rank_address_row_first()
{
    cb::RankOptions options;
    options.resolve_address = [](const std::string& q) -> std::optional<std::string> {
        if (q == "example.com") return "https://example.com/";
        return std::nullopt;
    };
    auto groups = cb::rank("example.com", {}, {}, {}, {}, options);
    const auto* actions = find_group(groups, cb::Kind::action);
    if (!actions) return "no action group";
    ORION_CHECK(expect_eq("rows", actions->matches.size(), 2));
    ORION_CHECK(expect_true("open_address first", actions->matches[0].candidate.action == cb::Action::open_address));
    ORION_CHECK(expect_eq("resolved url", actions->matches[0].candidate.url, "https://example.com/"));
    ORION_CHECK(expect_eq("score", actions->matches[0].score, cb::open_address_score));
    return expect_eq("search is weaker next to an address", actions->matches[1].score, cb::search_web_score_for_address);
}

std::string
test_rank_dedupes_tab_over_bookmark_over_history()
{
    std::vector<cb::Candidate> tabs{make(cb::Kind::tab, "Docs", "https://docs.rs/", 1)};
    std::vector<cb::Candidate> bookmarks{make(cb::Kind::bookmark, "Docs", "https://www.docs.rs"), make(cb::Kind::bookmark, "Docs two", "https://docs.rs/two")};
    std::vector<cb::Candidate> history{make(cb::Kind::history, "Docs", "http://docs.rs/two#frag"), make(cb::Kind::history, "Docs three", "https://docs.rs/three")};
    auto groups = cb::rank("docs", tabs, history, bookmarks, {}, cb::RankOptions{});
    const auto* bm = find_group(groups, cb::Kind::bookmark);
    const auto* hi = find_group(groups, cb::Kind::history);
    if (!bm || !hi) return "missing group";
    ORION_CHECK(expect_eq("bookmark of an open tab hidden", bm->matches.size(), 1));
    ORION_CHECK(expect_eq("remaining bookmark", bm->matches[0].candidate.title, "Docs two"));
    ORION_CHECK(expect_eq("history of a shown bookmark hidden", hi->matches.size(), 1));
    return expect_eq("remaining history", hi->matches[0].candidate.title, "Docs three");
}

std::string
test_rank_hidden_tab_does_not_suppress_bookmark()
{
    // Scoped to bookmarks: the (matching) tab group is not shown, so it hides nothing
    std::vector<cb::Candidate> tabs{make(cb::Kind::tab, "Docs", "https://docs.rs/", 1)};
    std::vector<cb::Candidate> bookmarks{make(cb::Kind::bookmark, "Docs", "https://docs.rs/")};
    cb::RankOptions options;
    options.scope = cb::Kind::bookmark;
    auto groups = cb::rank("docs", tabs, {}, bookmarks, {}, options);
    ORION_CHECK(expect_eq("groups", groups.size(), 1));
    return expect_eq("bookmark kept", groups[0].matches.size(), 1);
}

std::string
test_rank_caps_per_group_and_total()
{
    std::vector<cb::Candidate> history;
    for (int i = 0; i < 10; ++i) history.push_back(make(cb::Kind::history, "Page " + std::to_string(i), "https://p" + std::to_string(i) + ".com/"));
    auto groups = cb::rank("page", {}, history, {}, {}, cb::RankOptions{});
    ORION_CHECK(expect_eq("per_group cap", find_group(groups, cb::Kind::history)->matches.size(), 3));

    cb::RankOptions scoped;
    scoped.scope = cb::Kind::history;
    scoped.max_total = 5;
    groups = cb::rank("page", {}, history, {}, {}, scoped);
    ORION_CHECK(expect_eq("one group", groups.size(), 1));
    ORION_CHECK(expect_eq("scope fills max_total", groups[0].matches.size(), 5));

    cb::RankOptions tight;
    tight.max_total = 2;
    groups = cb::rank("page", {}, history, {}, {}, tight);
    int total = 0;
    for (const auto& g : groups) total += static_cast<int>(g.matches.size());
    return expect_eq("total cap", total, 2);
}

std::string
test_rank_equal_scores_keep_source_order()
{
    std::vector<cb::Candidate> history{make(cb::Kind::history, "Item one", "https://one.com/"), make(cb::Kind::history, "Item two", "https://two.com/"), make(cb::Kind::history, "Item three", "https://three.com/")};
    auto groups = cb::rank("item", {}, history, {}, {}, cb::RankOptions{});
    const auto* hi = find_group(groups, cb::Kind::history);
    if (!hi || hi->matches.size() != 3) return "expected three history rows";
    ORION_CHECK(expect_eq("first", hi->matches[0].candidate.title, "Item one"));
    return expect_eq("third", hi->matches[2].candidate.title, "Item three");
}

std::string
test_rank_strong_action_leads()
{
    std::vector<cb::Candidate> actions{action("Settings", cb::Action::settings)};
    std::vector<cb::Candidate> history{make(cb::Kind::history, "Notes about settings", "https://n.com/")};
    auto groups = cb::rank("settings", {}, history, {}, actions, cb::RankOptions{});
    if (groups.empty()) return "no groups";
    return expect_true("action group first", groups[0].kind == cb::Kind::action);
}

std::string
test_rank_space_companion_kept()
{
    cb::Candidate in_space = action("Open a new tab in Work", cb::Action::new_tab_in_space);
    in_space.tag = 7;
    auto groups = cb::rank("zzzz", {}, {}, {}, {in_space}, cb::RankOptions{});
    const auto* actions = find_group(groups, cb::Kind::action);
    if (!actions) return "no action group";
    bool found = false;
    for (const auto& m : actions->matches) found |= m.candidate.action == cb::Action::new_tab_in_space && m.score == cb::space_fallback_action_score;
    return expect_true("companion row offered with fallback score", found);
}

// ---- prepare_history / relative_time ----

std::string
test_prepare_history_folds_and_skips()
{
    std::vector<cb::HistoryVisit> visits{
        {"Newest title", "https://www.example.com/a#x", "5 min ago"},
        {"Older title", "https://example.com/a/", ""},
        {"  ", "https://example.com/b", ""},
        {"Blank", "about:blank", ""},
        {"New tab", "orion://newtab", ""},
        {"Empty url", "", ""},
    };
    auto out = cb::prepare_history(visits);
    ORION_CHECK(expect_eq("rows", out.size(), 2));
    ORION_CHECK(expect_eq("keeps most recent title", out[0].title, "Newest title"));
    ORION_CHECK(expect_eq("visits counted", out[0].visits, 2));
    ORION_CHECK(expect_eq("subtitle with time", out[0].subtitle, "example.com · 5 min ago"));
    ORION_CHECK(expect_eq("blank title falls back to url", out[1].title, "example.com/b"));
    return expect_eq("subtitle without time", out[1].subtitle, "example.com");
}

std::string
test_relative_time()
{
    const int64_t now = 1700000000;
    ORION_CHECK(expect_eq("seconds", cb::relative_time(now - 30, now), "just now"));
    ORION_CHECK(expect_eq("future", cb::relative_time(now + 500, now), "just now"));
    ORION_CHECK(expect_eq("minutes", cb::relative_time(now - 5 * 60, now), "5 min ago"));
    ORION_CHECK(expect_eq("59 minutes", cb::relative_time(now - 59 * 60, now), "59 min ago"));
    // Hours only apply on the same calendar day, so check with a time at local noon
    GDateTime* noon = g_date_time_new_local(2023, 6, 15, 12, 0, 0);
    int64_t noon_s = g_date_time_to_unix(noon);
    g_date_time_unref(noon);
    ORION_CHECK(expect_eq("hours", cb::relative_time(noon_s - 0 - 2 * 3600 + 0, noon_s + 0), "2 h ago"));
    ORION_CHECK(expect_eq("yesterday", cb::relative_time(noon_s - 24 * 3600, noon_s), "yesterday"));
    ORION_CHECK(expect_true("a weekday within a week", cb::relative_time(noon_s - 3 * 24 * 3600, noon_s).size() >= 6));
    GDateTime* old = g_date_time_new_local(2023, 3, 4, 12, 0, 0);
    int64_t old_s = g_date_time_to_unix(old);
    g_date_time_unref(old);
    return expect_eq("older than a week", cb::relative_time(old_s, noon_s), "4 Mar");
}

// ---- design_util ----

std::string
test_design_page_key_and_display_url()
{
    namespace d = orion::design;
    ORION_CHECK(expect_eq("page_key", d::page_key(" HTTPS://WWW.Example.COM/Path?Q=1#frag "), "example.com/Path?Q=1"));
    ORION_CHECK(expect_eq("trailing slash", d::page_key("http://a.com/"), "a.com"));
    ORION_CHECK(expect_eq("display_url keeps fragment and case", d::display_url("https://www.A.com/x/#f"), "A.com/x/#f"));
    return expect_eq("display_url empty", d::display_url(""), "");
}

std::string
test_design_host_and_site_root()
{
    namespace d = orion::design;
    ORION_CHECK(expect_eq("host_of", d::host_of("https://WWW.Example.com:8443/x"), "example.com"));
    ORION_CHECK(expect_eq("host_of garbage", d::host_of("not a url"), ""));
    ORION_CHECK(expect_eq("site_root default port", d::site_root_of("https://example.com:443/a/b?c"), "https://example.com/"));
    ORION_CHECK(expect_eq("site_root keeps port", d::site_root_of("http://example.com:8080/a"), "http://example.com:8080/"));
    ORION_CHECK(expect_eq("site_root non-web", d::site_root_of("ftp://example.com/"), ""));
    return expect_eq("short_site_name", d::short_site_name("www.example.com"), "Example");
}

std::string
test_design_favorite_covers()
{
    namespace d = orion::design;
    ORION_CHECK(expect_true("same page", d::favorite_covers("https://youtube.com/", "https://www.youtube.com/watch?v=1")));
    ORION_CHECK(expect_true("repo covers subpage", d::favorite_covers("https://github.com/a/b", "https://github.com/a/b/issues")));
    ORION_CHECK(expect_false("repo does not cover another repo", d::favorite_covers("https://github.com/a/b", "https://github.com/a/bc")));
    ORION_CHECK(expect_false("repo does not cover the host", d::favorite_covers("https://github.com/a/b", "https://github.com/")));
    return expect_false("empty", d::favorite_covers("", "https://a.com"));
}

std::string
test_design_badges_and_colors()
{
    namespace d = orion::design;
    ORION_CHECK(expect_eq("space index negative", d::space_color_index(-1), 5));
    ORION_CHECK(expect_eq("space class", d::space_css_class(7), "orion-space-1"));
    ORION_CHECK(expect_eq("new tab class", d::badge_css_class("orion://newtab", ""), "orion-badge-newtab"));
    ORION_CHECK(expect_eq("internal class", d::badge_css_class("orion://settings", ""), "orion-badge-internal"));
    ORION_CHECK(expect_eq("class is stable", d::badge_css_class("https://a.com/x", ""), d::badge_css_class("https://a.com/y", "t")));
    ORION_CHECK(expect_eq("new tab initial", d::badge_initial("", "about:blank"), "+"));
    ORION_CHECK(expect_eq("title initial", d::badge_initial("hello", "https://a.com"), "H"));
    ORION_CHECK(expect_eq("site name initial", d::badge_initial("", "https://www.example.com"), "E"));
    return expect_eq("no letters", d::badge_initial("***", "https://a.com"), "•");
}

} // namespace

int
main()
{
    return run_all({
        {"score_title_and_host", test_score_title_and_host},
        {"score_word_prefix_beats_substring", test_score_word_prefix_beats_substring},
        {"score_single_char_needs_word_start", test_score_single_char_needs_word_start},
        {"score_case_and_www", test_score_case_and_www},
        {"score_path_needs_three_chars", test_score_path_needs_three_chars},
        {"score_kind_bias", test_score_kind_bias},
        {"score_action_keywords", test_score_action_keywords},
        {"score_non_ascii_title", test_score_non_ascii_title},
        {"rank_empty_query", test_rank_empty_query_lists_tabs_history_actions},
        {"rank_new_tab_mode", test_rank_new_tab_mode_leads_with_actions},
        {"rank_query_offers_search_web", test_rank_query_always_offers_search_web},
        {"rank_address_row_first", test_rank_address_row_first},
        {"rank_dedupes", test_rank_dedupes_tab_over_bookmark_over_history},
        {"rank_hidden_tab_does_not_suppress", test_rank_hidden_tab_does_not_suppress_bookmark},
        {"rank_caps", test_rank_caps_per_group_and_total},
        {"rank_stable_order", test_rank_equal_scores_keep_source_order},
        {"rank_strong_action_leads", test_rank_strong_action_leads},
        {"rank_space_companion", test_rank_space_companion_kept},
        {"prepare_history", test_prepare_history_folds_and_skips},
        {"relative_time", test_relative_time},
        {"design_page_key", test_design_page_key_and_display_url},
        {"design_host_site_root", test_design_host_and_site_root},
        {"design_favorite_covers", test_design_favorite_covers},
        {"design_badges", test_design_badges_and_colors},
    });
}
