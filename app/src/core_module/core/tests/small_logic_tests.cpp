// Tests for small pure-logic parts of core: form analyzer, toolbar item names, filter list
// metadata, settings value parsing and the settings registry, and a few DTO helpers.

#include <map>
#include <set>
#include <string>
#include <vector>

#include <core/address_bar_layout.h>
#include <core/document_title.h>
#include <core/dto/programmable_button_dto.h>
#include <core/dto/settings_dto.h>
#include <core/dto/toolbar_item_dto.h>
#include <core/filter_list_metadata.h>
#include <core/form_analyzer/form.h>
#include <core/form_analyzer/form_field.h> // included twice on purpose: both headers have include guards
#include <core/settings.h>
#include <core/toolbar_item_util.h>
#include <core/user_media_decision.h>

#include "test_harness.h"

using namespace orion;

// ---- form analyzer -----------------------------------------------------------------------------

TEST(form_keeps_action_url_and_starts_empty)
{
    Form form("https://example.org/login");
    CHECK_EQ(form.get_action_url(), std::string("https://example.org/login"));
    CHECK(form.get_fields().empty());
    CHECK(form.get_field_by_name("user") == nullptr);
}

TEST(form_accepts_empty_action_url)
{
    Form form("");
    CHECK_EQ(form.get_action_url(), std::string());
}

TEST(form_add_field_is_fluent_and_keeps_order)
{
    Form form("a");
    Form& returned = form.add_field(FormField("user", "bob")).add_field(FormField("pass", "")).add_field(FormField("zip", "123"));
    CHECK(&returned == &form);
    const auto& fields = form.get_fields();
    CHECK_EQ(fields.size(), static_cast<size_t>(3));
    CHECK_EQ(fields[0].get_name(), std::string("user"));
    CHECK_EQ(fields[1].get_name(), std::string("pass"));
    CHECK_EQ(fields[2].get_name(), std::string("zip"));
    CHECK_EQ(fields[0].get_value(), std::string("bob"));
    CHECK_EQ(fields[1].get_value(), std::string());
}

TEST(form_get_field_by_name)
{
    Form form("a");
    form.add_field(FormField("user", "bob")).add_field(FormField("pass", "secret"));
    const FormField* user = form.get_field_by_name("user");
    CHECK(user != nullptr);
    if (user) CHECK_EQ(user->get_value(), std::string("bob"));
    CHECK(form.get_field_by_name("missing") == nullptr);
    CHECK(form.get_field_by_name("") == nullptr);
    CHECK(form.get_field_by_name("USER") == nullptr); // names are case sensitive
    // The returned pointer points into the form's own storage.
    CHECK(user == &form.get_fields()[0]);
}

TEST(form_duplicate_names_return_the_first_and_empty_name_is_findable)
{
    Form form("a");
    form.add_field(FormField("x", "first")).add_field(FormField("x", "second")).add_field(FormField("", "unnamed"));
    CHECK_EQ(form.get_field_by_name("x")->get_value(), std::string("first"));
    CHECK_EQ(form.get_field_by_name("")->get_value(), std::string("unnamed"));
}

// ---- toolbar item names ------------------------------------------------------------------------

TEST(toolbar_every_type_maps_to_a_unique_name_and_back)
{
    CHECK_EQ(global_toolbar_item_names.size(), global_toolbar_item_types.size());
    CHECK_EQ(global_toolbar_item_names.size(), static_cast<size_t>(31)); // not_set (0) .. tab_groups (30)
    std::set<std::string> seen;
    for (int64_t v = 0; v <= 30; v++) {
        const auto type = static_cast<ToolbarItemType>(v);
        const std::string name = toolbar_item_type_to_string(type);
        CHECK(!name.empty());
        CHECK(seen.insert(name).second);
        auto it = global_toolbar_item_types.find(name);
        CHECK(it != global_toolbar_item_types.end());
        if (it != global_toolbar_item_types.end()) CHECK(it->second == type);
    }
}

