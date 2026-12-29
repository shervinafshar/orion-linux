#include <core/browser_import/firefox_passwords.h>

#include <common/src/log.h>

#include <rfl/json.hpp>

#ifndef _WIN32
#include <dlfcn.h>
#include <stdlib.h>
#endif

#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <sstream>

namespace fs = std::filesystem;

namespace orion {

#ifdef _WIN32

// libnss3 is only loaded on POSIX systems.
bool
firefox_profile_has_logins(const BrowserImportSource&)
{
    return false;
}

FirefoxPasswordsResult
read_firefox_passwords(const BrowserImportSource&, const std::string&)
{
    FirefoxPasswordsResult result;
    result.status = FirefoxPasswordsStatus::nss_unavailable;
    return result;
}

#else

namespace {

// --- libnss3, loaded at run time -------------------------------------------
// Only the few declarations needed are repeated here so that neither the
// build nor the Flatpak needs the NSS headers or a link dependency.

struct SecItem {
    int type; // SECItemType; siBuffer = 0
    unsigned char* data;
    unsigned int len;
};

using SecStatus = int; // SECSuccess = 0
constexpr SecStatus sec_success = 0;

struct Nss {
    void* handle = nullptr;
    SecStatus (*init)(const char* dir, const char* cert_prefix, const char* key_prefix, const char* secmod,
        unsigned flags) = nullptr;
    SecStatus (*shutdown)() = nullptr;
    int (*is_initialized)() = nullptr;
    void* (*get_internal_key_slot)() = nullptr;
    void (*free_slot)(void* slot) = nullptr;
    int (*need_login)(void* slot) = nullptr;
    SecStatus (*check_user_password)(void* slot, const char* password) = nullptr;
    SecStatus (*sdr_decrypt)(SecItem* data, SecItem* result, void* ctx) = nullptr;
    void (*item_zfree)(SecItem* item, int free_item) = nullptr;
};

const Nss*
load_nss()
{
    static const Nss nss = [] {
        Nss n;
        for(const char* name : {"libnss3.so", "libnss3.so.0"}) {
            n.handle = dlopen(name, RTLD_NOW | RTLD_LOCAL);
            if(n.handle) break;
        }
        if(!n.handle) return Nss{};
        auto sym = [&](const char* name) { return dlsym(n.handle, name); };
        n.init = reinterpret_cast<decltype(n.init)>(sym("NSS_Initialize"));
        n.shutdown = reinterpret_cast<decltype(n.shutdown)>(sym("NSS_Shutdown"));
        n.is_initialized = reinterpret_cast<decltype(n.is_initialized)>(sym("NSS_IsInitialized"));
        n.get_internal_key_slot = reinterpret_cast<decltype(n.get_internal_key_slot)>(sym("PK11_GetInternalKeySlot"));
        n.free_slot = reinterpret_cast<decltype(n.free_slot)>(sym("PK11_FreeSlot"));
        n.need_login = reinterpret_cast<decltype(n.need_login)>(sym("PK11_NeedLogin"));
        n.check_user_password = reinterpret_cast<decltype(n.check_user_password)>(sym("PK11_CheckUserPassword"));
        n.sdr_decrypt = reinterpret_cast<decltype(n.sdr_decrypt)>(sym("PK11SDR_Decrypt"));
        n.item_zfree = reinterpret_cast<decltype(n.item_zfree)>(sym("SECITEM_ZfreeItem"));
        if(!n.init || !n.shutdown || !n.is_initialized || !n.get_internal_key_slot || !n.free_slot || !n.need_login
            || !n.check_user_password || !n.sdr_decrypt || !n.item_zfree) {
            return Nss{};
        }
        return n;
    }();
    return nss.handle ? &nss : nullptr;
}

// NSS has process-wide state: one profile at a time.
std::mutex nss_mutex;

// --- Files -----------------------------------------------------------------

std::optional<std::string>
read_file(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if(!in) return std::nullopt;
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

// A private temporary directory holding copies of the key database, so the
// original is never opened by NSS (it may be in use, and NSS may write).
class KeyDbCopy {
public:
    explicit KeyDbCopy(const fs::path& profile)
    {
        std::error_code ec;
        std::string pattern = (fs::temp_directory_path(ec) / "orion-nss-XXXXXX").string();
        if(ec) return;
        std::vector<char> buf(pattern.begin(), pattern.end());
        buf.push_back('\0');
        if(!mkdtemp(buf.data())) return; // mode 0700
        m_dir = buf.data();
        for(const char* name : {"key4.db", "key4.db-wal"}) {
            const fs::path from = profile / name;
            if(fs::is_regular_file(from, ec)) {
                fs::copy_file(from, m_dir / name, ec);
                if(ec && std::string(name) == "key4.db") {
                    cleanup();
                    return;
                }
            }
        }
        m_ok = fs::is_regular_file(m_dir / "key4.db", ec);
    }
    ~KeyDbCopy() { cleanup(); }
    KeyDbCopy(const KeyDbCopy&) = delete;
    KeyDbCopy& operator=(const KeyDbCopy&) = delete;

    bool ok() const { return m_ok; }
    std::string config_dir() const { return "sql:" + m_dir.string(); }

private:
    void cleanup()
    {
        std::error_code ec;
        if(!m_dir.empty()) fs::remove_all(m_dir, ec);
        m_dir.clear();
        m_ok = false;
    }
    fs::path m_dir;
    bool m_ok = false;
};

// --- Base64 ----------------------------------------------------------------

std::optional<std::string>
base64_decode(const std::string& text)
{
    std::string out;
    unsigned buffer = 0;
    int bits = 0;
    for(const char c : text) {
        int v;
        if(c >= 'A' && c <= 'Z') v = c - 'A';
        else if(c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if(c >= '0' && c <= '9') v = c - '0' + 52;
        else if(c == '+') v = 62;
        else if(c == '/') v = 63;
        else if(c == '=' || c == '\n' || c == '\r' || c == ' ') continue;
        else return std::nullopt;
        buffer = (buffer << 6) | static_cast<unsigned>(v);
        bits += 6;
        if(bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<char>((buffer >> bits) & 0xff));
        }
    }
    return out;
}

// --- logins.json ------------------------------------------------------------

struct RawLogin {
    std::string url, enc_username, enc_password;
};

std::optional<std::vector<RawLogin>>
read_logins_json(const fs::path& path)
{
    auto text = read_file(path);
    if(!text) return std::nullopt;
    auto parsed = rfl::json::read<rfl::Generic>(*text);
    if(!parsed) return std::nullopt;
    auto root = parsed->to_object();
    if(!root) return std::nullopt;
    auto list = root->get("logins").and_then([](const rfl::Generic& g) { return g.to_array(); });
    if(!list) return std::vector<RawLogin>{};
    std::vector<RawLogin> out;
    for(const auto& entry : *list) {
        auto object = entry.to_object();
        if(!object) continue;
        auto str = [&](const char* key) {
            return object->get(key).and_then([](const rfl::Generic& g) { return g.to_string(); }).value_or("");
        };
        out.push_back({str("hostname"), str("encryptedUsername"), str("encryptedPassword")});
    }
    return out;
}

// Decrypts one base64 PK11SDR blob. nullopt on any failure.
std::optional<std::string>
decrypt(const Nss& nss, const std::string& base64)
{
    auto bytes = base64_decode(base64);
    if(!bytes || bytes->empty()) return std::nullopt;
    SecItem in{0, reinterpret_cast<unsigned char*>(bytes->data()), static_cast<unsigned>(bytes->size())};
    SecItem out{0, nullptr, 0};
    if(nss.sdr_decrypt(&in, &out, nullptr) != sec_success) return std::nullopt;
    std::string text(reinterpret_cast<const char*>(out.data), out.len);
    if(out.data) memset(out.data, 0, out.len);
    nss.item_zfree(&out, 0);
    return text;
}

} // namespace

bool
firefox_profile_has_logins(const BrowserImportSource& source)
{
    std::error_code ec;
    const fs::path file = fs::path(source.profile_dir) / "logins.json";
    return source.kind == BrowserImportSource::Kind::firefox && fs::is_regular_file(file, ec)
        && fs::file_size(file, ec) > 0;
}

FirefoxPasswordsResult
read_firefox_passwords(const BrowserImportSource& source, const std::string& primary_password)
{
    FirefoxPasswordsResult result;
    const fs::path profile(source.profile_dir);

    const Nss* nss = load_nss();
    if(!nss) {
        result.status = FirefoxPasswordsStatus::nss_unavailable;
        return result;
    }
    auto raw = read_logins_json(profile / "logins.json");
    if(!raw) return result; // unreadable
    if(raw->empty()) {
        result.status = FirefoxPasswordsStatus::ok;
        return result;
    }

    KeyDbCopy copy(profile);
    if(!copy.ok()) return result; // no key4.db (legacy key3.db is not supported)

    std::lock_guard lock(nss_mutex);
    if(nss->is_initialized()) return result; // NSS belongs to someone else in this process
    // Only key4.db is copied, so NSS creates the rest (cert9.db, pkcs11.txt) next to it in the private
    // copy. Do not pass READONLY/NOCERTDB/NOMODDB: they make the token report no login requirement.
    constexpr unsigned nss_init_noroot = 0x10;
    if(nss->init(copy.config_dir().c_str(), "", "", "secmod.db", nss_init_noroot) != sec_success) {
        return result;
    }

    void* slot = nss->get_internal_key_slot();
    if(!slot) {
        nss->shutdown();
        return result;
    }

    bool unlocked = true;
    if(nss->need_login(slot)) {
        if(primary_password.empty()) {
            result.status = FirefoxPasswordsStatus::primary_password_required;
            unlocked = false;
        } else if(nss->check_user_password(slot, primary_password.c_str()) != sec_success) {
            result.status = FirefoxPasswordsStatus::primary_password_wrong;
            unlocked = false;
        }
    }

    if(unlocked) {
        for(const auto& login : *raw) {
            auto username = decrypt(*nss, login.enc_username);
            auto password = decrypt(*nss, login.enc_password);
            if(!username || !password || login.url.empty() || username->empty()) {
                result.undecryptable++;
                continue;
            }
            result.logins.push_back({login.url, std::move(*username), std::move(*password)});
        }
        result.status = FirefoxPasswordsStatus::ok;
    }

    nss->free_slot(slot);
    if(nss->shutdown() != sec_success) {
        log_warning("firefox password import: NSS did not shut down cleanly");
    }
    return result;
}

#endif // _WIN32

std::string
firefox_logins_to_csv(const std::vector<FirefoxLogin>& logins)
{
    auto field = [](const std::string& value) {
        std::string out = "\"";
        for(const char c : value) {
            if(c == '"') out += '"';
            out += c;
        }
        return out + "\"";
    };
    std::string csv = "url,username,password\n";
    for(const auto& login : logins) {
        csv += field(login.url) + "," + field(login.username) + "," + field(login.password) + "\n";
    }
    return csv;
}

} // namespace orion
