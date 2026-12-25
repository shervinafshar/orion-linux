#pragma once

// JSON (de)serialization of the password item list stored in the secret service.
// Kept free of libsecret and D-Bus so it can be unit tested.
//
// Stored format (must stay byte-compatible with existing vault entries): a JSON array of
// objects with string fields id, profile_id, url, username, password, verification_key,
// verification_code. id and profile_id are strings to keep int64 precision.

#include <optional>
#include <string>
#include <vector>

#include <rfl/json.hpp>

#include <common/src/error.h>
#include <common/src/string_util.h>
#include <core/dto/password_item_dto.h>

namespace orion::libsecret {

namespace detail {

// Field order here is the key order in the stored JSON.
struct StoredPasswordItem {
    std::string id;
    std::string profile_id;
    std::string url;
    std::string username;
    std::string password;
    std::string verification_key;
    std::string verification_code;
};

// Used for reading only: a missing field reads as an empty string, as it did with JSON.parse.
struct StoredPasswordItemLenient {
    std::optional<std::string> id;
    std::optional<std::string> profile_id;
    std::optional<std::string> url;
    std::optional<std::string> username;
    std::optional<std::string> password;
    std::optional<std::string> verification_key;
    std::optional<std::string> verification_code;
};

} // namespace detail

inline std::string
password_items_to_json(const std::vector<PasswordItemDto>& items)
{
    std::vector<detail::StoredPasswordItem> stored;
    stored.reserve(items.size());
    for (const PasswordItemDto& item : items) {
        stored.push_back(detail::StoredPasswordItem{
            .id = std::to_string(item.id.value),
            .profile_id = std::to_string(item.profile_id.value),
            .url = item.url,
            .username = item.username,
            .password = item.password,
            .verification_key = item.verification_key,
            .verification_code = item.verification_code,
        });
    }
    return rfl::json::write(stored);
}

inline Error
password_items_from_json(const std::string& json, std::vector<PasswordItemDto>* out_items)
{
    RAISE_CHECK(out_items);

    auto parsed = rfl::json::read<std::vector<detail::StoredPasswordItemLenient>>(json);
    if (!parsed) {
        RAISE(ErrorCode::io, "stored password items is not a valid JSON array: %s", parsed.error().what().c_str());
    }

    std::vector<PasswordItemDto> items;
    items.reserve(parsed->size());
    for (const auto& s : *parsed) {
        PasswordItemId id{};
        VERIFY(orion::str::try_parse_int64(s.id.value_or(""), &id.value));

        ProfileId profile_id{};
        VERIFY(orion::str::try_parse_int64(s.profile_id.value_or(""), &profile_id.value));

        items.push_back(PasswordItemDto{
            .id = id,
            .profile_id = profile_id,
            .url = s.url.value_or(""),
            .username = s.username.value_or(""),
            .password = s.password.value_or(""),
            .verification_key = s.verification_key.value_or(""),
            .verification_code = s.verification_code.value_or(""),
        });
    }

    *out_items = std::move(items);
    SUCCEED();
}

} // namespace orion::libsecret