TEST(toolbar_known_names)
{
    CHECK_EQ(toolbar_item_type_to_string(ToolbarItemType::not_set), std::string("not_set"));
    CHECK_EQ(toolbar_item_type_to_string(ToolbarItemType::address_and_search), std::string("address_and_search"));
    CHECK_EQ(toolbar_item_type_to_string(ToolbarItemType::tab_groups), std::string("tab_groups"));
    CHECK(global_toolbar_item_types.at("back_forward") == ToolbarItemType::back_forward);
}

TEST(toolbar_unknown_type_gives_empty_string)
{
    CHECK_EQ(toolbar_item_type_to_string(static_cast<ToolbarItemType>(31)), std::string());
    CHECK_EQ(toolbar_item_type_to_string(static_cast<ToolbarItemType>(-1)), std::string());
    CHECK_EQ(toolbar_item_type_to_string(static_cast<ToolbarItemType>(1000000)), std::string());
    CHECK(global_toolbar_item_types.find("") == global_toolbar_item_types.end());
    CHECK(global_toolbar_item_types.find("Back_Forward") == global_toolbar_item_types.end());
}

// ---- DTO helpers -------------------------------------------------------------------------------

TEST(programmable_button_id_and_toolbar_item_id_convert_both_ways)
{
    CHECK_EQ(PROGRAMMABLE_BUTTON_ID(ToolbarItemId(42)).value, static_cast<int64_t>(42));
    CHECK_EQ(TOOLBAR_ITEM_ID(ProgrammableButtonId(7)).value, static_cast<int64_t>(7));
    CHECK_EQ(TOOLBAR_ITEM_ID(PROGRAMMABLE_BUTTON_ID(ToolbarItemId(-5))).value, static_cast<int64_t>(-5));
    CHECK_EQ(PROGRAMMABLE_BUTTON_ID(ToolbarItemId(0)).value, static_cast<int64_t>(0));
}

TEST(text_alignment_names)
{
    CHECK_EQ(settings::text_alingment_strings.size(), static_cast<size_t>(3));
    CHECK_EQ(settings::text_alingment_strings.at(settings::TextAlignment::not_set), std::string("not_set"));
    CHECK_EQ(settings::text_alingment_strings.at(settings::TextAlignment::left), std::string("left"));
    CHECK_EQ(settings::text_alingment_strings.at(settings::TextAlignment::justify), std::string("justify"));
}

TEST(strong_typedef_compares_and_defaults_to_zero)
{
    CHECK_EQ(ToolbarItemId().value, static_cast<int64_t>(0));
    CHECK(ToolbarItemId(3) == ToolbarItemId(3));
    CHECK(ToolbarItemId(3) != ToolbarItemId(4));
}

// ---- filter list metadata ----------------------------------------------------------------------

TEST(filter_list_metadata_is_not_empty_and_stable)
{
    const auto& list = filter_lists::get_metadata_list();
    CHECK(!list.empty());
    CHECK(&list == &filter_lists::get_metadata_list()); // same object on every call
}

TEST(filter_list_metadata_names_and_positions_are_unique_and_ordered)
{
    const auto& list = filter_lists::get_metadata_list();
    std::set<std::string> names;
    int64_t expected_position = 0;
    for (const auto& m : list) {
        CHECK(!m.name.empty());
        CHECK(names.insert(m.name).second);
        CHECK_EQ(m.position, expected_position); // positions are 0..n-1 in list order
        expected_position++;
    }
}

TEST(filter_list_metadata_entries_are_complete)
{
    for (const auto& m : filter_lists::get_metadata_list()) {
        CHECK(!m.display_name.empty());
        CHECK(!m.description.empty());
        CHECK(m.filter_type == FilterListType::builtin);
        CHECK(m.url.rfind("https://", 0) == 0);
        CHECK(!m.resource_path.empty());
        CHECK(m.resource_path.find("/filter_lists/") != std::string::npos);
        CHECK(m.resource_path.size() > 4 && m.resource_path.substr(m.resource_path.size() - 4) == ".txt");
        CHECK(m.raw_data.empty());
        CHECK(m.json_data.empty());
    }
}

