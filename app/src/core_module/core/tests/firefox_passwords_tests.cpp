#ifndef _WIN32
// Tests for reading saved logins from a Firefox profile. The fixture profiles are generated here with
// libnss3 itself (a fresh key4.db, logins encrypted with PK11SDR_Encrypt, optionally a primary
// password), so no real credential is involved. When libnss3 is not installed the tests that need it
// print a note and pass.

#include <dlfcn.h>
#include <stdlib.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <common/src/csv_util.h>
#include <core/browser_import/firefox_passwords.h>

#include "test_harness.h"

namespace fs = std::filesystem;
using namespace orion;

namespace {

struct SecItem {
    int type;
    unsigned char* data;
    unsigned int len;
};

struct NssWriter {
    void* handle = nullptr;
    int (*init)(const char*, const char*, const char*, const char*, unsigned) = nullptr;
    int (*shutdown)() = nullptr;
    void* (*slot)() = nullptr;
    void (*free_slot)(void*) = nullptr;
    int (*init_pin)(void*, const char*, const char*) = nullptr;
    int (*change_pw)(void*, const char*, const char*) = nullptr;
    int (*encrypt)(SecItem*, SecItem*, SecItem*, void*) = nullptr;
    void* (*keygen)(void*, unsigned long, void*, int, void*, int, void*) = nullptr;
    void (*free_key)(void*) = nullptr;
    void (*zfree)(SecItem*, int) = nullptr;
    int (*need_login)(void*) = nullptr;
    int (*check_pw)(void*, const char*) = nullptr;

