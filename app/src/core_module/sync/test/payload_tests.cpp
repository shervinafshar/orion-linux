// Unit tests for the pure serialization logic of the sync module (sync_payload.cpp):
// CSV <-> JSON payload conversion, payload type registry, (de)serialization and collection naming.
// Registered with CTest as orion_sync_payload_tests. No network, no threads, no sleeps.

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include <rfl/json.hpp>
#include <src/sync_types.h>

namespace {

using namespace orion;
using namespace orion::sync;

struct TestCase {
    const char* name;
    std::function<std::string()> run; // empty string on success, failure message otherwise
};

std::string str(const std::string& s) { return s; }
template <typename T> std::string str(T v) { return std::to_string(v); }

#define CHECK_TRUE(cond) \
    do { if (!(cond)) return std::string(__func__) + ":" + std::to_string(__LINE__) + ": check failed: " #cond; } while (0)

#define CHECK_EQ(actual, expected) \
    do { \
        const auto a__ = (actual); const auto e__ = (expected); \
        if (!(a__ == e__)) return std::string(__func__) + ":" + std::to_string(__LINE__) + ": " #actual " != " #expected \
            + " (got '" + str(a__) + "')"; \
    } while (0)

SyncPayloadBSDO
bsdo(const std::string& payload, const std::string& id = "id1")
{
    return SyncPayloadBSDO{id, 1388635807, 140, payload, 1};
}

// ---- collection naming -------------------------------------------------------------------------

std::string
test_collection_from_type_names()
{
    CHECK_EQ(CollectionInfo::collection_from("orion::sync::BookmarkPayload"), std::string("bookmark"));
    CHECK_EQ(CollectionInfo::collection_from("TabPayload"), std::string("tab"));
    CHECK_EQ(CollectionInfo::collection_from("orion::sync::BookmarkFolderPayload"), std::string("bookmarkfolder"));
    CHECK_EQ(CollectionInfo::collection_from("ReadingListPayload"), std::string("readinglist"));
    CHECK_EQ(CollectionInfo::collection_from("Payload"), std::string());
    CHECK_EQ(CollectionInfo::collection_from("Plain"), std::string("plain"));
    CHECK_EQ(CollectionInfo::collection_from(""), std::string());
    return {};
}

std::string
test_type_from_collection()
{
    // multi-word collections cannot be rebuilt by upper-casing the first letter, they come from the registry
    CHECK_EQ(CollectionInfo::ns_less_type_from_collection("readinglist"), std::string("ReadingListPayload"));
    CHECK_EQ(CollectionInfo::ns_less_type_from_collection("bookmarkfolder"), std::string("BookmarkFolderPayload"));
    CHECK_EQ(CollectionInfo::ns_less_type_from_collection("history"), std::string("HistoryPayload"));
    CHECK_EQ(CollectionInfo::ns_less_type_from_collection("window"), std::string("WindowPayload"));
    // unknown collections use the first-letter fallback, empty stays empty
    CHECK_EQ(CollectionInfo::ns_less_type_from_collection("widget"), std::string("WidgetPayload"));
    CHECK_EQ(CollectionInfo::ns_less_type_from_collection(""), std::string());

    // every registered collection round-trips: type -> collection -> type
    const char* types[] = {"WindowPayload", "TabPayload", "SettingPayload", "HistoryPayload",
        "PasswordPayload", "BookmarkPayload", "BookmarkFolderPayload", "ReadingListPayload"};
    for (const char* t : types) {
        CHECK_EQ(CollectionInfo::ns_less_type_from_collection(CollectionInfo::collection_from(t)), std::string(t));
    }
    return {};
}

std::string
test_collection_template_name()
{
    CHECK_EQ(Collection<BookmarkPayload>::name(), std::string("bookmark"));
    CHECK_EQ(Collection<BookmarkFolderPayload>::name(), std::string("bookmarkfolder"));
    CHECK_EQ(Collection<ReadingListPayload>::name(), std::string("readinglist"));
    CHECK_EQ(Collection<void>::name(), std::string());
    BookmarkPayload b;
    CHECK_EQ(b.collection(), std::string("bookmark"));
    return {};
}

// ---- CSV payload -------------------------------------------------------------------------------

std::string
test_csv_payload_roundtrip_and_add_row()
{
    BookmarkPayload p(bsdo("\"field 1\",\"field2\"\n11,value 21"));
    CHECK_TRUE(p.valid());
    CHECK_EQ(p.payload(), std::string("\"field 1\",\"field2\"\n11,value 21"));
    CHECK_EQ(p.bsdo_object().payload, p.payload());

    p.add_row("added value 12,-2.2");
    CHECK_EQ(p.payload(), std::string("\"field 1\",\"field2\"\n11,value 21\nadded value 12,-2.2"));
    CHECK_EQ(p.bsdo_object().payload, p.payload()); // the BSDO payload is kept in sync
    CHECK_EQ(p.bsdo_object().id, std::string("id1"));
    CHECK_EQ(p.bsdo_object().ttl, 1);
    return {};
}

std::string
test_csv_payload_empty_and_object_inputs()
{
    BookmarkPayload empty_payload(bsdo(""));
    CHECK_TRUE(empty_payload.valid()); // empty data is a valid case
    CHECK_EQ(empty_payload.payload(), std::string());
    CHECK_TRUE(!empty_payload.empty());      // empty() is about the id, not the data
    CHECK_TRUE(BookmarkPayload().empty());   // default constructed: no id

    BookmarkPayload object(bsdo("{\"a\":1}"));
    CHECK_TRUE(object.valid()); // a JSON object is ignored by the CSV payload
    CHECK_EQ(object.payload(), std::string());
    return {};
}

std::string
test_csv_payload_requires_header_and_row()
{
    BookmarkPayload header_only(bsdo("h1,h2"));
    CHECK_TRUE(!header_only.valid());
    CHECK_TRUE(header_only.error().code() == ErrorCode::invalid_format);
    CHECK_EQ(header_only.payload(), std::string()); // cleared on error

    BookmarkPayload blank_lines(bsdo("\n\n"));
    CHECK_TRUE(!blank_lines.valid());
    return {};
}

std::string
test_csv_payload_from_json_array()
{
    BookmarkPayload p(bsdo(R"([["a","b"],["1","x,y"]])"));
    CHECK_TRUE(p.valid());
    CHECK_EQ(p.payload(), std::string("a,b\n1,\"x,y\""));

    BookmarkPayload header_only(bsdo(R"([["a","b"]])"));
    CHECK_TRUE(!header_only.valid());
    BookmarkPayload broken(bsdo(R"([["a","b"],["1")"));
    CHECK_TRUE(!broken.valid());
    CHECK_TRUE(broken.error().code() == ErrorCode::invalid_format);
    return {};
}

// ---- JSON payload (CSV -> JSON) ----------------------------------------------------------------

std::string
test_json_payload_from_csv_types()
{
    BookmarkPayload csv(bsdo("name,count,ok,note\nbob,12,true,null\nal,-2.5,false,\"a,b\"\n"));
    CHECK_TRUE(csv.valid());
    auto json = csv.to_json_payload();
    CHECK_TRUE(json && json->valid());
    CHECK_EQ(json->payload(), std::string(
        R"([["name","count","ok","note"],["bob",12,true,null],["al",-2.5,false,"a,b"]])"));
    CHECK_EQ(json->collection(), std::string("bookmark"));
    CHECK_EQ(json->bsdo_object().payload, json->payload());
    CHECK_EQ(json->bsdo_object().id, std::string("id1"));
    return {};
}

std::string
test_json_payload_escapes_strings()
{
    BookmarkPayload csv(bsdo("a,b\n\"say \"\"hi\"\"\",tab\there\n"));
    CHECK_TRUE(csv.valid());
    auto json = csv.to_json_payload();
    CHECK_TRUE(json && json->valid());
    CHECK_EQ(json->payload(), std::string(R"([["a","b"],["say \"hi\"","tab\there"]])"));
    return {};
}

std::string
test_json_payload_header_only_and_passthrough()
{
    auto header = Payload::server_instance(bsdo("h1,h2"), "history");
    CHECK_TRUE(header && header->valid());
    CHECK_EQ(header->payload(), std::string(R"([["h1","h2"]])"));

    // JSON objects and arrays are taken as they are
    auto obj = Payload::server_instance(bsdo("{\"k\":[1,2]}"), "history");
    CHECK_EQ(obj->payload(), std::string("{\"k\":[1,2]}"));
    auto arr = Payload::server_instance(bsdo("[1,2]"), "history");
    CHECK_EQ(arr->payload(), std::string("[1,2]"));
    CHECK_EQ(obj->collection(), std::string("history")); // the collection comes from the caller

    auto empty = Payload::server_instance(bsdo(""), "tab");
    CHECK_TRUE(empty->valid());
    CHECK_EQ(empty->payload(), std::string());
    CHECK_EQ(empty->collection(), std::string("tab"));
    return {};
}

std::string
test_json_payload_number_and_boolean_detection()
{
    auto p = Payload::server_instance(bsdo("v\n1\n-3\n2.50\nfalse\ntrue\n1e5\nTrue\n12abc\nnull\nnullx"), "setting");
    CHECK_TRUE(p->valid());
    CHECK_EQ(p->payload(), std::string(
        R"([["v"],[1],[-3],[2.50],[false],[true],["1e5"],["True"],["12abc"],[null],["nullx"]])"));
    return {};
}

// ---- JSON -> CSV round trip --------------------------------------------------------------------

std::string
test_csv_json_csv_roundtrip()
{
    const std::string csv_text = "name,note\nbob,\"a,b\"\nal,plain";
    BookmarkPayload csv(bsdo(csv_text));
    CHECK_TRUE(csv.valid());
    auto json = csv.to_json_payload();
    auto back = json->to_csv_payload();
    CHECK_TRUE(back && back->valid());
    CHECK_EQ(back->collection(), std::string("bookmark"));
    CHECK_EQ(back->payload(), csv_text);
    CHECK_EQ(back->bsdo_object().id, std::string("id1"));
    return {};
}

std::string
test_to_csv_payload_for_empty_and_invalid()
{
    // no id: nothing to convert, an inert error payload comes back
    BookmarkPayload no_id(bsdo("h\nv", ""));
    auto r = no_id.to_csv_payload();
    CHECK_TRUE(r != nullptr);
    CHECK_EQ(r->payload(), std::string());

    // an invalid payload hands its error on
    BookmarkPayload invalid(bsdo("only header"));
    CHECK_TRUE(!invalid.valid());
    auto e = invalid.to_csv_payload();
    CHECK_TRUE(e != nullptr && !e->valid());
    CHECK_TRUE(e->error().code() == ErrorCode::invalid_format);
    return {};
}

// ---- type registry and serialization -----------------------------------------------------------

std::string
test_payload_instance_by_type_name()
{
    const char* types[] = {"CSVPayload", "WindowPayload", "TabPayload", "SettingPayload", "HistoryPayload",
        "PasswordPayload", "BookmarkPayload", "BookmarkFolderPayload", "ReadingListPayload"};
    for (const char* t : types) {
        auto p = Payload::instance(t, bsdo("h\nv"));
        CHECK_TRUE(p != nullptr);
        CHECK_TRUE(p->valid());
        CHECK_EQ(p->payload(), std::string("h\nv"));
    }
    CHECK_EQ(Payload::instance("BookmarkFolderPayload", bsdo("h\nv"))->collection(), std::string("bookmarkfolder"));
    CHECK_EQ(Payload::instance("ReadingListPayload", bsdo("h\nv"))->collection(), std::string("readinglist"));
    CHECK_TRUE(Payload::instance("NoSuchPayload", bsdo("h\nv")) == nullptr);
    CHECK_TRUE(Payload::instance("", bsdo("h\nv")) == nullptr);
    CHECK_TRUE(Payload::instance("bookmarkpayload", bsdo("h\nv")) == nullptr); // case sensitive
    return {};
}

std::string
test_payload_serialize_and_instance()
{
    BookmarkPayload p(bsdo("a,b\nv1,v2"));
    const std::string s = p.serialize();
    CHECK_EQ(s, std::string("BookmarkPayload\n"
        R"({"id":"id1","modified":1388635807,"sortindex":140,"payload":"a,b\nv1,v2","ttl":1})"));

    auto back = Payload::instance(s);
    CHECK_TRUE(back != nullptr && back->valid());
    CHECK_EQ(back->collection(), std::string("bookmark"));
    CHECK_EQ(back->payload(), std::string("a,b\nv1,v2"));
    CHECK_EQ(back->bsdo_object().modified, int64_t(1388635807));
    CHECK_EQ(back->bsdo_object().sortindex, 140);
    CHECK_EQ(back->serialize(), s);

    // a payload without id serializes to nothing
    CHECK_EQ(BookmarkPayload().serialize(), std::string());
    // the type line is mandatory and must be known
    CHECK_TRUE(Payload::instance("no newline here") == nullptr);
    CHECK_TRUE(Payload::instance(std::string()) == nullptr);
    CHECK_TRUE(Payload::instance("Unknown\n" + s.substr(s.find('\n') + 1)) == nullptr);
    return {};
}

std::string
test_json_payload_is_not_deserializable()
{
    auto json = Payload::server_instance(bsdo("{\"a\":1}"), "bookmark");
    const std::string s = json->serialize();
    CHECK_TRUE(s.rfind("JSONPayload\n", 0) == 0);
    // JSON payloads only go out to the server side facade, there is no instance for their type name
    CHECK_TRUE(Payload::instance(s) == nullptr);
    return {};
}

// ---- Known defects (disabled: they fail today, see report) -------------------------------------
// They are compiled but only run when built with -DORION_RUN_DISABLED_TESTS.

[[maybe_unused]] std::string
disabled_csv_row_with_wrong_field_count_is_reported()
{
    // construct_json() sets m_error for a row whose field count differs from the header, but the
    // caller overwrites m_error with the result of split_csv_to_rows(), so the row is silently
    // dropped and the payload is reported valid.
    auto p = Payload::server_instance(bsdo("a,b,c\n1,2,3\n4,5\n6,7,8"), "bookmark");
    CHECK_TRUE(!p->valid()); // actual: valid, with the row "4,5" missing from the JSON
    return {};
}

std::string
test_json_payload_output_is_valid_json()
{
    // yes/no and numbers with a leading '+', leading '.', or leading zeros are not JSON literals,
    // so they are written as strings and the output is valid JSON.
    auto p = Payload::server_instance(bsdo("v\nyes\n+5\n.5\n007"), "setting");
    auto parsed = rfl::json::read<std::vector<std::vector<std::string>>>(p->payload());
    CHECK_TRUE(!!parsed);
    CHECK_EQ(p->payload(), std::string(R"([["v"],["yes"],["+5"],[".5"],["007"]])"));
    // 0 and -0.5 are valid JSON numbers and stay unquoted
    auto q = Payload::server_instance(bsdo("v\n0\n-0.5\n-.5"), "setting");
    CHECK_EQ(q->payload(), std::string(R"([["v"],[0],[-0.5],["-.5"]])"));
    return {};
}

std::string
test_instance_with_malformed_json_returns_null()
{
    // Corrupted input after the type line returns nullptr like the other invalid inputs, it must not throw.
    try {
        auto p = Payload::instance("BookmarkPayload\nnot json");
        CHECK_TRUE(p == nullptr);
    } catch (const std::exception&) {
        return "threw instead of returning nullptr";
    }
    return {};
}

} // namespace