TEST(filter_list_metadata_default_enabled_lists_are_embedded)
{
    // A list that is on by default must be shipped inside the app, otherwise a fresh profile needs the network.
    for (const auto& m : filter_lists::get_metadata_list()) {
        if (m.is_enabled) CHECK(m.is_data_embedded);
    }
    CHECK(filter_lists::get_metadata_list().front().name == "easylist");
}

// ---- settings value parsing --------------------------------------------------------------------

TEST(settings_parse_int64)
{
    int64_t v = -1;
    CHECK_OK(settings::parse_int64("0", &v));
    CHECK_EQ(v, static_cast<int64_t>(0));
    CHECK_OK(settings::parse_int64("-42", &v));
    CHECK_EQ(v, static_cast<int64_t>(-42));
    CHECK_OK(settings::parse_int64("9223372036854775807", &v));
    CHECK_EQ(v, static_cast<int64_t>(9223372036854775807LL));
    CHECK_OK(settings::parse_int64("-9223372036854775808", &v));
    CHECK_EQ(v, static_cast<int64_t>(-9223372036854775807LL - 1));
}

TEST(settings_parse_int64_rejects_bad_input_and_keeps_value)
{
    for (const char* bad : {"", " ", "abc", "12abc", "1.5", " 1", "1 ", "+5", "0x10", "9223372036854775808", "-"}) {
        int64_t v = 777;
        auto err = settings::parse_int64(bad, &v);
        if (!err) orion_test::fail(std::string("accepted: '") + bad + "'", __FILE__, __LINE__);
        CHECK_EQ(v, static_cast<int64_t>(777)); // untouched on failure
    }
}

TEST(settings_parse_double)
{
    double v = 0;
    CHECK_OK(settings::parse_double("1.5", &v));
    CHECK(v == 1.5);
    CHECK_OK(settings::parse_double("-0.25", &v));
    CHECK(v == -0.25);
    CHECK_OK(settings::parse_double("3", &v));
    CHECK(v == 3.0);
    CHECK_OK(settings::parse_double("1e3", &v));
    CHECK(v == 1000.0);
}

TEST(settings_parse_double_rejects_bad_input)
{
    for (const char* bad : {"", "x", "1.5x", " 1.5", "1,5", "+1.5"}) {
        double v = 9.5;
        if (!settings::parse_double(bad, &v)) orion_test::fail(std::string("accepted: '") + bad + "'", __FILE__, __LINE__);
        CHECK(v == 9.5);
    }
}

TEST(settings_unmarshal_bool_accepts_true_false_0_1_only)
{
    bool v = false;
    CHECK_OK(settings::unmarshal_value("true", &v));
    CHECK(v);
    CHECK_OK(settings::unmarshal_value("false", &v));
    CHECK(!v);
    CHECK_OK(settings::unmarshal_value("1", &v));
    CHECK(v);
    CHECK_OK(settings::unmarshal_value("0", &v));
    CHECK(!v);
    for (const char* bad : {"", "True", "TRUE", "yes", "2", "-1", " 1"}) {
        bool before = true;
        if (!settings::unmarshal_value(bad, &before)) orion_test::fail(std::string("accepted: '") + bad + "'", __FILE__, __LINE__);
    }
}

TEST(settings_unmarshal_text_and_integer_types)
{
    std::string s;
    CHECK_OK(settings::unmarshal_value("anything at all", &s));
    CHECK_EQ(s, std::string("anything at all"));
    CHECK_OK(settings::unmarshal_value("", &s));
    CHECK_EQ(s, std::string());

    int64_t i = 0;
    CHECK_OK(settings::unmarshal_value("12", &i));
    CHECK_EQ(i, static_cast<int64_t>(12));
    CHECK_ERR(settings::unmarshal_value("twelve", &i));

    FontSize fs;
    CHECK_OK(settings::unmarshal_value("18", &fs));
    CHECK_EQ(fs.value, static_cast<int64_t>(18));
    CHECK_ERR(settings::unmarshal_value("big", &fs));

    settings::TextAlignment ta = settings::TextAlignment::not_set;
    CHECK_OK(settings::unmarshal_value("2", &ta));
    CHECK(ta == settings::TextAlignment::justify);
    CHECK_ERR(settings::unmarshal_value("", &ta));
}