    NssWriter()
    {
        handle = dlopen("libnss3.so", RTLD_NOW | RTLD_LOCAL);
        if (!handle) handle = dlopen("libnss3.so.0", RTLD_NOW | RTLD_LOCAL);
        if (!handle) return;
        init = (decltype(init))dlsym(handle, "NSS_Initialize");
        shutdown = (decltype(shutdown))dlsym(handle, "NSS_Shutdown");
        slot = (decltype(slot))dlsym(handle, "PK11_GetInternalKeySlot");
        free_slot = (decltype(free_slot))dlsym(handle, "PK11_FreeSlot");
        init_pin = (decltype(init_pin))dlsym(handle, "PK11_InitPin");
        change_pw = (decltype(change_pw))dlsym(handle, "PK11_ChangePW");
        encrypt = (decltype(encrypt))dlsym(handle, "PK11SDR_Encrypt");
        keygen = (decltype(keygen))dlsym(handle, "PK11_TokenKeyGen");
        free_key = (decltype(free_key))dlsym(handle, "PK11_FreeSymKey");
        zfree = (decltype(zfree))dlsym(handle, "SECITEM_ZfreeItem");
        need_login = (decltype(need_login))dlsym(handle, "PK11_NeedLogin");
        check_pw = (decltype(check_pw))dlsym(handle, "PK11_CheckUserPassword");
        if (!init || !shutdown || !slot || !free_slot || !init_pin || !change_pw || !encrypt || !keygen || !free_key || !zfree || !need_login || !check_pw)
            handle = nullptr;
    }
    bool ok() const { return handle != nullptr; }
};

std::string
base64(const unsigned char* data, unsigned len)
{
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (unsigned i = 0; i < len; i += 3) {
        unsigned v = data[i] << 16;
        if (i + 1 < len) v |= data[i + 1] << 8;
        if (i + 2 < len) v |= data[i + 2];
        out += t[(v >> 18) & 63];
        out += t[(v >> 12) & 63];
        out += i + 1 < len ? t[(v >> 6) & 63] : '=';
        out += i + 2 < len ? t[v & 63] : '=';
    }
    return out;
}

struct TempDir {
    fs::path path;
    TempDir()
    {
        std::string pattern = (fs::temp_directory_path() / "orion-ffpw-test-XXXXXX").string();
        std::vector<char> buf(pattern.begin(), pattern.end());
        buf.push_back('\0');
        const char* made = mkdtemp(buf.data());
        path = made ? made : "";
    }
    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

struct Entry {
    std::string url, user, pass;
};

std::string
json_string(const std::string& s)
{
    std::string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out + "\"";
}

// Builds <dir> as a Firefox profile: key4.db (primary password if non-empty) and logins.json.
// Returns false when libnss3 is unavailable.
bool
make_profile(const fs::path& dir, const std::vector<Entry>& entries, const std::string& primary = "",
    const std::vector<std::string>& extra_logins_json = {})
{
    NssWriter nss;
    if (!nss.ok()) return false;
    fs::create_directories(dir);
    {
        std::ofstream(dir / "places.sqlite") << "";
    }
    if (nss.init(("sql:" + dir.string()).c_str(), "", "", "secmod.db", 0x10) != 0) {
        orion_test::fail("NSS_Init failed for the fixture", __FILE__, __LINE__);
        return false;
    }
    void* slot = nss.slot();
    nss.init_pin(slot, nullptr, "");
    if (!primary.empty() && nss.change_pw(slot, "", primary.c_str()) != 0) {
        orion_test::fail("PK11_ChangePW failed for the fixture", __FILE__, __LINE__);
    }
    if (!primary.empty()) nss.check_pw(slot, primary.c_str());
    if (void* key = nss.keygen(slot, 0x132 /* CKM_DES3_CBC */, nullptr, 24, nullptr, 1 /* on the token */, nullptr)) nss.free_key(key);

    auto enc = [&](const std::string& text) {

        SecItem keyid{0, nullptr, 0};
        SecItem in{0, (unsigned char*)text.data(), (unsigned)text.size()};
        SecItem out{0, nullptr, 0};
        if (nss.encrypt(&keyid, &in, &out, nullptr) != 0) {
            orion_test::fail("PK11SDR_Encrypt failed for the fixture", __FILE__, __LINE__);
            return std::string();
        }
        std::string b64 = base64(out.data, out.len);
        nss.zfree(&out, 0);
        return b64;
    };

    std::string json = "{\"nextId\":10,\"logins\":[";
    bool first = true;
    for (const auto& e : entries) {
        if (!first) json += ",";
        first = false;
        json += "{\"id\":1,\"hostname\":" + json_string(e.url) + ",\"httpRealm\":null,\"formSubmitURL\":" +
            json_string(e.url) + ",\"usernameField\":\"u\",\"passwordField\":\"p\",\"encryptedUsername\":\"" +
            enc(e.user) + "\",\"encryptedPassword\":\"" + enc(e.pass) + "\",\"encType\":1}";
    }
    for (const auto& raw : extra_logins_json) {
        if (!first) json += ",";
        first = false;
        json += raw;
    }
    json += "],\"disabledHosts\":[],\"version\":3}";
    std::ofstream(dir / "logins.json") << json;

    nss.free_slot(slot);
    nss.shutdown();
    return true;
}

BrowserImportSource
source(const fs::path& dir)
{
    return BrowserImportSource{BrowserImportSource::Kind::firefox, "Mozilla Firefox", "test", dir.string()};
}

#define SKIP_WITHOUT_NSS(made) \
    if (!(made)) { std::fprintf(stderr, "  (libnss3 not installed, skipped)\n"); return; }

} // namespace

TEST(firefox_passwords_decrypts_logins_without_primary_password)
{
    TempDir tmp;
    const std::vector<Entry> entries = {
        {"https://example.com", "alice", "s3cret"},
        {"https://sub.example.org", "bob@example.org", "pa\"ss,word\nline2 \xC3\xA9"},
    };
    SKIP_WITHOUT_NSS(make_profile(tmp.path / "p", entries));
    CHECK(firefox_profile_has_logins(source(tmp.path / "p")));
    auto result = read_firefox_passwords(source(tmp.path / "p"), "");
    CHECK(result.status == FirefoxPasswordsStatus::ok);
    CHECK_EQ(result.logins.size(), size_t(2));
    CHECK_EQ(result.undecryptable, 0);
    if (result.logins.size() == 2) {
        CHECK_EQ(result.logins[0].url, entries[0].url);
        CHECK_EQ(result.logins[0].username, entries[0].user);
        CHECK_EQ(result.logins[0].password, entries[0].pass);
        CHECK_EQ(result.logins[1].password, entries[1].pass);
    }
}

TEST(firefox_passwords_leaves_the_profile_untouched_and_no_temp_files)
{
    TempDir tmp;
    SKIP_WITHOUT_NSS(make_profile(tmp.path / "p", {{"https://a.example", "u", "p"}}));
    std::vector<std::string> before;
    for (const auto& e : fs::directory_iterator(tmp.path / "p")) before.push_back(e.path().filename().string());
    std::sort(before.begin(), before.end());
    std::vector<std::string> temp_before;
    for (const auto& e : fs::directory_iterator(fs::temp_directory_path()))
        if (e.path().filename().string().rfind("orion-nss-", 0) == 0) temp_before.push_back(e.path().string());
    auto result = read_firefox_passwords(source(tmp.path / "p"), "");
    CHECK(result.status == FirefoxPasswordsStatus::ok);
    std::vector<std::string> after;
    for (const auto& e : fs::directory_iterator(tmp.path / "p")) after.push_back(e.path().filename().string());
    std::sort(after.begin(), after.end());
    CHECK(before == after);
    std::vector<std::string> temp_after;
    for (const auto& e : fs::directory_iterator(fs::temp_directory_path()))
        if (e.path().filename().string().rfind("orion-nss-", 0) == 0) temp_after.push_back(e.path().string());
    CHECK(temp_before == temp_after);
}

TEST(firefox_passwords_primary_password)
{
    TempDir tmp;
    SKIP_WITHOUT_NSS(make_profile(tmp.path / "p", {{"https://a.example", "u", "hunter2"}}, "open sesame"));
    auto none = read_firefox_passwords(source(tmp.path / "p"), "");
    CHECK(none.status == FirefoxPasswordsStatus::primary_password_required);
    CHECK(none.logins.empty());
    auto wrong = read_firefox_passwords(source(tmp.path / "p"), "nope");
    CHECK(wrong.status == FirefoxPasswordsStatus::primary_password_wrong);
    CHECK(wrong.logins.empty());
    auto right = read_firefox_passwords(source(tmp.path / "p"), "open sesame");
    CHECK(right.status == FirefoxPasswordsStatus::ok);
    CHECK_EQ(right.logins.size(), size_t(1));
    if (right.logins.size() == 1) CHECK_EQ(right.logins[0].password, std::string("hunter2"));
    // A wrong attempt does not poison a later right one.
    auto again = read_firefox_passwords(source(tmp.path / "p"), "open sesame");
    CHECK(again.status == FirefoxPasswordsStatus::ok);
}

TEST(firefox_passwords_counts_entries_it_cannot_decrypt)
{
    TempDir tmp;
    SKIP_WITHOUT_NSS(make_profile(tmp.path / "p", {{"https://a.example", "u", "p"}}, "",
        {"{\"hostname\":\"https://bad.example\",\"encryptedUsername\":\"AAAA\",\"encryptedPassword\":\"AAAA\"}",
         "{\"hostname\":\"https://bad2.example\",\"encryptedUsername\":\"!!notbase64\",\"encryptedPassword\":\"\"}"}));
    auto result = read_firefox_passwords(source(tmp.path / "p"), "");
    CHECK(result.status == FirefoxPasswordsStatus::ok);
    CHECK_EQ(result.logins.size(), size_t(1));
    CHECK_EQ(result.undecryptable, 2);
}

TEST(firefox_passwords_unreadable_profiles)
{
    TempDir tmp;
    NssWriter nss;
    fs::create_directories(tmp.path / "none");
    CHECK(!firefox_profile_has_logins(source(tmp.path / "none")));
    auto missing = read_firefox_passwords(source(tmp.path / "none"), "");
    CHECK(missing.status == (nss.ok() ? FirefoxPasswordsStatus::unreadable : FirefoxPasswordsStatus::nss_unavailable));

    // logins.json present but no key4.db (an old profile with key3.db).
    fs::create_directories(tmp.path / "old");
    std::ofstream(tmp.path / "old/logins.json") << "{\"logins\":[{\"hostname\":\"https://a\",\"encryptedUsername\":\"AAAA\",\"encryptedPassword\":\"AAAA\"}]}";
    auto old = read_firefox_passwords(source(tmp.path / "old"), "");
    CHECK(old.status == (nss.ok() ? FirefoxPasswordsStatus::unreadable : FirefoxPasswordsStatus::nss_unavailable));

    // Garbage logins.json.
    std::ofstream(tmp.path / "old/logins.json") << "not json";
    auto bad = read_firefox_passwords(source(tmp.path / "old"), "");
    CHECK(bad.status != FirefoxPasswordsStatus::ok);
    CHECK(bad.logins.empty());
}

TEST(firefox_passwords_empty_logins_is_ok_without_nss_state)
{
    TempDir tmp;
    NssWriter nss;
    SKIP_WITHOUT_NSS(nss.ok());
    fs::create_directories(tmp.path / "p");
    std::ofstream(tmp.path / "p/logins.json") << "{\"nextId\":1,\"logins\":[]}";
    auto result = read_firefox_passwords(source(tmp.path / "p"), "");
    CHECK(result.status == FirefoxPasswordsStatus::ok);
    CHECK(result.logins.empty());
}

TEST(firefox_logins_csv_round_trips_through_the_csv_parser)
{
    const std::vector<FirefoxLogin> logins = {
        {"https://a.example", "alice", "plain"},
        {"https://b.example", "b,ob", "q\"uote,comma\nnewline"},
    };
    std::vector<std::vector<std::string>> rows;
    CHECK_OK(parse_csv(firefox_logins_to_csv(logins), ',', &rows));
    CHECK_EQ(rows.size(), size_t(3));
    if (rows.size() == 3) {
        CHECK(rows[0] == (std::vector<std::string>{"url", "username", "password"}));
        CHECK(rows[1] == (std::vector<std::string>{"https://a.example", "alice", "plain"}));
        CHECK(rows[2] == (std::vector<std::string>{"https://b.example", "b,ob", "q\"uote,comma\nnewline"}));
    }
}

#endif // _WIN32
