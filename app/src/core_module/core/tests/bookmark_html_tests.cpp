// Tests for BookmarkHtmlExporter and BookmarkHtmlImporter: exact output, round trips, malformed and empty input.
// DISABLED_ tests are minimal reproductions of real bugs found while writing these tests (see the report).

#include <string>
#include <vector>

#include <core/bookmark_html_exporter.h>
#include <core/bookmark_html_importer.h>

#include "test_harness.h"

using namespace orion;

namespace {

BookmarkItemDto
bm(const std::string& name, const std::string& url)
{
    BookmarkItemDto item;
    item.type = BookmarkItemType::bookmark;
    item.bookmark.name = name;
    item.bookmark.address = url;
    return item;
}

BookmarkItemDto
folder(const std::string& name, std::vector<BookmarkItemDto> children = {})
{
    BookmarkItemDto item;
    item.type = BookmarkItemType::folder;
    item.folder.name = name;
    item.folder.id = BookmarkFolderId(1); // non-zero: a real folder, not the virtual root
    item.children = std::move(children);
    return item;
}

BookmarkItemDto
root(std::vector<BookmarkItemDto> children = {})
{
    BookmarkItemDto item;
    item.type = BookmarkItemType::folder;
    item.folder.id = BookmarkFolderId(0);
    item.children = std::move(children);
    return item;
}

// One line per node, indented by depth, so a failing comparison shows where the trees differ.
void
dump(const BookmarkItemDto& item, int depth, std::string* out)
{
    out->append(depth * 2, ' ');
    if (item.type == BookmarkItemType::folder) {
        *out += "F[" + std::string(item.folder.name) + "]\n";
    } else if (item.type == BookmarkItemType::bookmark) {
        *out += "B[" + std::string(item.bookmark.name) + "|" + std::string(item.bookmark.address) + "]\n";
    } else {
        *out += "?\n";
    }
    for (const auto& child : item.children) dump(child, depth + 1, out);
}

std::string
dump(const BookmarkItemDto& item)
{
    std::string out;
    dump(item, 0, &out);
    return out;
}

std::string
export_html(const BookmarkItemDto& tree)
{
    std::string html;
    auto err = BookmarkHtmlExporter::create()->export_bookmarks_to_html(tree, &html);
    if (err) orion_test::fail("export failed: " + err.message(), __FILE__, __LINE__);
    return html;
}

BookmarkItemDto
import_html(const std::string& html, Error* err_out = nullptr)
{
    BookmarkItemDto result;
    auto err = BookmarkHtmlImporter::create()->import_bookmarks_from_html(html, &result);
    if (err_out) *err_out = err;
    else if (err) orion_test::fail("import failed: " + err.message(), __FILE__, __LINE__);
    return result;
}

std::string
roundtrip_dump(const BookmarkItemDto& tree)
{
    return dump(import_html(export_html(tree)));
}

const std::string kHeader = "<!DOCTYPE NETSCAPE-Bookmark-file-1>\n";

} // namespace

// ---- exporter ----------------------------------------------------------------------------------

TEST(export_empty_root_has_only_the_file_frame)
{
    CHECK_EQ(export_html(root()),
        std::string("<!DOCTYPE NETSCAPE-Bookmark-file-1>\n"
                    "\t<HTML>\n"
                    "\t<META HTTP-EQUIV=\"Content-Type\" CONTENT=\"text/html; charset=UTF-8\">\n"
                    "\t<Title>Bookmarks</Title>\n"
                    "\t<H1>Bookmarks</H1><DL><p>\n"
                    "</HTML>\n"));
}