TEST(settings_marshal_then_unmarshal_roundtrips)
{
    {
        bool v = false;
        CHECK_OK(settings::unmarshal_value(settings::marshal_value(true), &v));
        CHECK(v);
        CHECK_EQ(settings::marshal_value(false), std::string("0"));
        CHECK_EQ(settings::marshal_value(true), std::string("1"));
    }
    {
        int64_t v = 0;
        CHECK_OK(settings::unmarshal_value(settings::marshal_value(static_cast<int64_t>(-9000000000LL)), &v));
        CHECK_EQ(v, static_cast<int64_t>(-9000000000LL));
    }
    {
        double v = 0;
        CHECK_OK(settings::unmarshal_value(settings::marshal_value(0.5), &v));
        CHECK(v == 0.5);
    }
    {
        settings::TextAlignment v = settings::TextAlignment::not_set;
        CHECK_OK(settings::unmarshal_value(settings::marshal_value(settings::TextAlignment::left), &v));
        CHECK(v == settings::TextAlignment::left);
    }
    {
        FontSize v;
        CHECK_OK(settings::unmarshal_value(settings::marshal_value(FontSize(21)), &v));
        CHECK_EQ(v.value, static_cast<int64_t>(21));
    }
}

TEST(settings_type_names)
{
    CHECK_EQ(std::string(settings::internal_setting_type_name<int64_t>()), std::string("integer"));
    CHECK_EQ(std::string(settings::internal_setting_type_name<bool>()), std::string("boolean"));
    CHECK_EQ(std::string(settings::internal_setting_type_name<double>()), std::string("real"));
    CHECK_EQ(std::string(settings::internal_setting_type_name<std::string>()), std::string("text"));
    CHECK_EQ(std::string(settings::internal_setting_type_name<settings::TextAlignment>()), std::string("integer"));
    CHECK_EQ(std::string(settings::internal_setting_type_name<FontSize>()), std::string("integer"));
}

// ---- settings registry (every declared setting) ------------------------------------------------

namespace {

std::vector<const settings::ISetting*>
all_registered_settings()
{
    std::vector<const settings::ISetting*> out;
    auto add = [&out](const std::vector<const settings::ISetting*>& v) { out.insert(out.end(), v.begin(), v.end()); };
    add(settings::general::all());
    add(settings::appearance::all());
    add(settings::tabs::all());
    add(settings::browsing::all());
    add(settings::sync::all());
    add(settings::passwords::all());
    add(settings::privacy::all());
    add(settings::search::all());
    add(settings::websites::all());
    add(settings::dialogs::add_bookmark::all());
    add(settings::website::specific::all());
    add(settings::advanced::all());
    add(settings::reset_orion::all());
    add(settings::filter_lists::all());
    add(settings::windows::all());
    add(settings::reader_mode::all());
    add(settings::common::onboarding::all());
    return out;
}

} // namespace

TEST(settings_registry_has_unique_well_formed_keys)
{
    const auto all = all_registered_settings();
    CHECK(all.size() > 50);
    std::set<std::string> keys;
    for (const auto* s : all) {
        const std::string key = s->key();
        CHECK(key.rfind("settings::", 0) == 0);
        CHECK(!s->key_name().empty());
        CHECK(!s->realm().empty());
        CHECK_EQ(key, s->realm() + "::" + s->key_name());
        if (!keys.insert(key).second) orion_test::fail("duplicate setting key: " + key, __FILE__, __LINE__);
    }
}

