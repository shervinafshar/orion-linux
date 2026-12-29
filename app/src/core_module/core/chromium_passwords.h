#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <common/src/error.h>
#include <core/browser_import.h>
#include <core/dto/password_item_dto.h>

namespace orion {

// Saved passwords of a Chromium-family browser profile (Chrome, Chromium, Brave, Edge,
// Vivaldi, Opera). The `Login Data` SQLite file holds each password encrypted:
//   "v10" + AES-128-CBC ciphertext, key from the fixed password "peanuts" (no keyring)
//   "v11" + AES-128-CBC ciphertext, key from the browser's "Safe Storage" keyring entry
// key = PBKDF2-HMAC-SHA1(password, "saltysalt", 1 iteration, 16 bytes), IV = 16 spaces.

// The key for a Safe Storage password.
std::vector<uint8_t> chromium_derive_key(const std::string& safe_storage_password);

// Decrypts one `password_value`. keyring_passwords are the candidates read from the keyring
// (v11); v10 always uses "peanuts". Fails for an unknown prefix or when no key fits.
Error chromium_decrypt_password(
    const std::vector<uint8_t>& value, const std::vector<std::string>& keyring_passwords, std::string* out);

// The libsecret `application` attribute values the browser may have used for its Safe Storage
// entry, most likely first (e.g. "chrome" for "Google Chrome"). Empty for an unknown browser.
std::vector<std::string> chromium_keyring_applications(const std::string& browser_name);

// A private copy (with its write-ahead log) of a `Login Data` file, so a running browser's lock
// does not matter. The directory is created by this object (mode 0700) and removed on destruction;
// path() is empty when the copy failed. A directory this object did not create is never removed.
class LoginDataCopy {
public:
    explicit LoginDataCopy(const std::filesystem::path& source);
    ~LoginDataCopy();
    LoginDataCopy(const LoginDataCopy&) = delete;
    LoginDataCopy& operator=(const LoginDataCopy&) = delete;
    const std::filesystem::path& path() const { return m_path; }
    const std::filesystem::path& dir() const { return m_dir; }

private:
    std::filesystem::path m_dir;
    std::filesystem::path m_path;
};

struct ChromiumPasswordsResult {
    std::vector<PasswordItemDto> items; // decrypted, profile_id not set
    int skipped = 0;                    // blocked-site markers aside: no username, or cannot be decrypted
};

// Reads and decrypts the profile's logins from a copy of `Login Data`. The profile folder not
// being readable (sandbox, permissions) is an error; a profile without `Login Data` gives no items.
// Passwords are never logged.
Error chromium_read_passwords(
    const BrowserImportSource& source, const std::vector<std::string>& keyring_passwords,
    ChromiumPasswordsResult* out);

} // namespace orion