TEST(export_exact_layout_nested)
{
    auto html = export_html(root({folder("A", {bm("one", "https://a.example/"), folder("B", {bm("two", "https://b.example/")})}),
                                   bm("top", "https://t.example/")}));
    const std::string body = html.substr(html.find("<H1>"));
    CHECK_EQ(body,
        std::string("<H1>Bookmarks</H1><DL><p>\n"
                    "\t<DT><H3 FOLDED>A</H3>\n"
                    "\t<DL><p>\n"
                    "\t\t<DT><A HREF=\"https://a.example/\">one</A>\n"
                    "\t\t<DT><H3 FOLDED>B</H3>\n"
                    "\t\t<DL><p>\n"
                    "\t\t\t<DT><A HREF=\"https://b.example/\">two</A>\n"
                    "\t\t</DL><p>\n"
                    "\t</DL><p>\n"
                    "\t<DT><A HREF=\"https://t.example/\">top</A>\n"
                    "</HTML>\n"));
}

TEST(export_escapes_entities_in_names_and_urls)
{
    auto html = export_html(root({bm("<script>x</script>", "https://e.example/?q=\"a\""), folder("<b>")}));
    CHECK(html.find("<A HREF=\"https://e.example/?q=&quot;a&quot;\">&lt;script&gt;x&lt;/script&gt;</A>") != std::string::npos);
    CHECK(html.find("<H3 FOLDED>&lt;b&gt;</H3>") != std::string::npos);
}

TEST(export_appends_to_existing_output)
{
    std::string html = "prefix\n";
    CHECK_OK(BookmarkHtmlExporter::create()->export_bookmarks_to_html(root(), &html));
    CHECK(html.rfind("prefix\n<!DOCTYPE", 0) == 0);
}

TEST(export_rejects_null_output)
{
    CHECK_ERR(BookmarkHtmlExporter::create()->export_bookmarks_to_html(root(), nullptr));
}

TEST(export_rejects_item_without_type)
{
    std::string html;
    BookmarkItemDto not_set; // type == not_set
    CHECK_ERR(BookmarkHtmlExporter::create()->export_bookmarks_to_html(not_set, &html));
    CHECK_ERR(BookmarkHtmlExporter::create()->export_bookmarks_to_html(root({not_set}), &html));
}

TEST(export_fails_when_escape_functions_are_cleared)
{
    std::string html;
    auto e = BookmarkHtmlExporter::create();
    e->set_escape_html_text_fn(nullptr);
    auto err = e->export_bookmarks_to_html(root(), &html);
    CHECK_ERR(err);
    CHECK(err.code() == ErrorCode::invalid_state);

    auto e2 = BookmarkHtmlExporter::create();
    e2->set_escape_uri_fn(nullptr);
    CHECK_ERR(e2->export_bookmarks_to_html(root(), &html));
}

TEST(export_uses_custom_escape_functions)
{
    std::string html;
    auto e = BookmarkHtmlExporter::create();
    e->set_escape_html_text_fn([](const std::string& s) { return "T(" + s + ")"; });
    e->set_escape_uri_fn([](const std::string& s) { return "U(" + s + ")"; });
    CHECK_OK(e->export_bookmarks_to_html(root({folder("f", {bm("n", "u")})}), &html));
    CHECK(html.find("<DT><H3 FOLDED>T(f)</H3>") != std::string::npos);
    CHECK(html.find("<DT><A HREF=\"U(u)\">T(n)</A>") != std::string::npos);
}

TEST(export_folder_with_id_zero_is_flattened)
{
    // A folder whose id is 0 is treated as the virtual root, so its own name is not written.
    BookmarkItemDto f = folder("Hidden", {bm("x", "https://x.example/")});
    f.folder.id = BookmarkFolderId(0);
    auto html = export_html(f);
    CHECK(html.find("Hidden") == std::string::npos);
    CHECK(html.find("<A HREF=\"https://x.example/\">x</A>") != std::string::npos);
}

// ---- importer: input shapes --------------------------------------------------------------------

TEST(import_empty_input_gives_empty_virtual_root)
{
    auto r = import_html("");
    CHECK(r.type == BookmarkItemType::folder);
    CHECK_EQ(std::string(r.folder.name), std::string());
    CHECK(r.folder.type == BookmarkFolderType::normal);
    CHECK(r.children.empty());
}

TEST(import_whitespace_only_input_is_empty)
{
    CHECK(import_html("   \n\n\t\r\n  \n").children.empty());
}