TEST(settings_registry_defaults_parse_back_for_their_declared_type)
{
    for (const auto* s : all_registered_settings()) {
        const std::string type = s->type();
        const std::string def = s->default_value_as_string();
        const std::string what = s->key() + " (" + type + ") default '" + def + "'";
        if (type == "integer") {
            int64_t v;
            if (settings::parse_int64(def, &v)) orion_test::fail("not an integer: " + what, __FILE__, __LINE__);
        } else if (type == "boolean") {
            bool v;
            if (settings::unmarshal_value(def, &v)) orion_test::fail("not a boolean: " + what, __FILE__, __LINE__);
        } else if (type == "real") {
            double v;
            if (settings::parse_double(def, &v)) orion_test::fail("not a real: " + what, __FILE__, __LINE__);
        } else if (type != "text") {
            orion_test::fail("unknown type: " + what, __FILE__, __LINE__);
        }
    }
}

TEST(settings_registry_known_defaults)
{
    CHECK_EQ(settings::general::homepage.default_value(), std::string("https://kagi.com/"));
    CHECK_EQ(settings::general::homepage.key(), std::string("settings::general::homepage"));
    CHECK_EQ(settings::general::show_warning_before_quitting.default_value_as_string(), std::string("1"));
    CHECK_EQ(settings::general::low_power_mode.default_value_as_string(), std::string("0"));
    CHECK_EQ(settings::appearance::web_preview_width.default_value_as_string(), std::string("800"));
    CHECK_EQ(settings::appearance::default_font_size.default_value().value, static_cast<int64_t>(16));
}

// ---- getUserMedia permission decisions ---------------------------------------------------------

using CamS = settings::CameraWebsiteSetting;
using MicS = settings::MicrophoneWebsiteSetting;

static bool
media_decision_is(bool video, bool audio, CamS cam, MicS mic, UserMediaDecision expected)
{
    return decide_user_media_request(video, audio, cam, mic) == expected;
}

TEST(user_media_combined_both_allow_is_allowed_without_prompt)
{
    CHECK(media_decision_is(true, true, CamS::allow, MicS::allow, UserMediaDecision::allow));
}

TEST(user_media_combined_camera_allow_mic_deny_is_denied)
{
    CHECK(media_decision_is(true, true, CamS::allow, MicS::deny, UserMediaDecision::deny));
}

TEST(user_media_combined_camera_deny_mic_allow_is_denied)
{
    CHECK(media_decision_is(true, true, CamS::deny, MicS::allow, UserMediaDecision::deny));
}

TEST(user_media_combined_both_deny_is_denied)
{
    CHECK(media_decision_is(true, true, CamS::deny, MicS::deny, UserMediaDecision::deny));
}

TEST(user_media_combined_deny_wins_over_unset_and_ask)
{
    CHECK(media_decision_is(true, true, CamS::deny, MicS::not_set, UserMediaDecision::deny));
    CHECK(media_decision_is(true, true, CamS::not_set, MicS::deny, UserMediaDecision::deny));
    CHECK(media_decision_is(true, true, CamS::deny, MicS::ask, UserMediaDecision::deny));
    CHECK(media_decision_is(true, true, CamS::ask, MicS::deny, UserMediaDecision::deny));
}

TEST(user_media_combined_both_unset_or_ask_prompts)
{
    CHECK(media_decision_is(true, true, CamS::not_set, MicS::not_set, UserMediaDecision::ask));
    CHECK(media_decision_is(true, true, CamS::ask, MicS::ask, UserMediaDecision::ask));
}

TEST(user_media_combined_one_allow_one_unset_prompts)
{
    // The old behaviour granted the microphone silently when only the camera was allowed.
    CHECK(media_decision_is(true, true, CamS::allow, MicS::not_set, UserMediaDecision::ask));
    CHECK(media_decision_is(true, true, CamS::not_set, MicS::allow, UserMediaDecision::ask));
    CHECK(media_decision_is(true, true, CamS::allow, MicS::ask, UserMediaDecision::ask));
    CHECK(media_decision_is(true, true, CamS::ask, MicS::allow, UserMediaDecision::ask));
}

