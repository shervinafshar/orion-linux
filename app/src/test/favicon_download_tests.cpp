// Unit tests for the favicon HTML parsing and size guard (util/favicon_parse) and the download
// file name helper (util/download_filename). Registered with CTest as orion_ui_favicon_download_tests.

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <glib.h>

#include <algorithm>
#include <cstring>

#include "ui_test_harness.h"
#include "util/download_filename.h"
#include "util/favicon_parse.h"

using namespace orion::test;
using namespace orion::gtk;

namespace {

std::vector<std::string>
icons(const std::string& html, const char* base = "https://example.com/dir/page.html")
{
    GUri* uri = g_uri_parse(base, G_URI_FLAGS_NONE, nullptr);
    auto out = extract_html_icon_urls(html.data(), html.size(), uri, "https://fallback.test/");
    if (uri) g_uri_unref(uri);
    return out;
}

std::string
test_extract_attr()
{
    std::string tag = "<link REL=\"Icon\" href='/Fav.PNG' data-x=1>";
    std::string lower = ascii_lower(tag);
    ORION_CHECK(expect_eq("double quotes keep case", extract_attr(tag, lower, "rel"), "Icon"));
    ORION_CHECK(expect_eq("single quotes keep case", extract_attr(tag, lower, "href"), "/Fav.PNG"));
    ORION_CHECK(expect_eq("unquoted", extract_attr(tag, lower, "data-x"), "1"));
    ORION_CHECK(expect_eq("absent", extract_attr(tag, lower, "sizes"), ""));
    std::string spaced = "<link href = \"a b\" >";
    ORION_CHECK(expect_eq("spaces around =", extract_attr(spaced, ascii_lower(spaced), "href"), "a b"));
    std::string unterminated = "<link href=\"abc";
    return expect_eq("unterminated quote", extract_attr(unterminated, ascii_lower(unterminated), "href"), "");
}

std::string
test_extract_attr_ignores_name_inside_other_attribute()
{
    // "href" appears inside data-href but not as its own attribute
    std::string tag = "<link data-href=\"/wrong\" rel=icon>";
    return expect_eq("data-href is not href", extract_attr(tag, ascii_lower(tag), "href"), "");
}

std::string
test_resolve_relative_url()
{
    GUri* base = g_uri_parse("https://example.com/dir/page.html", G_URI_FLAGS_NONE, nullptr);
    ORION_CHECK(expect_eq("absolute", resolve_relative_url(base, "", "HTTP://other.com/i.png"), "HTTP://other.com/i.png"));
    ORION_CHECK(expect_eq("data uri kept", resolve_relative_url(base, "", "data:image/png;base64,AA=="), "data:image/png;base64,AA=="));
    ORION_CHECK(expect_eq("root relative", resolve_relative_url(base, "", "/favicon.ico"), "https://example.com/favicon.ico"));
    ORION_CHECK(expect_eq("path relative", resolve_relative_url(base, "", "i.png"), "https://example.com/dir/i.png"));
    ORION_CHECK(expect_eq("protocol relative", resolve_relative_url(base, "", "//cdn.test/i.png"), "https://cdn.test/i.png"));
    ORION_CHECK(expect_eq("empty href", resolve_relative_url(base, "", ""), ""));
    g_uri_unref(base);
    ORION_CHECK(expect_eq("fallback base", resolve_relative_url(nullptr, "https://fallback.test/", "/a.ico"), "https://fallback.test/a.ico"));
    return expect_eq("no usable base", resolve_relative_url(nullptr, "", "/a.ico"), "");
}

std::string
test_extract_html_icon_urls_order_and_dedupe()
{
    std::string html =
        "<html><head>"
        "<link rel=\"mask-icon\" href=\"/mask.svg\">"
        "<link rel=\"apple-touch-icon\" href=\"/apple.png\">"
        "<link rel=\"shortcut icon\" href=\"/fav.ico\">"
        "<link rel=\"icon\" href=\"/fav.ico\">"
        "<link rel=\"stylesheet\" href=\"/style.css\">"
        "<link rel=\"icon\" href=\"\">"
        "</head><body><link rel=\"icon\" href=\"/body.ico\"></body></html>";
    auto urls = icons(html);
    ORION_CHECK(expect_eq("count", urls.size(), 3));
    ORION_CHECK(expect_eq("icon first", urls[0], "https://example.com/fav.ico"));
    ORION_CHECK(expect_eq("apple second", urls[1], "https://example.com/apple.png"));
    return expect_eq("mask-icon last", urls[2], "https://example.com/mask.svg");
}

std::string
test_extract_html_icon_urls_tag_matching()
{
    // <linkfoo> is not a <link>; uppercase tags and attributes work; self-closing works
    std::string html =
        "<linkfoo rel=icon href=/no.ico>"
        "<LINK REL=ICON HREF=\"/yes.ico\"/>"
        "<link/rel=icon href=/also.ico>";
    auto urls = icons(html);
    ORION_CHECK(expect_true("uppercase tag found", std::find(urls.begin(), urls.end(), "https://example.com/yes.ico") != urls.end()));
    return expect_true("<linkfoo> skipped", std::find(urls.begin(), urls.end(), "https://example.com/no.ico") == urls.end());
}

std::string
test_extract_html_icon_urls_empty_and_no_head_end()
{
    ORION_CHECK(expect_eq("empty html", icons("").size(), 0));
    auto urls = icons("<link rel=icon href=/a.ico>");
    return expect_eq("no </head> still scanned", urls.size(), 1);
}

std::string
test_extract_html_icon_urls_scan_limit()
{
    // Only the first 128 KiB are read
    std::string html(131072 + 10, ' ');
    html += "<link rel=icon href=/late.ico>";
    return expect_eq("link past the limit ignored", icons(html).size(), 0);
}

uint32_t
crc32_of(const std::string& bytes)
{
    uint32_t crc = 0xffffffffu;
    for (unsigned char b : bytes) {
        crc ^= b;
        for (int i = 0; i < 8; ++i) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1)));
    }
    return ~crc;
}