TEST(import_header_only_is_empty)
{
    CHECK(import_html(kHeader).children.empty());
}

TEST(import_rejects_null_output)
{
    CHECK_ERR(BookmarkHtmlImporter::create()->import_bookmarks_from_html(kHeader, nullptr));
}

TEST(import_ignores_everything_before_the_doctype)
{
    // Without the Netscape doctype nothing is read, even valid-looking items.
    CHECK(import_html("<DT><A HREF=\"https://a.example/\">a</A>\n").children.empty());
    auto r = import_html("<DT><A HREF=\"https://skipped.example/\">s</A>\n" + kHeader
        + "<DT><A HREF=\"https://kept.example/\">k</A>\n");
    CHECK_EQ(dump(r), std::string("F[]\n  B[k|https://kept.example/]\n"));
}

TEST(import_binary_garbage_does_not_crash)
{
    std::string junk;
    for (int i = 0; i < 4096; i++) junk.push_back(static_cast<char>((i * 131 + 7) % 256));
    CHECK(import_html(junk).children.empty());
    // Same garbage after a valid header: no failure either.
    Error err;
    import_html(kHeader + junk, &err);
    CHECK_OK(err);
}

TEST(import_firefox_style_file)
{
    const std::string html =
        "<!DOCTYPE NETSCAPE-Bookmark-file-1>\n"
        "<!-- This is an automatically generated file. -->\n"
        "<META HTTP-EQUIV=\"Content-Type\" CONTENT=\"text/html; charset=UTF-8\">\n"
        "<TITLE>Bookmarks</TITLE>\n"
        "<H1>Bookmarks Menu</H1>\n"
        "\n"
        "<DL><p>\n"
        "    <DT><H3 ADD_DATE=\"1600000000\" LAST_MODIFIED=\"1600000001\" PERSONAL_TOOLBAR_FOLDER=\"true\">Bookmarks Toolbar</H3>\n"
        "    <DL><p>\n"
        "        <DT><A HREF=\"https://example.org/\" ADD_DATE=\"1600000002\" ICON=\"data:image/png;base64,AAAA\">Example</A>\n"
        "    </DL><p>\n"
        "    <DT><A HREF=\"https://top.example/\" LAST_MODIFIED=\"5\">Top</A>\n"
        "</DL>\n";
    CHECK_EQ(dump(import_html(html)),
        std::string("F[]\n  F[Bookmarks Toolbar]\n    B[Example|https://example.org/]\n  B[Top|https://top.example/]\n"));
}

TEST(import_accepts_crlf_line_endings)
{
    const std::string html = "<!DOCTYPE NETSCAPE-Bookmark-file-1>\r\n<DL><p>\r\n<DT><H3>F</H3>\r\n<DL><p>\r\n"
                             "<DT><A HREF=\"https://a.example/\">a</A>\r\n</DL><p>\r\n</DL><p>\r\n";
    CHECK_EQ(dump(import_html(html)), std::string("F[]\n  F[F]\n    B[a|https://a.example/]\n"));
}

TEST(import_accepts_html_tag_blank_lines_and_indent)
{
    const std::string html = "\n\n  <!DOCTYPE NETSCAPE-Bookmark-file-1>\n\n<HTML>\n\t\t<DL><p>\n\n\t\t<DT><A HREF=\"https://a.example/\">a</A>\n</HTML>\n";
    CHECK_EQ(dump(import_html(html)), std::string("F[]\n  B[a|https://a.example/]\n"));
}

TEST(import_bookmark_without_title_or_url)
{
    auto r = import_html(kHeader + "<DT><A HREF=\"https://a.example/\"></A>\n<DT><A HREF=\"\">no url</A>\n");
    CHECK_EQ(dump(r), std::string("F[]\n  B[|https://a.example/]\n  B[no url|]\n"));
}

TEST(import_anchor_without_href_is_skipped)
{
    auto r = import_html(kHeader + "<DT><A NAME=\"x\">nohref</A>\n");
    CHECK(r.children.empty());
}

