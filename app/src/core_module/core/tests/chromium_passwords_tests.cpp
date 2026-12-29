// Tests for chromium_passwords: key derivation, AES-128-CBC decryption (v10/v11) and reading a
// `Login Data` database. Every credential here is made up. The ciphertexts were generated with
// `openssl enc -aes-128-cbc` using a key from Python's hashlib.pbkdf2_hmac('sha1', pw, b'saltysalt', 1, 16)
// and an IV of 16 spaces, so they do not depend on the code under test.

#include <sqlite3.h>

#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include <core/chromium_passwords.h>

#include "test_harness.h"

namespace fs = std::filesystem;
using namespace orion;

namespace {

const std::string kKeyringSecret = "fake-safe-storage-secret";

std::vector<uint8_t>
from_hex(const std::string& hex)
{
    std::vector<uint8_t> out;
    for (size_t i = 0; i + 1 < hex.size(); i += 2) out.push_back(static_cast<uint8_t>(std::stoi(hex.substr(i, 2), nullptr, 16)));
    return out;
}

std::string
to_hex(const std::vector<uint8_t>& bytes)
{
    static const char* digits = "0123456789abcdef";
    std::string out;
    for (uint8_t b : bytes) { out += digits[b >> 4]; out += digits[b & 15]; }
    return out;
}

// "v10" + AES("hunter2-test") with the key of "peanuts"
const char* kV10 = "7631309c5adac0359d2d3dfe36872fc7ddae5e";
// "v11" + AES("s3cret pass/\xc3\xbc") with the key of kKeyringSecret
const char* kV11 = "763131b9ffe8709bca430f3495df50168c1409";
// "v11" + AES("exactly16bytes!!"): a full block of data, so the padding is a whole extra block
const char* kV11Full = "763131cc9fa72e772df35f12bb0276230699d42388b945307405bcb0554a73a1d939fa";

class TempDir {
public:
    TempDir()
    {
        std::string pattern = (fs::temp_directory_path() / "orion-chromium-pw-XXXXXX").string();
        std::vector<char> buf(pattern.begin(), pattern.end());
        buf.push_back('\0');
        const char* made = mkdtemp(buf.data());
        m_path = made ? made : "";
        const char* old = std::getenv("TMPDIR");
        m_had_tmpdir = old != nullptr;
        m_old_tmpdir = old ? old : "";
        setenv("TMPDIR", m_path.c_str(), 1);
    }
    ~TempDir()
    {
        if (m_had_tmpdir) setenv("TMPDIR", m_old_tmpdir.c_str(), 1);
        else unsetenv("TMPDIR");
        std::error_code ec;
        fs::remove_all(m_path, ec);
    }
    const fs::path& path() const { return m_path; }
    std::vector<std::string> entries() const
    {
        std::vector<std::string> out;
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(m_path, ec)) out.push_back(e.path().filename().string());
        return out;
    }
private:
    fs::path m_path;
    std::string m_old_tmpdir;
    bool m_had_tmpdir = false;
};

struct Row {
    std::string url, username;
    std::vector<uint8_t> value;
    int blacklisted = 0;
};

void
write_login_data(const fs::path& profile, const std::vector<Row>& rows)
{
    fs::create_directories(profile);
    sqlite3* db = nullptr;
    CHECK(sqlite3_open((profile / "Login Data").c_str(), &db) == SQLITE_OK);
    CHECK(sqlite3_exec(db,
        "CREATE TABLE logins (origin_url VARCHAR NOT NULL, action_url VARCHAR, username_element VARCHAR, "
        "username_value VARCHAR, password_element VARCHAR, password_value BLOB, blacklisted_by_user INTEGER NOT NULL);",
        nullptr, nullptr, nullptr) == SQLITE_OK);
    for (const auto& row : rows) {
        sqlite3_stmt* stmt = nullptr;
        CHECK(sqlite3_prepare_v2(db,
            "INSERT INTO logins (origin_url, username_value, password_value, blacklisted_by_user) VALUES (?, ?, ?, ?);",
            -1, &stmt, nullptr) == SQLITE_OK);
        sqlite3_bind_text(stmt, 1, row.url.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, row.username.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_blob(stmt, 3, row.value.data(), static_cast<int>(row.value.size()), SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 4, row.blacklisted);
        CHECK(sqlite3_step(stmt) == SQLITE_DONE);
        sqlite3_finalize(stmt);
    }
    sqlite3_close(db);
}

BrowserImportSource
source_in(const fs::path& dir, const std::string& name = "Google Chrome")
{
    return BrowserImportSource{
        .kind = BrowserImportSource::Kind::chromium, .browser_name = name, .profile_name = "Default",
        .profile_dir = dir.string()};
}

} // namespace

TEST(chromium_key_is_pbkdf2_hmac_sha1_of_the_password)
{
    CHECK_EQ(to_hex(chromium_derive_key("peanuts")), std::string("fd621fe5a2b402539dfa147ca9272778"));
    CHECK_EQ(to_hex(chromium_derive_key(kKeyringSecret)), std::string("a740f3adb12198979835444bde908dc4"));
}

TEST(chromium_decrypts_v10_with_the_fixed_password)
{
    std::string out;
    CHECK_OK(chromium_decrypt_password(from_hex(kV10), {}, &out));
    CHECK_EQ(out, std::string("hunter2-test"));
}

