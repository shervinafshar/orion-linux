// Unit tests for core/profiles_db. Runs the existing debug self-tests
// (core/profiles_db/test.cpp) against a freshly migrated temp-file database
// and adds checks for the migration list and for ProfilesDb::open/migrate.
// Registered with CTest as orion_core_profiles_db_tests; no window, WebKit or network.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include <core/db/db.h>
#include <core/password_storage.h>
#include <core/profiles_db/migrations.h>
#include <core/profiles_db/profiles_db.h>
#include <core/profiles_db/test.h>

namespace orion {
// Defined (non-static) in core/profiles_db/test.cpp but not declared in test.h.
Error test_profiles_db_internal(std::shared_ptr<ProfilesDb> db);
Error test_null_values(std::shared_ptr<ProfilesDb> db);
} // namespace orion

namespace {

using namespace orion;

struct TestCase {
    const char* name;
    std::function<std::string()> run;
};

#define CHECK(cond) \
    do { if (!(cond)) return std::string(__FILE__ ":") + std::to_string(__LINE__) + ": CHECK failed: " #cond; } while (0)
#define CHECK_OK(err_expr) \
    do { Error e_ = (err_expr); if (e_) return std::string(__FILE__ ":") + std::to_string(__LINE__) + ": " #err_expr " failed: " + e_.to_string(); } while (0)

struct TempDir {
    std::filesystem::path path;
    TempDir()
    {
        std::string tmpl = (std::filesystem::temp_directory_path() / "orion_profiles_db_test_XXXXXX").string();
        if (!mkdtemp(tmpl.data())) {
            std::fprintf(stderr, "mkdtemp failed\n");
            std::exit(2);
        }
        path = tmpl;
    }
    ~TempDir()
    {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

// In-memory stand-in for the keyring-backed password storage.
class FakePasswordStorage : public PasswordStorage {
public:
    Error upsert_password_items(const char*, const std::vector<PasswordItemDto>& items) override
    {
        m_items = items;
        SUCCEED();
    }
    Error get_password_items(const char*, std::vector<PasswordItemDto>* out_items) override
    {
        *out_items = m_items;
        SUCCEED();
    }

private:
    std::vector<PasswordItemDto> m_items;
};

FakePasswordStorage g_passwords;

std::shared_ptr<ProfilesDb>
open_migrated(const TempDir& dir, Error* err)
{
    auto db = ProfilesDb::create("orion-test", &g_passwords);
    *err = db->open((dir.path / "sub" / "profiles.db").string()); // also covers parent dir creation
    if (*err) {
        return nullptr;
    }
    *err = db->migrate();
    if (*err) {
        return nullptr;
    }
    return db;
}

std::string
test_migration_list_is_well_formed()
{
    auto migrations = profiles_db_migrations();
    CHECK(!migrations.empty());
    std::set<std::string> ids;
    for (const auto& m : migrations) {
        CHECK(!m.id.empty());
        CHECK(ids.insert(m.id).second);       // ids are unique
        CHECK(!m.up.value.empty());
    }
    return {};
}

std::string
test_open_creates_parent_directories_and_migrate_is_idempotent()
{
    TempDir dir;
    Error err;
    auto db = open_migrated(dir, &err);
    CHECK_OK(err);
    CHECK(db != nullptr);
    CHECK(std::filesystem::exists(dir.path / "sub" / "profiles.db"));

    int64_t applied = 0;
    CHECK_OK(db->db()->query_integer("SELECT COUNT(*) FROM migrations;", {}, &applied));
    CHECK(applied == static_cast<int64_t>(profiles_db_migrations().size()));

    CHECK_OK(db->migrate()); // second run applies nothing and keeps counters
    int64_t again = 0;
    CHECK_OK(db->db()->query_integer("SELECT COUNT(*) FROM migrations;", {}, &again));
    CHECK(again == applied);
    return {};
}

// profiles.db runs with synchronous = NORMAL, also after the migrations ran (they set NORMAL
// themselves and restore the owner's mode).
std::string
test_profiles_db_uses_synchronous_normal_after_migrate()
{
    TempDir dir;
    Error err;
    auto db = open_migrated(dir, &err);
    CHECK_OK(err);
    int64_t sync = -1;
    CHECK_OK(db->db()->query_integer("PRAGMA synchronous;", {}, &sync));
    CHECK(sync == 1); // NORMAL
    CHECK(db->db()->synchronous() == Db::Synchronous::normal);
    return {};
}

std::string
test_reopen_existing_database()
{
    TempDir dir;
    Error err;
    {
        auto db = open_migrated(dir, &err);
        CHECK_OK(err);
        CHECK_OK(db->db()->exec("CREATE TABLE reopen_probe (v TEXT); INSERT INTO reopen_probe VALUES ('x');"));
        CHECK_OK(db->db()->close());
    }
    auto again = ProfilesDb::create("orion-test", &g_passwords);
    CHECK_OK(again->open((dir.path / "sub" / "profiles.db").string()));
    CHECK_OK(again->migrate());
    std::string v;
    CHECK_OK(again->db()->query_text("SELECT v FROM reopen_probe;", {}, &v));
    CHECK(v == "x");
    return {};
}

std::string
test_window_and_tab_id_allocation_starts_at_one_and_increments()
{
    TempDir dir;
    Error err;
    auto db = open_migrated(dir, &err);
    CHECK_OK(err);
    auto w1 = db->allocate_window_id();
    auto w2 = db->allocate_window_id();
    CHECK(w2.value == w1.value + 1);
    auto t1 = db->allocate_tab_id();
    auto t2 = db->allocate_tab_id();
    CHECK(t2.value == t1.value + 1);
    CHECK(w1.value == 1 && t1.value == 1); // empty database: counters start from MAX(id)=0
    return {};
}

std::string
test_fix_old_migrations_renames_known_ids()
{
    auto profiles = ProfilesDb::create("orion-test", &g_passwords);
    auto raw = Db::create();
    CHECK_OK(raw->open(":memory:"));

    // No migrations table yet: nothing to do and no table is created.
    CHECK_OK(profiles->fix_old_migrations(raw));
    bool exists = true;
    CHECK_OK(raw->table_exists("migrations", &exists));
    CHECK(!exists);

    CHECK_OK(raw->exec("CREATE TABLE migrations (id TEXT PRIMARY KEY, up TEXT, down TEXT) WITHOUT ROWID;"));
    CHECK_OK(raw->exec(
        "INSERT INTO migrations (id, up, down) VALUES "
        "('0005.cc844aa7-3e18-4447-be31-791587873bc6', 'u', 'd'),"
        "('0066.d7f8a9b0-1c2d-3e4f-5a6b-7c8d9e0f1a2b', 'u', 'd'),"
        "('0001.unrelated', 'u', 'd');"));
    CHECK_OK(profiles->fix_old_migrations(raw));

    std::vector<DbRow> rows;
    CHECK_OK(raw->query_rows("SELECT id FROM migrations ORDER BY id;", &rows));
    CHECK(rows.size() == 3);
    CHECK(rows[0][0].text() == "0001.unrelated");
    CHECK(rows[1][0].text() == "0005.6af1a126-a3b2-44bb-8f2c-e2122efabb54");
    CHECK(rows[2][0].text() == "0070.d7f8a9b0-1c2d-3e4f-5a6b-7c8d9e0f1a2b");

    CHECK_OK(profiles->fix_old_migrations(raw)); // running it again changes nothing
    int64_t n = 0;
    CHECK_OK(raw->query_integer("SELECT COUNT(*) FROM migrations;", {}, &n));
    CHECK(n == 3);
    return {};
}

// Existing self-tests, run for real with a pass/fail result instead of only being logged.

std::string
test_existing_selftest_db_helpers()
{
    TempDir dir;
    Error err;
    auto db = open_migrated(dir, &err);
    CHECK_OK(err);
    CHECK_OK(test_db(db->db()));
    return {};
}

std::string
test_existing_selftest_profiles_db()
{
    TempDir dir;
    Error err;
    auto db = open_migrated(dir, &err);
    CHECK_OK(err);
    CHECK_OK(test_profiles_db_internal(db));
    return {};
}

std::string
test_existing_selftest_null_values()
{
    TempDir dir;
    Error err;
    auto db = open_migrated(dir, &err);
    CHECK_OK(err);
    CHECK_OK(test_null_values(db));
    return {};
}

} // namespace

int
main()
{
    const std::vector<TestCase> tests = {
        {"migration_list_is_well_formed", test_migration_list_is_well_formed},
        {"open_creates_parent_directories_and_migrate_is_idempotent", test_open_creates_parent_directories_and_migrate_is_idempotent},
        {"profiles_db_uses_synchronous_normal_after_migrate", test_profiles_db_uses_synchronous_normal_after_migrate},
        {"reopen_existing_database", test_reopen_existing_database},
        {"window_and_tab_id_allocation_is_monotonic", test_window_and_tab_id_allocation_starts_at_one_and_increments},
        {"fix_old_migrations_renames_known_ids", test_fix_old_migrations_renames_known_ids},
        {"existing_selftest_db_helpers", test_existing_selftest_db_helpers},
        {"existing_selftest_profiles_db", test_existing_selftest_profiles_db},
        {"existing_selftest_null_values", test_existing_selftest_null_values},
    };

    int failed = 0;
    for (const auto& test : tests) {
        const std::string failure = test.run();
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
