#pragma once

#include <string>
#include <vector>

#include <core/browser_import.h>

namespace orion {

// A saved login read from a Firefox profile.
struct FirefoxLogin {
    std::string url;      // the login's origin, e.g. "https://example.com"
    std::string username;
    std::string password;
};

enum class FirefoxPasswordsStatus {
    ok,
    // libnss3 is not installed (it is loaded at run time, not linked).
    nss_unavailable,
    // The profile has a primary password and none (or an empty one) was given.
    primary_password_required,
    // The primary password given does not unlock the profile.
    primary_password_wrong,
    // No logins.json / key4.db (for example an old profile with key3.db), or
    // the files could not be read, or NSS could not open them.
    unreadable,
};

struct FirefoxPasswordsResult {
    FirefoxPasswordsStatus status = FirefoxPasswordsStatus::unreadable;
    std::vector<FirefoxLogin> logins;
    int undecryptable = 0; // entries that could not be decrypted or had no usable url/user name
};

// True when the profile has a non-empty logins.json.
bool firefox_profile_has_logins(const BrowserImportSource& source);

// Reads and decrypts the profile's saved logins with NSS (PK11SDR_Decrypt),
// working on a copy of key4.db. primary_password may be empty. Never logs
// credentials. Only one call runs at a time in the process; if NSS is already
// initialised by something else in the process the result is unreadable.
FirefoxPasswordsResult read_firefox_passwords(const BrowserImportSource& source, const std::string& primary_password);

// The logins as CSV with the header "url,username,password", the format
// CoreApi::import_password_items_from_csv reads.
std::string firefox_logins_to_csv(const std::vector<FirefoxLogin>& logins);

} // namespace orion