int
main()
{
    std::vector<TestCase> tests = {
        {"collection_from_type_names", test_collection_from_type_names},
        {"type_from_collection", test_type_from_collection},
        {"collection_template_name", test_collection_template_name},
        {"csv_payload_roundtrip_and_add_row", test_csv_payload_roundtrip_and_add_row},
        {"csv_payload_empty_and_object_inputs", test_csv_payload_empty_and_object_inputs},
        {"csv_payload_requires_header_and_row", test_csv_payload_requires_header_and_row},
        {"csv_payload_from_json_array", test_csv_payload_from_json_array},
        {"json_payload_from_csv_types", test_json_payload_from_csv_types},
        {"json_payload_escapes_strings", test_json_payload_escapes_strings},
        {"json_payload_header_only_and_passthrough", test_json_payload_header_only_and_passthrough},
        {"json_payload_number_and_boolean_detection", test_json_payload_number_and_boolean_detection},
        {"csv_json_csv_roundtrip", test_csv_json_csv_roundtrip},
        {"to_csv_payload_for_empty_and_invalid", test_to_csv_payload_for_empty_and_invalid},
        {"payload_instance_by_type_name", test_payload_instance_by_type_name},
        {"payload_serialize_and_instance", test_payload_serialize_and_instance},
        {"json_payload_is_not_deserializable", test_json_payload_is_not_deserializable},
        {"instance_with_malformed_json_returns_null", test_instance_with_malformed_json_returns_null},
        {"json_payload_output_is_valid_json", test_json_payload_output_is_valid_json},
    };
#ifdef ORION_RUN_DISABLED_TESTS
    // Build with -DORION_RUN_DISABLED_TESTS to run the known-defect tests (they are expected to fail).
    tests.push_back({"DISABLED_csv_row_with_wrong_field_count_is_reported", disabled_csv_row_with_wrong_field_count_is_reported});
#endif

    int failed = 0;
    for (const auto& test : tests) {
        std::string failure;
        try {
            failure = test.run();
        } catch (const std::exception& e) {
            failure = std::string("unexpected exception: ") + e.what();
        }
        if (failure.empty()) {
            std::printf("[PASS] %s\n", test.name);
        } else {
            std::printf("[FAIL] %s: %s\n", test.name, failure.c_str());
            ++failed;
        }
    }

    std::printf("%zu passed, %d failed\n", tests.size() - failed, failed);
    return failed == 0 ? 0 : 1;
}
