// Unit tests for orion::crx_extension_id (CRX2 and CRX3 header parsing).
// Registered with CTest as orion_ui_crx_tests; writes small files under the temp dir.

#include <glib.h>
#include <glib/gstdio.h>

#include <cstdint>
#include <cstdio>
#include <fstream>

#include "ui_test_harness.h"
#include "util/crx_util.h"

using namespace orion::test;

namespace {

void
put_u32(std::string* out, uint32_t v)
{
    for (int i = 0; i < 4; ++i) out->push_back(static_cast<char>((v >> (8 * i)) & 0xff));
}

void
put_varint(std::string* out, uint64_t v)
{
    while (v >= 0x80) {
        out->push_back(static_cast<char>((v & 0x7f) | 0x80));
        v >>= 7;
    }
    out->push_back(static_cast<char>(v));
}

// protobuf length-delimited field
std::string
field(uint64_t number, const std::string& bytes)
{
    std::string out;
    put_varint(&out, (number << 3) | 2);
    put_varint(&out, bytes.size());
    return out + bytes;
}

class TempFile {
public:
    explicit TempFile(const std::string& content)
    {
        gchar* path = nullptr;
        int fd = g_file_open_tmp("orion-crx-XXXXXX", &path, nullptr);
        if (fd >= 0) g_close(fd, nullptr);
        m_path = path ? path : "";
        g_free(path);
        std::ofstream(m_path, std::ios::binary) << content;
    }
    ~TempFile() { std::remove(m_path.c_str()); }
    const std::string& path() const { return m_path; }

private:
    std::string m_path;
};

std::string
crx3(const std::string& header)
{
    std::string file = "Cr24";
    put_u32(&file, 3);
    put_u32(&file, static_cast<uint32_t>(header.size()));
    return file + header + "PK-zip-payload";
}

// Bytes 0x00 0x11 0x22 ... 0xff
std::string
sixteen_bytes()
{
    std::string id;
    for (int i = 0; i < 16; ++i) id.push_back(static_cast<char>(i * 17));
    return id;
}

// Each byte becomes two letters a-p, one per nibble: 0x00 -> "aa", 0x11 -> "bb", ... 0xff -> "pp"
const char* const expected_sixteen_id = "aabbccddeeffgghhiijjkkllmmnnoopp";

std::string
test_crx3_id()
{
    TempFile f(crx3(field(10000, field(1, sixteen_bytes()))));
    auto id = orion::crx_extension_id(f.path());
    if (!id) return "no id";
    return expect_eq("id", *id, expected_sixteen_id);
}

std::string
test_crx3_id_skips_other_fields()
{
    std::string signed_data = field(2, "junk") + field(1, sixteen_bytes() + "tail-ignored");
    std::string header = field(2, "proof") + field(10000, signed_data) + field(3, "more");
    TempFile f(crx3(header));
    auto id = orion::crx_extension_id(f.path());
    if (!id) return "no id";
    return expect_eq("id", *id, expected_sixteen_id);
}

std::string
test_crx3_rejects_short_id_and_missing_fields()
{
    TempFile short_id(crx3(field(10000, field(1, "too short"))));
    ORION_CHECK(expect_false("short crx_id", orion::crx_extension_id(short_id.path()).has_value()));
    TempFile no_signed(crx3(field(2, "proof")));
    ORION_CHECK(expect_false("no signed_header_data", orion::crx_extension_id(no_signed.path()).has_value()));
    TempFile empty_header(crx3(""));
    return expect_false("empty header", orion::crx_extension_id(empty_header.path()).has_value());
}

std::string
test_crx3_truncated_and_oversized()
{
    std::string truncated = crx3(field(10000, field(1, sixteen_bytes())));
    truncated.resize(12 + 5); // header cut short
    TempFile t(truncated);
    ORION_CHECK(expect_false("truncated", orion::crx_extension_id(t.path()).has_value()));

    std::string huge = "Cr24";
    put_u32(&huge, 3);
    put_u32(&huge, (1u << 20) + 1); // over the 1 MiB header limit
    TempFile h(huge + std::string(64, 'x'));
    return expect_false("oversized header", orion::crx_extension_id(h.path()).has_value());
}

std::string
test_crx3_malformed_protobuf()
{
    // Length says 200 bytes but only 3 follow; then an unknown wire type 7
    std::string bad_len;
    put_varint(&bad_len, (10000u << 3) | 2);
    put_varint(&bad_len, 200);
    bad_len += "abc";
    TempFile a(crx3(bad_len));
    ORION_CHECK(expect_false("length past end", orion::crx_extension_id(a.path()).has_value()));
    std::string bad_wire;
    put_varint(&bad_wire, (1u << 3) | 7);
    TempFile b(crx3(bad_wire));
    return expect_false("bad wire type", orion::crx_extension_id(b.path()).has_value());
}

std::string
test_crx2_id_is_sha256_of_key()
{
    const std::string key = "fake-public-key-bytes";
    std::string file = "Cr24";
    put_u32(&file, 2);
    put_u32(&file, static_cast<uint32_t>(key.size()));
    put_u32(&file, 4); // signature size
    file += key + "sig!" + "PK";
    TempFile f(file);

    gchar* hex = g_compute_checksum_for_string(G_CHECKSUM_SHA256, key.c_str(), key.size());
    std::string expected;
    for (int i = 0; i < 32; ++i) expected.push_back(static_cast<char>('a' + g_ascii_xdigit_value(hex[i])));
    g_free(hex);

    auto id = orion::crx_extension_id(f.path());
    if (!id) return "no id";
    return expect_eq("id", *id, expected);
}

std::string
test_crx2_truncated_key()
{
    std::string file = "Cr24";
    put_u32(&file, 2);
    put_u32(&file, 100);
    put_u32(&file, 0);
    file += "short";
    TempFile f(file);
    return expect_false("truncated key", orion::crx_extension_id(f.path()).has_value());
}

std::string
test_not_a_crx()
{
    TempFile zip(std::string("PK\x03\x04", 4) + "rest");
    ORION_CHECK(expect_false("zip", orion::crx_extension_id(zip.path()).has_value()));
    std::string v4 = "Cr24";
    put_u32(&v4, 4);
    TempFile unknown_version(v4 + "xxxxxxxx");
    ORION_CHECK(expect_false("version 4", orion::crx_extension_id(unknown_version.path()).has_value()));
    TempFile empty("");
    ORION_CHECK(expect_false("empty", orion::crx_extension_id(empty.path()).has_value()));
    return expect_false("missing file", orion::crx_extension_id("/nonexistent/orion/file.crx").has_value());
}

} // namespace

int
main()
{
    return run_all({
        {"crx3_id", test_crx3_id},
        {"crx3_id_skips_other_fields", test_crx3_id_skips_other_fields},
        {"crx3_rejects_short_id_and_missing_fields", test_crx3_rejects_short_id_and_missing_fields},
        {"crx3_truncated_and_oversized", test_crx3_truncated_and_oversized},
        {"crx3_malformed_protobuf", test_crx3_malformed_protobuf},
        {"crx2_id_is_sha256_of_key", test_crx2_id_is_sha256_of_key},
        {"crx2_truncated_key", test_crx2_truncated_key},
        {"not_a_crx", test_not_a_crx},
    });
}