TEST(import_href_attribute_position_does_not_matter)
{
    auto r = import_html(kHeader + "<DT><A ADD_DATE=\"1\" HREF=\"https://a.example/\" TAGS=\"x\">a</A>\n");
    CHECK_EQ(dump(r), std::string("F[]\n  B[a|https://a.example/]\n"));
}

TEST(import_folder_without_closing_tag_keeps_what_was_read)
{
    // Truncated file: no </DL> for the folder.
    auto r = import_html(kHeader + "<DL><p>\n<DT><H3>Open</H3>\n<DL><p>\n<DT><A HREF=\"https://a.example/\">a</A>\n");
    CHECK_EQ(dump(r), std::string("F[]\n  F[Open]\n    B[a|https://a.example/]\n"));
}

TEST(import_extra_closing_tags_stay_at_root)
{
    // More </DL> than folders (Chrome and Firefox do this for the outermost list).
    auto r = import_html(kHeader + "</DL><p>\n</DL>\n</DL><p>\n<DT><A HREF=\"https://a.example/\">a</A>\n");
    CHECK_EQ(dump(r), std::string("F[]\n  B[a|https://a.example/]\n"));
}

TEST(import_items_after_a_closed_folder_go_to_the_parent)
{
    const std::string html = kHeader
        + "<DT><H3>A</H3>\n<DL><p>\n<DT><H3>B</H3>\n<DL><p>\n<DT><A HREF=\"https://b.example/\">b</A>\n</DL><p>\n"
          "<DT><A HREF=\"https://a.example/\">a</A>\n</DL><p>\n<DT><A HREF=\"https://r.example/\">r</A>\n";
    CHECK_EQ(dump(import_html(html)),
        std::string("F[]\n  F[A]\n    F[B]\n      B[b|https://b.example/]\n    B[a|https://a.example/]\n  B[r|https://r.example/]\n"));
}

TEST(import_empty_folders)
{
    auto r = import_html(kHeader + "<DT><H3></H3>\n<DL><p>\n</DL><p>\n<DT><H3>Empty</H3>\n<DL><p>\n</DL><p>\n");
    CHECK_EQ(dump(r), std::string("F[]\n  F[]\n  F[Empty]\n"));
}

TEST(import_unescapes_lt_gt_and_quot)
{
    auto r = import_html(kHeader
        + "<DT><A HREF=\"https://a.example/?q=&quot;x&quot;\">&lt;b&gt; bold</A>\n<DT><H3>&lt;dir&gt;</H3>\n<DL><p>\n</DL><p>\n");
    CHECK_EQ(dump(r), std::string("F[]\n  B[<b> bold|https://a.example/?q=\"x\"]\n  F[<dir>]\n"));
}

TEST(import_keeps_percent22_and_bare_ampersand)
{
    auto r = import_html(kHeader
        + "<DT><A HREF=\"https://a.example/?q=%22x%22&y=1&amp;z=2\">R&D &unknown; &amp;lt;</A>\n");
    CHECK_EQ(dump(r), std::string("F[]\n  B[R&D &unknown; &lt;|https://a.example/?q=%22x%22&y=1&z=2]\n"));
}

TEST(export_writes_line_breaks_as_character_references)
{
    auto html = export_html(root({bm("a\r\nb", "https://a.example/?x=1\ny")}));
    CHECK(html.find("<A HREF=\"https://a.example/?x=1&#10;y\">a&#13;&#10;b</A>\n") != std::string::npos);
}

TEST(import_decodes_numeric_character_references)
{
    auto r = import_html(kHeader
        + "<DT><A HREF=\"https://a.example/\">it&#39;s &#x27;x&#X27; &#233; &#x1F600; &#0; &#xD800; &#12 &#;</A>\n");
    CHECK_EQ(dump(r), std::string("F[]\n  B[it's 'x' \xC3\xA9 \xF0\x9F\x98\x80 &#0; &#xD800; &#12 &#;|https://a.example/]\n"));
}

