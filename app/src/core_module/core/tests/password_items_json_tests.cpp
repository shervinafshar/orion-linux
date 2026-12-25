// Tests for the JSON stored in the secret service by platform/libsecret. No libsecret or D-Bus.

#include <string>
#include <vector>

#include <platform/libsecret/password_items_json.h>

#include "test_harness.h"

using namespace orion;
using namespace orion::libsecret;

namespace {

PasswordItemDto
make_item(int64_t id, int64_t profile_id, const char* url, const char* user, const char* pass)
{
    return PasswordItemDto{
        .id = PasswordItemId(id),
        .profile_id = ProfileId(profile_id),
        .url = url,
        .username = user,
        .password = pass,
        .verification_key = "key",
        .verification_code = "code",
    };
}

} // namespace

TEST(password_items_json_round_trip)
{
    std::vector<PasswordItemDto> items = {
        make_item(1, 2, "https://example.com", "user", "p\"a\\ss\nw\xC3\xB6rd"),
        make_item(9223372036854775807LL, 3, "https://a.org", "", ""),
    };
    std::vector<PasswordItemDto> out;
    CHECK_OK(password_items_from_json(password_items_to_json(items), &out));
    CHECK_EQ(out.size(), items.size());
    for (size_t i = 0; i < out.size() && i < items.size(); ++i) {
        CHECK(out[i].id == items[i].id);
        CHECK(out[i].profile_id == items[i].profile_id);
        CHECK_EQ(out[i].url, items[i].url);
        CHECK_EQ(out[i].username, items[i].username);
        CHECK_EQ(out[i].password, items[i].password);
        CHECK_EQ(out[i].verification_key, items[i].verification_key);
        CHECK_EQ(out[i].verification_code, items[i].verification_code);
    }
}

TEST(password_items_json_format_matches_existing_vault_entries)
{
    // Exactly what JSON.stringify produced for the old JSC implementation.
    const std::string legacy =
        R"([{"id":"1","profile_id":"2","url":"https://example.com","username":"user","password":"p\"w","verification_key":"key","verification_code":"code"}])";
    std::vector<PasswordItemDto> out;
    CHECK_OK(password_items_from_json(legacy, &out));
    CHECK_EQ(out.size(), static_cast<size_t>(1));
    CHECK(out[0].id == PasswordItemId(1));
    CHECK(out[0].profile_id == ProfileId(2));
    CHECK_EQ(out[0].password, std::string("p\"w"));
    CHECK_EQ(password_items_to_json(out), legacy);
}

TEST(password_items_json_empty_list_and_bad_input)
{
    std::vector<PasswordItemDto> out;
    CHECK_EQ(password_items_to_json({}), std::string("[]"));
    CHECK_OK(password_items_from_json("[]", &out));
    CHECK(out.empty());
    CHECK_ERR(password_items_from_json("not json", &out));
    CHECK_ERR(password_items_from_json("{}", &out));
    CHECK_ERR(password_items_from_json(R"([{"id":"x","profile_id":"1"}])", &out));
}

TEST(password_items_json_error_mid_array_leaves_output_unchanged)
{
    std::vector<PasswordItemDto> out = {make_item(7, 8, "https://keep.me", "u", "p")};
    const std::string json =
        R"([{"id":"1","profile_id":"2"},{"id":"bad","profile_id":"2"},{"id":"3","profile_id":"2"}])";
    CHECK_ERR(password_items_from_json(json, &out));
    CHECK_EQ(out.size(), static_cast<size_t>(1));
    CHECK(out[0].id == PasswordItemId(7));
    CHECK_EQ(out[0].url, std::string("https://keep.me"));
}