void
put_be32(std::string* out, uint32_t v)
{
    for (int s = 24; s >= 0; s -= 8) out->push_back(static_cast<char>((v >> s) & 0xff));
}

std::string
png_chunk(const char* type, const std::string& data)
{
    std::string body = std::string(type, 4) + data;
    std::string out;
    put_be32(&out, static_cast<uint32_t>(data.size()));
    out += body;
    put_be32(&out, crc32_of(body));
    return out;
}

// A valid 8-bit grayscale PNG of the given size (zlib "stored" blocks, so no compressor is needed)
std::string
png_with_size(uint32_t width, uint32_t height)
{
    std::string ihdr;
    put_be32(&ihdr, width);
    put_be32(&ihdr, height);
    ihdr += std::string("\x08\x00\x00\x00\x00", 5);

    std::string raw;
    for (uint32_t y = 0; y < height; ++y) raw += std::string(1 + width, '\0');
    std::string z = "\x78\x01";
    uint32_t a = 1, b = 0;
    for (unsigned char c : raw) { a = (a + c) % 65521; b = (b + a) % 65521; }
    for (size_t pos = 0; pos < raw.size() || pos == 0; pos += 65535) {
        size_t n = std::min<size_t>(65535, raw.size() - pos);
        bool last = pos + n >= raw.size();
        z.push_back(last ? 1 : 0);
        z.push_back(static_cast<char>(n & 0xff));
        z.push_back(static_cast<char>(n >> 8));
        z.push_back(static_cast<char>(~n & 0xff));
        z.push_back(static_cast<char>((~n >> 8) & 0xff));
        z += raw.substr(pos, n);
        if (last) break;
    }
    put_be32(&z, (b << 16) | a);
    return std::string("\x89PNG\r\n\x1a\n", 8) + png_chunk("IHDR", ihdr) + png_chunk("IDAT", z) + png_chunk("IEND", "");
}

// Whether this machine's gdk-pixbuf can read a PNG header at all. Newer gdk-pixbuf builds run
// loaders in a bwrap sandbox that is unavailable inside some containers.
bool
pixbuf_loader_works()
{
    std::string png = png_with_size(16, 16);
    GdkPixbufLoader* loader = gdk_pixbuf_loader_new();
    bool prepared = false;
    g_signal_connect(loader, "size-prepared", G_CALLBACK(+[](GdkPixbufLoader*, int, int, gpointer p) {
        *static_cast<bool*>(p) = true;
    }), &prepared);
    gdk_pixbuf_loader_write(loader, reinterpret_cast<const guchar*>(png.data()), png.size(), nullptr);
    gdk_pixbuf_loader_close(loader, nullptr);
    g_object_unref(loader);
    return prepared;
}

std::string
test_favicon_dimensions_ok()
{
    auto check = [](const std::string& bytes) {
        return favicon_dimensions_ok(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
    };
    ORION_CHECK(expect_true("16x16", check(png_with_size(16, 16))));
    ORION_CHECK(expect_true("1024x1024 is the limit", check(png_with_size(1024, 1024))));
    if (!pixbuf_loader_works()) {
        std::printf("SKIP size rejection: gdk-pixbuf cannot load images here\n");
        return {};
    }
    ORION_CHECK(expect_false("wide", check(png_with_size(1025, 16))));
    ORION_CHECK(expect_false("tall", check(png_with_size(16, 1025))));
    ORION_CHECK(expect_false("huge canvas", check(png_with_size(1025, 1025))));
    ORION_CHECK(expect_true("unknown format is left to the decoders", check("not an image at all")));
    return expect_true("empty", favicon_dimensions_ok(nullptr, 0));
}

std::string
test_insert_suffix_into_filename()
{
    using orion::insert_suffix_into_filename;
    ORION_CHECK(expect_eq("no extension", insert_suffix_into_filename("README", "(1)"), "README(1)"));
    ORION_CHECK(expect_eq("one extension", insert_suffix_into_filename("a.txt", "(2)"), "a(2).txt"));
    ORION_CHECK(expect_eq("double extension keeps both", insert_suffix_into_filename("a.tar.gz", "(1)"), "a(1).tar.gz"));
    ORION_CHECK(expect_eq("hidden file", insert_suffix_into_filename(".bashrc", "(1)"), ".bashrc(1)"));
    ORION_CHECK(expect_eq("hidden file with extension", insert_suffix_into_filename(".a.b", "(1)"), ".a(1).b"));
    ORION_CHECK(expect_eq("empty suffix", insert_suffix_into_filename("a.txt", ""), "a.txt"));
    return expect_eq("empty name", insert_suffix_into_filename("", "(1)"), "(1)");
}

} // namespace

int
main()
{
    return run_all({
        {"extract_attr", test_extract_attr},
        {"extract_attr_ignores_inner_name", test_extract_attr_ignores_name_inside_other_attribute},
        {"resolve_relative_url", test_resolve_relative_url},
        {"extract_html_icon_urls_order", test_extract_html_icon_urls_order_and_dedupe},
        {"extract_html_icon_urls_tag_matching", test_extract_html_icon_urls_tag_matching},
        {"extract_html_icon_urls_edges", test_extract_html_icon_urls_empty_and_no_head_end},
        {"extract_html_icon_urls_scan_limit", test_extract_html_icon_urls_scan_limit},
        {"favicon_dimensions_ok", test_favicon_dimensions_ok},
        {"insert_suffix_into_filename", test_insert_suffix_into_filename},
    });
}