TEST(user_media_camera_only_uses_only_the_camera_setting)
{
    CHECK(media_decision_is(true, false, CamS::allow, MicS::deny, UserMediaDecision::allow));
    CHECK(media_decision_is(true, false, CamS::deny, MicS::allow, UserMediaDecision::deny));
    CHECK(media_decision_is(true, false, CamS::not_set, MicS::allow, UserMediaDecision::ask));
    CHECK(media_decision_is(true, false, CamS::ask, MicS::deny, UserMediaDecision::ask));
}

TEST(user_media_microphone_only_uses_only_the_microphone_setting)
{
    CHECK(media_decision_is(false, true, CamS::deny, MicS::allow, UserMediaDecision::allow));
    CHECK(media_decision_is(false, true, CamS::allow, MicS::deny, UserMediaDecision::deny));
    CHECK(media_decision_is(false, true, CamS::allow, MicS::not_set, UserMediaDecision::ask));
    CHECK(media_decision_is(false, true, CamS::deny, MicS::ask, UserMediaDecision::ask));
}

TEST(user_media_always_and_never_store_both_settings_for_a_combined_request)
{
    UserMediaPersistTargets both = user_media_persist_targets(true, true);
    CHECK(both.camera);
    CHECK(both.microphone);
}

TEST(user_media_always_and_never_store_only_the_requested_kind_for_a_single_request)
{
    UserMediaPersistTargets camera = user_media_persist_targets(true, false);
    CHECK(camera.camera);
    CHECK(!camera.microphone);
    UserMediaPersistTargets mic = user_media_persist_targets(false, true);
    CHECK(!mic.camera);
    CHECK(mic.microphone);
}

// ---- address bar layout ------------------------------------------------------------------------

TEST(address_bar_insets_reserve_space_for_visible_groups)
{
    auto i = address_bar_insets(52, 80, 4, 400, 100);
    CHECK_EQ(i.start, 56);
    CHECK_EQ(i.end, 84);
}

TEST(address_bar_insets_are_zero_for_empty_groups)
{
    auto i = address_bar_insets(0, 0, 4, 400, 100);
    CHECK_EQ(i.start, 0);
    CHECK_EQ(i.end, 0);
}

TEST(address_bar_insets_keep_minimum_text_width)
{
    auto i = address_bar_insets(100, 200, 4, 300, 100);
    CHECK_EQ(i.start, 104);
    CHECK_EQ(i.end, 96);
    CHECK(i.start + i.end <= 200);
    auto narrow = address_bar_insets(100, 200, 4, 50, 100);
    CHECK_EQ(narrow.start, 0);
    CHECK_EQ(narrow.end, 0);
}

// ---- document title ----------------------------------------------------------------------------

TEST(pdf_file_name_from_plain_and_viewer_uris)
{
    CHECK_EQ(pdf_file_name_from_uri("https://example.org/a/dummy.pdf"), std::string("dummy.pdf"));
    CHECK_EQ(pdf_file_name_from_uri("https://example.org/a/My%20Doc.PDF?x=1#p2"), std::string("My Doc.PDF"));
    CHECK_EQ(pdf_file_name_from_uri("webkit-pdfjs-viewer://pdfjs/web/viewer.html?file=https%3A%2F%2Fe.org%2Fx%2Fr.pdf"),
        std::string("r.pdf"));
    CHECK_EQ(pdf_file_name_from_uri("https://example.org/page.html"), std::string());
    CHECK_EQ(pdf_file_name_from_uri(".pdf"), std::string());
    CHECK_EQ(pdf_file_name_from_uri("webkit-pdfjs-viewer://pdfjs/web/viewer.html"), std::string());
}

TEST(effective_document_title_prefers_page_title)
{
    CHECK_EQ(effective_document_title("Real Title", "https://e.org/a.pdf"), std::string("Real Title"));
    CHECK_EQ(effective_document_title("", "https://e.org/a.pdf"), std::string("a.pdf"));
    CHECK_EQ(effective_document_title(nullptr, "https://e.org/a.pdf"), std::string("a.pdf"));
    CHECK_EQ(effective_document_title(nullptr, nullptr), std::string());
    CHECK_EQ(effective_document_title("", "https://e.org/"), std::string());
}