TEST(import_into_a_used_root_appends_children)
{
    BookmarkItemDto result;
    auto importer = BookmarkHtmlImporter::create();
    const std::string html = kHeader + "<DT><A HREF=\"https://a.example/\">a</A>\n";
    CHECK_OK(importer->import_bookmarks_from_html(html, &result));
    CHECK_OK(importer->import_bookmarks_from_html(html, &result));
    CHECK_EQ(result.children.size(), static_cast<size_t>(2));
}

TEST(import_many_siblings_and_nested_folders_keeps_structure)
{
    // Pushing many folders into one parent reallocates its child vector; nesting must stay correct.
    std::string html = kHeader;
    std::string expected = "F[]\n";
    for (int i = 0; i < 300; i++) {
        const std::string n = std::to_string(i);
        html += "<DT><H3>f" + n + "</H3>\n<DL><p>\n<DT><H3>sub" + n + "</H3>\n<DL><p>\n<DT><A HREF=\"https://x.example/" + n
            + "\">b" + n + "</A>\n</DL><p>\n<DT><A HREF=\"https://y.example/" + n + "\">c" + n + "</A>\n</DL><p>\n";
        expected += "  F[f" + n + "]\n    F[sub" + n + "]\n      B[b" + n + "|https://x.example/" + n + "]\n    B[c" + n
            + "|https://y.example/" + n + "]\n";
    }
    CHECK_EQ(dump(import_html(html)), expected);
}

TEST(import_deeply_nested_folders)
{
    const int depth = 200;
    std::string html = kHeader;
    for (int i = 0; i < depth; i++) html += "<DT><H3>d" + std::to_string(i) + "</H3>\n<DL><p>\n";
    html += "<DT><A HREF=\"https://deep.example/\">deep</A>\n";
    for (int i = 0; i < depth; i++) html += "</DL><p>\n";
    html += "<DT><A HREF=\"https://back.example/\">back</A>\n";
    auto r = import_html(html);
    CHECK_EQ(r.children.size(), static_cast<size_t>(2)); // the nest and the item after it
    const BookmarkItemDto* node = &r;
    for (int i = 0; i < depth; i++) {
        CHECK(!node->children.empty());
        if (node->children.empty()) return;
        node = &node->children[0];
        CHECK_EQ(std::string(node->folder.name), "d" + std::to_string(i));
    }
    CHECK_EQ(std::string(node->children[0].bookmark.name), std::string("deep"));
    CHECK_EQ(std::string(r.children[1].bookmark.name), std::string("back"));
}

// ---- round trips -------------------------------------------------------------------------------

TEST(roundtrip_empty_root)
{
    CHECK_EQ(roundtrip_dump(root()), std::string("F[]\n"));
}

TEST(roundtrip_flat_bookmarks_keep_order)
{
    auto tree = root({bm("c", "https://c.example/"), bm("a", "https://a.example/"), bm("b", "https://b.example/")});
    CHECK_EQ(roundtrip_dump(tree), dump(tree));
}

TEST(roundtrip_nested_tree)
{
    auto tree = root({
        folder("Bar", {bm("one", "https://1.example/"), folder("Deep", {folder("Deeper", {bm("two", "https://2.example/")}), bm("three", "https://3.example/")})}),
        folder("Empty"),
        bm("loose", "https://loose.example/path?a=1&b=2#frag"),
        folder("After", {bm("four", "https://4.example/")}),
    });
    CHECK_EQ(roundtrip_dump(tree), dump(tree));
}

TEST(roundtrip_special_characters)
{
    auto tree = root({
        folder("<<>>", {bm("<a href=x>", "https://q.example/?x=\"1\"&y='2'")}),
        bm("Ünïcödé 日本語 😀", "https://例え.example/パス"),
        bm("tabs\tand  spaces", "https://s.example/a b"),
        folder("with 'quotes' and \"dq\""),
    });
    CHECK_EQ(roundtrip_dump(tree), dump(tree));
}

TEST(roundtrip_long_values)
{
    const std::string name(5000, 'n');
    const std::string url = "https://long.example/" + std::string(5000, 'u');
    auto tree = root({bm(name, url), folder(name, {bm(name, url)})});
    CHECK_EQ(roundtrip_dump(tree), dump(tree));
}

