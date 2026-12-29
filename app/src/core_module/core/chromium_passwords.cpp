#include <core/chromium_passwords.h>

#include <common/src/crypto.h>
#include <common/src/log.h>
#include <core/db/db.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <random>
#include <system_error>

#ifndef _WIN32
#include <stdlib.h>
#endif

namespace orion {

namespace fs = std::filesystem;

namespace {

// --- AES-128 (decryption only) ------------------------------------------------------------

struct AesTables {
    std::array<uint8_t, 256> sbox{};
    std::array<uint8_t, 256> inv_sbox{};
    AesTables()
    {
        // S-box from the multiplicative inverse in GF(2^8) and the affine transform (FIPS-197 5.1.1).
        uint8_t p = 1, q = 1;
        do {
            p = p ^ (p << 1) ^ ((p & 0x80) ? 0x1b : 0);
            q ^= q << 1;
            q ^= q << 2;
            q ^= q << 4;
            if(q & 0x80) q ^= 0x09;
            auto rotl8 = [](uint8_t x, int s) { return static_cast<uint8_t>((x << s) | (x >> (8 - s))); };
            const uint8_t x = q ^ rotl8(q, 1) ^ rotl8(q, 2) ^ rotl8(q, 3) ^ rotl8(q, 4);
            sbox[p] = x ^ 0x63;
        } while(p != 1);
        sbox[0] = 0x63;
        for(int i = 0; i < 256; i++) inv_sbox[sbox[i]] = static_cast<uint8_t>(i);
    }
};

const AesTables&
tables()
{
    static const AesTables t;
    return t;
}

uint8_t
xtime(uint8_t x)
{
    return static_cast<uint8_t>((x << 1) ^ ((x & 0x80) ? 0x1b : 0));
}

uint8_t
gmul(uint8_t a, uint8_t b)
{
    uint8_t r = 0;
    while(b) {
        if(b & 1) r ^= a;
        a = xtime(a);
        b >>= 1;
    }
    return r;
}

using Block = std::array<uint8_t, 16>;
using RoundKeys = std::array<uint8_t, 176>;

RoundKeys
expand_key(const uint8_t key[16])
{
    const auto& sb = tables().sbox;
    RoundKeys rk{};
    std::memcpy(rk.data(), key, 16);
    uint8_t rcon = 1;
    for(int i = 16; i < 176; i += 4) {
        uint8_t t[4] = {rk[i - 4], rk[i - 3], rk[i - 2], rk[i - 1]};
        if(i % 16 == 0) {
            const uint8_t first = t[0];
            t[0] = sb[t[1]] ^ rcon;
            t[1] = sb[t[2]];
            t[2] = sb[t[3]];
            t[3] = sb[first];
            rcon = xtime(rcon);
        }
        for(int j = 0; j < 4; j++) rk[i + j] = rk[i - 16 + j] ^ t[j];
    }
    return rk;
}

void
add_round_key(Block& s, const RoundKeys& rk, int round)
{
    for(int i = 0; i < 16; i++) s[i] ^= rk[round * 16 + i];
}

Block
decrypt_block(const Block& in, const RoundKeys& rk)
{
    const auto& inv = tables().inv_sbox;
    Block s = in;
    add_round_key(s, rk, 10);
    for(int round = 9; round >= 0; round--) {
        // InvShiftRows (state is column-major: s[col * 4 + row])
        Block t;
        for(int col = 0; col < 4; col++)
            for(int row = 0; row < 4; row++) t[((col + row) % 4) * 4 + row] = s[col * 4 + row];
        for(int i = 0; i < 16; i++) s[i] = inv[t[i]];
        add_round_key(s, rk, round);
        if(round == 0) break;
        for(int col = 0; col < 4; col++) {
            const uint8_t a0 = s[col * 4], a1 = s[col * 4 + 1], a2 = s[col * 4 + 2], a3 = s[col * 4 + 3];
            s[col * 4]     = gmul(a0, 14) ^ gmul(a1, 11) ^ gmul(a2, 13) ^ gmul(a3, 9);
            s[col * 4 + 1] = gmul(a0, 9) ^ gmul(a1, 14) ^ gmul(a2, 11) ^ gmul(a3, 13);
            s[col * 4 + 2] = gmul(a0, 13) ^ gmul(a1, 9) ^ gmul(a2, 14) ^ gmul(a3, 11);
            s[col * 4 + 3] = gmul(a0, 11) ^ gmul(a1, 13) ^ gmul(a2, 9) ^ gmul(a3, 14);
        }
    }
    return s;
}

// AES-128-CBC with PKCS#7 padding. False when the length or the padding is wrong.
bool
aes128_cbc_decrypt(
    const std::vector<uint8_t>& key, const uint8_t iv[16], const uint8_t* data, size_t len, std::string* out)
{
    if(key.size() != 16 || len == 0 || len % 16 != 0) return false;
    const RoundKeys rk = expand_key(key.data());
    std::string plain;
    plain.reserve(len);
    Block prev;
    std::memcpy(prev.data(), iv, 16);
    for(size_t off = 0; off < len; off += 16) {
        Block c;
        std::memcpy(c.data(), data + off, 16);
        Block p = decrypt_block(c, rk);
        for(int i = 0; i < 16; i++) p[i] ^= prev[i];
        plain.append(reinterpret_cast<const char*>(p.data()), 16);
        prev = c;
    }
    const uint8_t pad = static_cast<uint8_t>(plain.back());
    if(pad == 0 || pad > 16 || pad > plain.size()) return false;
    for(size_t i = plain.size() - pad; i < plain.size(); i++) {
        if(static_cast<uint8_t>(plain[i]) != pad) return false;
    }
    plain.resize(plain.size() - pad);
    *out = std::move(plain);
    return true;
}

} // namespace

// --- Login Data ---------------------------------------------------------------------------

LoginDataCopy::LoginDataCopy(const fs::path& source)
{
    std::error_code ec;
    const fs::path base = fs::temp_directory_path(ec);
    if(ec) return;
    fs::path dir;
#ifndef _WIN32
    // mkdtemp creates the directory atomically with mode 0700: the copy holds encrypted passwords.
    std::string pattern = (base / "orion-import-XXXXXX").string();
    std::vector<char> buf(pattern.begin(), pattern.end());
    buf.push_back('\0');
    if(!mkdtemp(buf.data())) return;
    dir = buf.data();
#else
    std::random_device random;
    dir = base / ("orion-import-" + std::to_string(random()));
    // Exclusive: true only when this call created it, so a pre-existing directory is never ours.
    if(!fs::create_directory(dir, ec) || ec) return;
    fs::permissions(dir, fs::perms::owner_all, fs::perm_options::replace, ec);
#endif
    m_dir = dir;
    const fs::path target = m_dir / source.filename();
    if(!fs::copy_file(source, target, ec)) return;
    const fs::path wal = source.string() + "-wal";
    if(fs::is_regular_file(wal, ec)) fs::copy_file(wal, target.string() + "-wal", ec);
    m_path = target;
}

LoginDataCopy::~LoginDataCopy()
{
    std::error_code ec;
    if(!m_dir.empty()) fs::remove_all(m_dir, ec);
}

std::vector<uint8_t>
chromium_derive_key(const std::string& safe_storage_password)
{
    // PBKDF2-HMAC-SHA1, one iteration, one 20-byte block of which 16 bytes are used.
    const std::string salt = "saltysalt";
    std::vector<uint8_t> msg(salt.begin(), salt.end());
    msg.insert(msg.end(), {0, 0, 0, 1});
    uint8_t block[20];
    crypto::hmac_sha1(
        reinterpret_cast<const uint8_t*>(safe_storage_password.data()), safe_storage_password.size(),
        msg.data(), msg.size(), block);
    return std::vector<uint8_t>(block, block + 16);
}

Error
chromium_decrypt_password(
    const std::vector<uint8_t>& value, const std::vector<std::string>& keyring_passwords, std::string* out)
{
    RAISE_CHECK(out);
    if(value.size() <= 3 || value[0] != 'v' || value[1] != '1' || (value[2] != '0' && value[2] != '1')) {
        RAISE(ErrorCode::invalid_format, "unsupported password encryption");
    }
    std::vector<std::string> candidates;
    if(value[2] == '0') candidates.push_back("peanuts");
    else candidates = keyring_passwords;
    if(candidates.empty()) RAISE(ErrorCode::not_found, "no key for the password");

    const uint8_t iv[16] = {' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' '};
    for(const auto& candidate : candidates) {
        std::string plain;
        if(aes128_cbc_decrypt(chromium_derive_key(candidate), iv, value.data() + 3, value.size() - 3, &plain)) {
            *out = std::move(plain);
            SUCCEED();
        }
    }
    RAISE(ErrorCode::invalid_format, "cannot decrypt the password");
}

std::vector<std::string>
chromium_keyring_applications(const std::string& browser_name)
{
    auto has = [&](const char* word) { return browser_name.find(word) != std::string::npos; };
    if(has("Chrome")) return {"chrome", "chromium"};
    if(has("Chromium")) return {"chromium", "chrome"};
    if(has("Brave")) return {"brave", "chromium"};
    if(has("Edge")) return {"microsoft-edge", "msedge", "chromium"};
    if(has("Vivaldi")) return {"vivaldi", "chromium"};
    if(has("Opera")) return {"opera", "chromium"};
    return {};
}

Error
chromium_read_passwords(
    const BrowserImportSource& source, const std::vector<std::string>& keyring_passwords,
    ChromiumPasswordsResult* out)
{
    RAISE_CHECK(out);
    *out = {};
    std::error_code ec;
    const fs::path file = fs::path(source.profile_dir) / "Login Data";
    const bool exists = fs::exists(file, ec);
    if(ec) RAISE(ErrorCode::open, "cannot access the profile folder %s", source.profile_dir.c_str());
    if(!exists) {
        // Distinguish a profile without passwords from a folder that cannot be listed at all.
        fs::directory_iterator probe(source.profile_dir, ec);
        if(ec) RAISE(ErrorCode::open, "cannot read the profile folder %s", source.profile_dir.c_str());
        SUCCEED();
    }
    LoginDataCopy copy(file);
    if(copy.path().empty()) RAISE(ErrorCode::open, "cannot copy Login Data from %s", source.profile_dir.c_str());

    auto db = Db::create();
    VERIFY(db->open(copy.path().string()));
    DbStmt stmt;
    VERIFY(db->query(
        "SELECT origin_url, username_value, password_value FROM logins "
        "WHERE blacklisted_by_user = 0 ORDER BY origin_url, username_value;",
        &stmt));
    while(stmt.next()) {
        const std::string url = stmt.text("origin_url");
        const std::string username = stmt.text("username_value");
        if(url.empty() || username.empty()) {
            out->skipped++;
            continue;
        }
        std::string password;
        if(chromium_decrypt_password(stmt.blob("password_value"), keyring_passwords, &password)) {
            out->skipped++;
            continue;
        }
        out->items.push_back(PasswordItemDto{
            .id = PasswordItemId(0),
            .profile_id = ProfileId(0),
            .url = url,
            .username = username,
            .password = std::move(password),
            .verification_key = "",
            .verification_code = "",
        });
    }
    VERIFY(stmt.error());
    SUCCEED();
}

} // namespace orion