TEST(chromium_decrypts_v11_with_the_keyring_password)
{
    std::string out;
    CHECK_OK(chromium_decrypt_password(from_hex(kV11), {kKeyringSecret}, &out));
    CHECK_EQ(out, std::string("s3cret pass/\xc3\xbc"));
    CHECK_OK(chromium_decrypt_password(from_hex(kV11Full), {"wrong", kKeyringSecret}, &out));
    CHECK_EQ(out, std::string("exactly16bytes!!"));
}

TEST(chromium_decrypt_fails_without_the_right_key_or_for_bad_input)
{
    std::string out;
    CHECK_ERR(chromium_decrypt_password(from_hex(kV11), {}, &out));
    CHECK_ERR(chromium_decrypt_password(from_hex(kV11), {"not-the-secret"}, &out));
    CHECK_ERR(chromium_decrypt_password(from_hex("763230aabbccdd"), {kKeyringSecret}, &out)); // "v20"
    CHECK_ERR(chromium_decrypt_password(from_hex("7631"), {kKeyringSecret}, &out));
    CHECK_ERR(chromium_decrypt_password(from_hex("763131aabbcc"), {kKeyringSecret}, &out)); // not a block multiple
}

TEST(chromium_keyring_applications_per_browser)
{
    const auto chrome = chromium_keyring_applications("Google Chrome (Flatpak)");
    const auto chromium = chromium_keyring_applications("Chromium (Snap)");
    const auto brave = chromium_keyring_applications("Brave");
    CHECK(!chrome.empty() && chrome.front() == "chrome");
    CHECK(!chromium.empty() && chromium.front() == "chromium");
    CHECK(!brave.empty() && brave.front() == "brave");
    CHECK(chromium_keyring_applications("Something Else").empty());
}

TEST(chromium_reads_logins_and_counts_skipped)
{
    TempDir dir;
    write_login_data(dir.path() / "Default", {
        {"https://a.example/", "alice", from_hex(kV10), 0},
        {"https://b.example/", "bob", from_hex(kV11), 0},
        {"https://c.example/", "", from_hex(kV10), 0},          // no username: skipped
        {"https://d.example/", "dave", from_hex(kV11), 0},      // fine
        {"https://e.example/", "eve", {'v', '1', '1', 1, 2, 3}, 0}, // cannot be decrypted: skipped
        {"https://never.example/", "", {}, 1},                  // "never save" marker: not counted
    });
    ChromiumPasswordsResult result;
    CHECK_OK(chromium_read_passwords(source_in(dir.path() / "Default"), {kKeyringSecret}, &result));
    CHECK_EQ(result.items.size(), size_t(3));
    CHECK_EQ(result.skipped, 2);
    CHECK_EQ(result.items[0].url, std::string("https://a.example/"));
    CHECK_EQ(result.items[0].username, std::string("alice"));
    CHECK_EQ(result.items[0].password, std::string("hunter2-test"));
    CHECK_EQ(result.items[1].password, std::string("s3cret pass/\xc3\xbc"));
}

TEST(chromium_v11_rows_are_skipped_when_the_keyring_gave_nothing)
{
    TempDir dir;
    write_login_data(dir.path() / "Default", {
        {"https://a.example/", "alice", from_hex(kV10), 0},
        {"https://b.example/", "bob", from_hex(kV11), 0},
    });
    ChromiumPasswordsResult result;
    CHECK_OK(chromium_read_passwords(source_in(dir.path() / "Default"), {}, &result));
    CHECK_EQ(result.items.size(), size_t(1));
    CHECK_EQ(result.skipped, 1);
}

TEST(chromium_read_leaves_no_copy_behind)
{
    TempDir dir;
    write_login_data(dir.path() / "Default", {{"https://a.example/", "alice", from_hex(kV10), 0}});
    const auto before = dir.entries();
    ChromiumPasswordsResult result;
    CHECK_OK(chromium_read_passwords(source_in(dir.path() / "Default"), {}, &result));
    CHECK(dir.entries() == before);
}

TEST(login_data_copy_dir_is_private_and_removed)
{
    TempDir dir;
    write_login_data(dir.path() / "Default", {{"https://a.example/", "alice", from_hex(kV10), 0}});
    fs::path made;
    {
        LoginDataCopy copy(dir.path() / "Default" / "Login Data");
        CHECK(!copy.path().empty());
        made = copy.dir();
        CHECK(fs::is_directory(made));
        CHECK(made.parent_path() == dir.path());
        const auto perms = fs::status(made).permissions() & fs::perms::mask;
        CHECK(perms == fs::perms::owner_all);
    }
    CHECK(!fs::exists(made));
}

TEST(login_data_copy_failure_removes_only_its_own_dir)
{
    TempDir dir;
    const fs::path bystander = dir.path() / "orion-import-bystander";
    fs::create_directories(bystander);
    {
        LoginDataCopy copy(dir.path() / "missing" / "Login Data");
        CHECK(copy.path().empty());
    }
    CHECK(fs::is_directory(bystander));
    CHECK(dir.entries().size() == size_t(1));
}

TEST(chromium_profile_without_login_data_gives_nothing)
{
    TempDir dir;
    fs::create_directories(dir.path() / "Default");
    ChromiumPasswordsResult result;
    CHECK_OK(chromium_read_passwords(source_in(dir.path() / "Default"), {}, &result));
    CHECK(result.items.empty());
    CHECK_EQ(result.skipped, 0);
}

TEST(chromium_missing_profile_folder_is_an_error)
{
    TempDir dir;
    ChromiumPasswordsResult result;
    CHECK_ERR(chromium_read_passwords(source_in(dir.path() / "nope"), {}, &result));
}