TEST(roundtrip_keeps_spaces_inside_tags)
{
    // The importer trims each line, not the names.
    auto tree = root({bm("  padded  ", "https://p.example/")});
    CHECK_EQ(roundtrip_dump(tree), dump(tree));
}

TEST(roundtrip_imported_folders_have_id_zero_and_are_flattened_on_reexport)
{
    // The importer leaves folder ids at 0 (the caller assigns real ones), and the exporter treats
    // id 0 as the virtual root, so exporting an imported tree directly drops the folder levels.
    auto imported = import_html(export_html(root({folder("A", {bm("x", "https://x.example/")})})));
    CHECK_EQ(imported.children.size(), static_cast<size_t>(1));
    CHECK(imported.children[0].folder.id == BookmarkFolderId(0));
    CHECK(export_html(imported).find("<H3") == std::string::npos);
}

// ---- bugs found (disabled, minimal reproductions) ----------------------------------------------

// The exporter only escapes < and >, the importer only unescapes &lt; and &gt;. A title that
// already contains the text "&lt;" therefore changes on a round trip.
TEST(roundtrip_name_containing_literal_entity)
{
    auto tree = root({bm("a &lt; b", "https://a.example/")});
    CHECK_EQ(roundtrip_dump(tree), dump(tree));
}

// Same for a URL that already contains the text "%22".
TEST(roundtrip_url_containing_percent22)
{
    auto tree = root({bm("a", "https://a.example/?q=%22")});
    CHECK_EQ(roundtrip_dump(tree), dump(tree));
}

// A name with a line break is written across two lines, so the bookmark is lost on import.
TEST(roundtrip_name_containing_newline)
{
    auto tree = root({bm("two\nlines", "https://a.example/")});
    CHECK_EQ(roundtrip_dump(tree), dump(tree));
}

// Firefox and Chrome write & as &amp; (and " as &quot;). The importer leaves those entities in the title.
TEST(import_firefox_ampersand_entity)
{
    auto r = import_html(kHeader + "<DT><A HREF=\"https://a.example/\">Tom &amp; Jerry &quot;x&quot;</A>\n");
    CHECK_EQ(dump(r), std::string("F[]\n  B[Tom & Jerry \"x\"|https://a.example/]\n"));
}

// Some exporters write lowercase tags (HTML is case-insensitive); the importer matches them in any case.
TEST(import_lowercase_tags)
{
    auto r = import_html("<!DOCTYPE NETSCAPE-Bookmark-file-1>\n<dl><p>\n<dt><h3>F</h3>\n<dl><p>\n<dt><a href=\"https://a.example/\">a</a>\n</dl><p>\n</dl>\n");
    CHECK_EQ(dump(r), std::string("F[]\n  F[F]\n    B[a|https://a.example/]\n"));
}

// A file with the whole document on one line (minified) is read like a regular one.
TEST(import_minified_single_line)
{
    auto r = import_html("<!DOCTYPE NETSCAPE-Bookmark-file-1><DL><p><DT><A HREF=\"https://a.example/\">a</A></DL><p>");
    CHECK_EQ(r.children.size(), static_cast<size_t>(1));
}

TEST(import_minified_nested_folders_and_mixed_case)
{
    auto r = import_html("<!doctype netscape-bookmark-file-1><META CONTENT=\"x\"><TITLE>Bookmarks</TITLE><H1>Bookmarks</H1>"
        "<Dl><p><Dt><H3 ADD_DATE=\"1\">Outer</H3><DL><P><DT><A HREF=\"https://a.example/\" ADD_DATE=\"2\">a</A>"
        "<DT><H3>Inner</H3><DL><p><DT><A HREF=\"https://b.example/\">b</A></DL><p></DL><p>"
        "<DT><A HREF=\"https://c.example/\">c</A></DL><p>");
    CHECK_EQ(dump(r), std::string("F[]\n  F[Outer]\n    B[a|https://a.example/]\n    F[Inner]\n      B[b|https://b.example/]\n  B[c|https://c.example/]\n"));
}
