// Unit tests for core/db (Db, DbStmt, DbTx, DbVariant, DbMigrator).
// Registered with CTest as orion_core_db_tests. Uses in-memory databases and
// one temp directory; no window, WebKit or network.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <limits>
#include <optional>
#include <vector>
#include <string>
#include <vector>

#include <core/db/db.h>
#include <core/db/db_migration.h>
#include <core/db/db_stmt.h>
#include <core/db/db_tx.h>
#include <core/db/db_variant.h>

namespace {

using namespace orion;

struct TestCase {
    const char* name;
    std::function<std::string()> run; // empty on success, failure message otherwise
};

// Test bodies return the first failed check as a message.
#define CHECK(cond) \
    do { if (!(cond)) return std::string(__FILE__ ":") + std::to_string(__LINE__) + ": CHECK failed: " #cond; } while (0)
#define CHECK_OK(err_expr) \
    do { Error e_ = (err_expr); if (e_) return std::string(__FILE__ ":") + std::to_string(__LINE__) + ": " #err_expr " failed: " + e_.message(); } while (0)
#define CHECK_CODE(err_expr, expected_code) \
    do { Error e_ = (err_expr); if (e_.code() != (expected_code)) return std::string(__FILE__ ":") + std::to_string(__LINE__) + ": " #err_expr " returned code " + e_.code_name() + ", expected " #expected_code; } while (0)

std::shared_ptr<Db>
open_memory_db()
{
    auto db = Db::create();
    if (Error err = db->open(":memory:")) {
        std::fprintf(stderr, "open(:memory:) failed: %s\n", err.message().c_str());
        std::exit(2);
    }
    return db;
}

// A temp directory removed on destruction.
struct TempDir {
    std::filesystem::path path;
    TempDir()
    {
        std::string tmpl = (std::filesystem::temp_directory_path() / "orion_db_test_XXXXXX").string();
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

//------------------------------------------------------------------------------
// DbVariant
//------------------------------------------------------------------------------

std::string
test_variant_types_and_values()
{
    CHECK(DbVariant().type() == DbVariant::Type::null);
    CHECK(DbVariant(nullptr).is_null());
    CHECK(DbVariant(int64_t(-7)).type() == DbVariant::Type::integer);
    CHECK(DbVariant(int64_t(-7)).integer() == -7);
    CHECK(DbVariant(2.5).type() == DbVariant::Type::real);
    CHECK(DbVariant(2.5).real() == 2.5);
    CHECK(DbVariant("abc").type() == DbVariant::Type::text);
    CHECK(DbVariant(std::string("abc")).text() == "abc");
    std::vector<uint8_t> bytes = {0, 1, 255};
    CHECK(DbVariant(bytes).type() == DbVariant::Type::blob);
    CHECK(DbVariant(bytes).blob() == bytes);
    // bool must map to integer 0/1, not to a pointer or real
    CHECK(DbVariant(true).type() == DbVariant::Type::integer);
    CHECK(DbVariant(true).integer() == 1);
    CHECK(DbVariant(false).integer() == 0);
    return {};
}

std::string
test_variant_to_string()
{
    CHECK(DbVariant().to_string() == "NULL");
    CHECK(DbVariant(int64_t(42)).to_string() == "42");
    CHECK(DbVariant("hi").to_string() == "\"hi\"");
    CHECK(DbVariant(std::vector<uint8_t>{1, 2, 3}).to_string() == "BLOB(3)");
    CHECK(DbVariant(0.5).to_string() == std::to_string(0.5));
    CHECK(to_string(std::vector<DbVariant>{}) == "[]");
    CHECK(to_string(std::vector<DbVariant>{int64_t(1), "a", nullptr}) == "[1, \"a\", NULL]");
    return {};
}

std::string
test_variant_copy_and_move()
{
    DbVariant text("hello world, long enough to avoid small-string optimisation");
    DbVariant copy(text);
    CHECK(copy.text() == text.text());
    DbVariant assigned;
    assigned = text;
    CHECK(assigned.text() == text.text());
    DbVariant moved(std::move(text));
    CHECK(moved.type() == DbVariant::Type::text);
    CHECK(moved.text().rfind("hello world", 0) == 0);
    CHECK(text.is_null()); // moved-from variant is reset to null

    DbVariant blob(std::vector<uint8_t>{9, 8, 7});
    DbVariant blob_copy = blob;
    CHECK(blob_copy.blob().size() == 3);
    DbVariant target("x");
    target = std::move(blob);
    CHECK(target.type() == DbVariant::Type::blob);
    CHECK(blob.is_null());

    // self assignment must be a no-op
    DbVariant self("self");
    DbVariant& ref = self;
    self = ref;
    CHECK(self.text() == "self");

    // assigning across types replaces the old value
    DbVariant v(int64_t(1));
    v = DbVariant("now text");
    CHECK(v.type() == DbVariant::Type::text);
    v = DbVariant(3.0);
    CHECK(v.real() == 3.0);
    return {};
}

std::string
test_variant_wrong_type_access_returns_default()
{
    // Accessing the wrong type logs an error and returns a neutral value instead of reading the union.
    DbVariant text("abc");
    CHECK(text.integer() == 0);
    CHECK(text.real() == 0.0);
    CHECK(text.blob().empty());
    DbVariant num(int64_t(5));
    CHECK(num.text().empty());
    CHECK(num.null() == nullptr);
    CHECK(!DbVariant().integer_optional().has_value());
    CHECK(DbVariant(int64_t(5)).integer_optional().value() == 5);
    return {};
}

//------------------------------------------------------------------------------
// Db: open/close, exec, query helpers
//------------------------------------------------------------------------------

std::string
test_db_open_close()
{
    auto db = Db::create();
    CHECK(!db->is_open());
    CHECK_OK(db->open(":memory:"));
    CHECK(db->is_open());
    CHECK(db->path() == ":memory:");
    CHECK_OK(db->close());
    CHECK(!db->is_open());
    CHECK_OK(db->close()); // closing twice is harmless
    return {};
}

std::string
test_db_operations_on_closed_db_fail_cleanly()
{
    auto db = Db::create();
    CHECK_CODE(db->exec("SELECT 1;"), ErrorCode::invalid_state);
    DbStmt stmt;
    CHECK_CODE(db->query("SELECT 1;", &stmt), ErrorCode::invalid_state);
    DbRow row;
    CHECK_CODE(db->query_row("SELECT 1;", &row), ErrorCode::invalid_state);
    std::vector<DbRow> rows;
    CHECK_CODE(db->query_rows("SELECT 1;", &rows), ErrorCode::invalid_state);
    int64_t i = 0;
    CHECK_CODE(db->query_integer("SELECT 1;", {}, &i), ErrorCode::invalid_state);
    bool exists = false;
    CHECK_CODE(db->table_exists("t", &exists), ErrorCode::invalid_state);
    DbTx tx;
    CHECK_CODE(db->begin(&tx), ErrorCode::invalid_state);
    return {};
}

// in_transaction() on a never-opened Db or a never-begun DbTx used to pass a null handle to sqlite.
std::string
test_in_transaction_without_handle_is_false()
{
    auto db = Db::create();
    CHECK(!db->in_transaction());
    DbTx tx;
    CHECK(!tx.in_transaction());
    CHECK_CODE(db->try_begin(&tx), ErrorCode::invalid_state);
    return {};
}

std::string
test_db_open_failure()
{
    TempDir dir;
    auto db = Db::create();
    // Missing parent directory and no CREATE flag semantics: the directory does not exist.
    Error err = db->open((dir.path / "no_such_dir" / "x.db").string());
    CHECK_CODE(err, ErrorCode::open);
    // Read-only open of a missing file fails too.
    auto db2 = Db::create();
    CHECK_CODE(db2->open((dir.path / "missing.db").string(), SQLITE_OPEN_READONLY), ErrorCode::open);
    return {};
}

std::string
test_db_open_sets_pragmas()
{
    auto db = open_memory_db();
    int64_t fk = 0;
    CHECK_OK(db->query_integer("PRAGMA foreign_keys;", {}, &fk));
    CHECK(fk == 1);

    TempDir dir;
    auto file_db = Db::create();
    CHECK_OK(file_db->open((dir.path / "wal.db").string()));
    std::string mode;
    CHECK_OK(file_db->query_text("PRAGMA journal_mode;", {}, &mode));
    CHECK(mode == "wal");
    int64_t sync = -1;
    CHECK_OK(file_db->query_integer("PRAGMA synchronous;", {}, &sync));
    CHECK(sync == 2); // FULL
    return {};
}

std::string
test_db_data_persists_across_reopen()
{
    TempDir dir;
    auto path = (dir.path / "persist.db").string();
    {
        auto db = Db::create();
        CHECK_OK(db->open(path));
        CHECK_OK(db->exec("CREATE TABLE t (id INTEGER PRIMARY KEY, v TEXT); INSERT INTO t (v) VALUES ('kept');"));
        CHECK_OK(db->close());
    }
    auto db = Db::create();
    CHECK_OK(db->open(path));
    std::string v;
    CHECK_OK(db->query_text("SELECT v FROM t;", {}, &v));
    CHECK(v == "kept");
    return {};
}

std::string
test_db_exec_multiple_statements_and_rows_affected()
{
    auto db = open_memory_db();
    int64_t affected = -1;
    CHECK_OK(db->exec(
        "CREATE TABLE t (id INTEGER PRIMARY KEY, v INTEGER);"
        "INSERT INTO t (v) VALUES (1);"
        "INSERT INTO t (v) VALUES (2);"
        "INSERT INTO t (v) VALUES (3);"
        "UPDATE t SET v = v + 10 WHERE v >= 2;",
        {}, &affected));
    // 1+1+1 inserts and 2 updated rows; CREATE contributes whatever sqlite3_changes64 still holds (0 for a fresh connection).
    CHECK(affected == 5);
    int64_t sum = 0;
    CHECK_OK(db->query_integer("SELECT SUM(v) FROM t;", {}, &sum));
    CHECK(sum == 1 + 12 + 13);
    return {};
}

std::string
test_db_exec_empty_and_whitespace_sql()
{
    auto db = open_memory_db();
    int64_t affected = 99;
    CHECK_OK(db->exec("", {}, &affected));
    CHECK(affected == 0);
    CHECK_OK(db->exec("   \n  ;  ;"));
    return {};
}

std::string
test_db_exec_with_args_and_result_code()
{
    auto db = open_memory_db();
    CHECK_OK(db->exec("CREATE TABLE t (id INTEGER PRIMARY KEY, a TEXT NOT NULL, b REAL, c BLOB);"));
    int rc = -1;
    CHECK_OK(db->exec("INSERT INTO t (a, b, c) VALUES (?, ?, ?);",
        {"text", 1.25, std::vector<uint8_t>{1, 2, 3}}, nullptr, &rc));
    CHECK(rc == SQLITE_DONE);
    DbRow row;
    CHECK_OK(db->query_row("SELECT a, b, c FROM t;", &row));
    CHECK(row.size() == 3);
    CHECK(row[0].text() == "text");
    CHECK(row[1].real() == 1.25);
    CHECK((row[2].blob() == std::vector<uint8_t>{1, 2, 3}));
    return {};
}

std::string
test_db_sql_errors_report_codes()
{
    auto db = open_memory_db();
    int rc = 0;
    CHECK_CODE(db->exec("THIS IS NOT SQL;", {}, nullptr, &rc), ErrorCode::db_prepare_statement);
    CHECK(rc == SQLITE_ERROR);
    CHECK_CODE(db->exec("SELECT * FROM missing_table;"), ErrorCode::db_prepare_statement);

    CHECK_OK(db->exec("CREATE TABLE t (id INTEGER PRIMARY KEY, a TEXT NOT NULL UNIQUE);"));
    CHECK_OK(db->exec("INSERT INTO t (a) VALUES ('x');"));
    // Constraint violations surface at step time, not prepare time.
    CHECK_CODE(db->exec("INSERT INTO t (a) VALUES ('x');", {}, nullptr, &rc), ErrorCode::db_step);
    CHECK(rc == SQLITE_CONSTRAINT);
    CHECK_CODE(db->exec("INSERT INTO t (a) VALUES (NULL);", {}, nullptr, &rc), ErrorCode::db_step);
    CHECK(rc == SQLITE_CONSTRAINT);
    // Error in the second statement of a script stops it and reports the error; first statement stays applied.
    CHECK_CODE(db->exec("INSERT INTO t (a) VALUES ('y'); INSERT INTO t (a) VALUES ('x');"), ErrorCode::db_step);
    int64_t n = 0;
    CHECK_OK(db->query_integer("SELECT COUNT(*) FROM t;", {}, &n));
    CHECK(n == 2);
    return {};
}

std::string
test_db_foreign_keys_enforced()
{
    auto db = open_memory_db();
    CHECK_OK(db->exec(
        "CREATE TABLE parent (id INTEGER PRIMARY KEY);"
        "CREATE TABLE child (id INTEGER PRIMARY KEY, pid INTEGER NOT NULL REFERENCES parent(id) ON DELETE CASCADE);"
        "INSERT INTO parent (id) VALUES (1);"));
    int rc = 0;
    CHECK_CODE(db->exec("INSERT INTO child (pid) VALUES (99);", {}, nullptr, &rc), ErrorCode::db_step);
    CHECK(rc == SQLITE_CONSTRAINT);
    CHECK_OK(db->exec("INSERT INTO child (pid) VALUES (1);"));
    CHECK_OK(db->exec("DELETE FROM parent WHERE id = 1;"));
    int64_t n = -1;
    CHECK_OK(db->query_integer("SELECT COUNT(*) FROM child;", {}, &n));
    CHECK(n == 0); // cascade ran, which only happens with PRAGMA foreign_keys = ON
    return {};
}

std::string
test_db_bind_edge_cases()
{
    auto db = open_memory_db();
    CHECK_OK(db->exec("CREATE TABLE t (id INTEGER PRIMARY KEY, i INTEGER, r REAL, s TEXT, b BLOB);"));
    const int64_t big = std::numeric_limits<int64_t>::max();
    const int64_t small = std::numeric_limits<int64_t>::min();
    CHECK_OK(db->exec("INSERT INTO t (i, r, s, b) VALUES (?, ?, ?, ?);", {big, -0.0, "", std::vector<uint8_t>{}}));
    CHECK_OK(db->exec("INSERT INTO t (i, r, s, b) VALUES (?, ?, ?, ?);", {small, 1e300, "O'Brien; DROP TABLE t;--", nullptr}));

    std::vector<DbRow> rows;
    CHECK_OK(db->query_rows("SELECT i, r, s, b FROM t ORDER BY id;", &rows));
    CHECK(rows.size() == 2);
    CHECK(rows[0][0].integer() == big);
    CHECK(rows[0][2].type() == DbVariant::Type::text);
    CHECK(rows[0][2].text().empty());
    // An empty (zero-length) blob is stored as a blob, not NULL.
    CHECK(rows[0][3].type() == DbVariant::Type::blob);
    CHECK(rows[0][3].blob().empty());
    CHECK(rows[1][0].integer() == small);
    CHECK(rows[1][1].real() == 1e300);
    CHECK(rows[1][2].text() == "O'Brien; DROP TABLE t;--"); // bound, not interpolated
    CHECK(rows[1][3].is_null());
    bool exists = false;
    CHECK_OK(db->table_exists("t", &exists));
    CHECK(exists);
    return {};
}

std::string
test_db_bind_count_mismatch()
{
    auto db = open_memory_db();
    int rc = 0;
    // More arguments than parameters: sqlite reports SQLITE_RANGE on bind.
    CHECK_CODE(db->exec("SELECT ?;", {int64_t(1), int64_t(2)}, nullptr, &rc), ErrorCode::db_bind_value);
    CHECK(rc == SQLITE_RANGE);
    // Fewer arguments than parameters: the unbound parameter is NULL.
    DbRow row;
    CHECK_OK(db->query_row("SELECT ?1 IS NULL, ?2 IS NULL;", {int64_t(1)}, &row));
    CHECK(row[0].integer() == 0);
    CHECK(row[1].integer() == 1);
    return {};
}

std::string
test_db_query_row_and_rows()
{
    auto db = open_memory_db();
    CHECK_OK(db->exec("CREATE TABLE t (id INTEGER PRIMARY KEY, v TEXT); INSERT INTO t (v) VALUES ('a'), ('b'), ('c');"));

    DbRow row;
    CHECK_OK(db->query_row("SELECT v FROM t ORDER BY id;", &row));
    CHECK(row.size() == 1 && row[0].text() == "a"); // first row only

    DbRow none;
    CHECK_CODE(db->query_row("SELECT v FROM t WHERE id = ?;", {int64_t(99)}, &none), ErrorCode::db_no_rows);
    CHECK(none.empty());

    std::vector<DbRow> rows;
    CHECK_OK(db->query_rows("SELECT id, v FROM t WHERE id > ? ORDER BY id;", {int64_t(1)}, &rows));
    CHECK(rows.size() == 2);
    CHECK(rows[1][1].text() == "c");

    // query_rows appends to the caller's vector
    CHECK_OK(db->query_rows("SELECT id FROM t;", &rows));
    CHECK(rows.size() == 5);

    std::vector<DbRow> empty;
    CHECK_OK(db->query_rows("SELECT id FROM t WHERE 0;", &empty));
    CHECK(empty.empty());
    return {};
}

std::string
test_db_null_output_pointers()
{
    auto db = open_memory_db();
    CHECK_CODE(db->query_row("SELECT 1;", nullptr), ErrorCode::argument);
    CHECK_CODE(db->query_rows("SELECT 1;", nullptr), ErrorCode::argument);
    CHECK_CODE(db->query_integer("SELECT 1;", {}, nullptr), ErrorCode::argument);
    CHECK_CODE(db->query_real("SELECT 1.0;", {}, nullptr), ErrorCode::argument);
    std::optional<double> *null_opt = nullptr;
    CHECK_CODE(db->query_real_or_null("SELECT 1.0;", {}, null_opt), ErrorCode::argument);
    CHECK_CODE(db->query_bool("SELECT 1;", {}, nullptr), ErrorCode::argument);
    CHECK_CODE(db->query_text("SELECT 'a';", {}, nullptr), ErrorCode::argument);
    CHECK_CODE(db->query("SELECT 1;", nullptr), ErrorCode::argument);
    CHECK_CODE(db->table_exists("t", nullptr), ErrorCode::argument);
    CHECK_CODE(db->begin(nullptr), ErrorCode::argument);
    return {};
}

std::string
test_db_scalar_queries()
{
    auto db = open_memory_db();
    int64_t i = 0;
    CHECK_OK(db->query_integer("SELECT ? + 1;", {int64_t(41)}, &i));
    CHECK(i == 42);
    CHECK_CODE(db->query_integer("SELECT 1 WHERE 0;", {}, &i), ErrorCode::db_no_rows);

    double r = 0;
    CHECK_OK(db->query_real("SELECT 0.25;", {}, &r));
    CHECK(r == 0.25);
    CHECK_CODE(db->query_real("SELECT NULL;", {}, &r), ErrorCode::invalid_type);
    CHECK_CODE(db->query_real("SELECT 1.0 WHERE 0;", {}, &r), ErrorCode::db_no_rows);

    std::optional<double> opt = 1.0;
    CHECK_OK(db->query_real_or_null("SELECT NULL;", {}, &opt));
    CHECK(!opt.has_value());
    CHECK_OK(db->query_real_or_null("SELECT 2.5;", {}, &opt));
    CHECK(opt.value() == 2.5);

    bool b = true;
    CHECK_OK(db->query_bool("SELECT 0;", {}, &b));
    CHECK(!b);
    CHECK_OK(db->query_bool("SELECT 7;", {}, &b));
    CHECK(b); // any non-zero is true
    CHECK_OK(db->query_bool("SELECT NULL;", {}, &b));
    CHECK(!b); // NULL reads as 0
    CHECK_CODE(db->query_bool("SELECT 1 WHERE 0;", {}, &b), ErrorCode::db_no_rows);

    std::string s;
    CHECK_OK(db->query_text("SELECT ?;", {"héllo ✓"}, &s));
    CHECK(s == "héllo ✓");
    CHECK_OK(db->query_text("SELECT NULL;", {}, &s));
    CHECK(s.empty());
    CHECK_CODE(db->query_text("SELECT 'x' WHERE 0;", {}, &s), ErrorCode::db_no_rows);
    return {};
}

std::string
test_db_table_exists()
{
    auto db = open_memory_db();
    bool exists = true;
    CHECK_OK(db->table_exists("nope", &exists));
    CHECK(!exists);
    CHECK_OK(db->exec("CREATE TABLE yes (id INTEGER); CREATE VIEW v AS SELECT * FROM yes;"));
    CHECK_OK(db->table_exists("yes", &exists));
    CHECK(exists);
    CHECK_OK(db->table_exists("v", &exists)); // views are not tables
    CHECK(!exists);
    CHECK_OK(db->table_exists("", &exists));
    CHECK(!exists);
    return {};
}

std::string
test_db_query_tail_sql()
{
    auto db = open_memory_db();
    DbStmt stmt;
    std::string tail;
    CHECK_OK(db->query("SELECT 1; SELECT 2;", &stmt, &tail));
    CHECK(stmt.next());
    CHECK(stmt.integer(0) == 1);
    CHECK(tail.find("SELECT 2") != std::string::npos);

    DbStmt stmt2;
    CHECK_OK(db->query(tail, &stmt2));
    CHECK(stmt2.next());
    CHECK(stmt2.integer(0) == 2);
    return {};
}

//------------------------------------------------------------------------------
// Db static helpers
//------------------------------------------------------------------------------

std::string
test_db_string_helpers()
{
    CHECK(Db::make_placeholders(0) == "");
    CHECK(Db::make_placeholders(1) == "?");
    CHECK(Db::make_placeholders(3) == "?,?,?");

    CHECK(Db::join_strings({}, ",") == "");
    CHECK(Db::join_strings({"a"}, ",") == "a");
    CHECK(Db::join_strings({"a", "b", "c"}, " AND ") == "a AND b AND c");
    CHECK(Db::join_strings({"", ""}, "-") == "-");

    CHECK(Db::join_into_set_clause({}) == "");
    CHECK(Db::join_into_set_clause({"a"}) == "a=?");
    CHECK(Db::join_into_set_clause({"a", "b"}) == "a=?,b=?");
    return {};
}

std::string
test_db_escape_like()
{
    CHECK(Db::escape_like("plain", '\\') == "plain");
    CHECK(Db::escape_like("100%", '\\') == "100\\%");
    CHECK(Db::escape_like("a_b", '\\') == "a\\_b");
    CHECK(Db::escape_like("c:\\x", '\\') == "c:\\\\x"); // the escape char itself is doubled
    CHECK(Db::escape_like("%_!", '!') == "!%!_!!");
    CHECK(Db::escape_like("", '\\') == "");

    // End to end: the escaped pattern matches literally.
    auto db = open_memory_db();
    CHECK_OK(db->exec("CREATE TABLE t (s TEXT); INSERT INTO t VALUES ('50% off'), ('500 off'), ('a_b'), ('axb');"));
    int64_t n = 0;
    CHECK_OK(db->query_integer("SELECT COUNT(*) FROM t WHERE s LIKE ? ESCAPE '\\';",
        {"%" + Db::escape_like("0% o", '\\') + "%"}, &n));
    CHECK(n == 1);
    CHECK_OK(db->query_integer("SELECT COUNT(*) FROM t WHERE s LIKE ? ESCAPE '\\';",
        {Db::escape_like("a_b", '\\')}, &n));
    CHECK(n == 1);
    return {};
}

std::string
test_db_error_names()
{
    CHECK(Db::error_name(SQLITE_OK) == "SQLITE_OK");
    CHECK(Db::error_name(SQLITE_CONSTRAINT) == "SQLITE_CONSTRAINT");
    CHECK(Db::error_name(SQLITE_BUSY) == "SQLITE_BUSY");
    CHECK(Db::error_name(SQLITE_ROW) == "SQLITE_ROW");
    CHECK(Db::error_name(SQLITE_DONE) == "SQLITE_DONE");
    // Extended result codes are not in the table and fall back to a generic name.
    CHECK(Db::error_name(9999) == "SQLiteError::9999");
    CHECK(Db::error_name(-1) == "SQLiteError::-1");
    auto db = open_memory_db();
    CHECK(std::string(db->error_message()) == "not an error");
    return {};
}

// A failed Db::open() must not leave the failed sqlite handle behind (sqlite3_open_v2 returns one
// even on failure): is_open() is false and exec() reports invalid_state.
std::string
test_db_is_not_open_after_failed_open()
{
    TempDir dir;
    auto db = Db::create();
    CHECK_CODE(db->open((dir.path / "no_such_dir" / "x.db").string()), ErrorCode::open);
    CHECK(!db->is_open());
    CHECK_CODE(db->exec("SELECT 1;"), ErrorCode::invalid_state);
    return {};
}

//------------------------------------------------------------------------------
// DbStmt
//------------------------------------------------------------------------------

std::string
test_stmt_columns_and_typed_getters()
{
    auto db = open_memory_db();
    DbStmt stmt;
    CHECK(!stmt); // default constructed statement is empty
    CHECK_OK(db->query("SELECT 7 AS i, 1.5 AS r, 'txt' AS s, x'0102' AS b, NULL AS n;", &stmt));
    CHECK(stmt);
    CHECK(stmt.column_count() == 5);
    CHECK(std::string(stmt.column_name(0)) == "i");
    CHECK(std::string(stmt.column_name(4)) == "n");
    CHECK(stmt.sql().find("SELECT 7") == 0);
    CHECK(stmt.db() == db);
    CHECK(stmt.next());

    CHECK(stmt.integer("i") == 7 && stmt.integer(0) == 7);
    CHECK(stmt.real("r") == 1.5 && stmt.real(1) == 1.5);
    CHECK(stmt.text("s") == "txt" && stmt.text(2) == "txt");
    CHECK((stmt.blob("b") == std::vector<uint8_t>{1, 2}));
    CHECK((stmt.blob(3) == std::vector<uint8_t>{1, 2}));

    CHECK(!stmt.is_null("i"));
    CHECK(stmt.is_null("n") && stmt.is_null(4));
    CHECK(stmt.integer_optional("i").value() == 7);
    CHECK(!stmt.integer_optional("n").has_value());
    CHECK(!stmt.integer_optional(4).has_value());
    CHECK(stmt.real_optional(1).value() == 1.5);
    CHECK(!stmt.real_optional("n").has_value());
    CHECK(stmt.text_optional("s").value() == "txt");
    CHECK(!stmt.text_optional(4).has_value());
    CHECK(stmt.blob_optional("b").value().size() == 2);
    CHECK(!stmt.blob_optional("n").has_value());

    // NULL reads through the plain getters give neutral values.
    CHECK(stmt.integer("n") == 0);
    CHECK(stmt.real("n") == 0.0);
    CHECK(stmt.text("n").empty());
    CHECK(stmt.blob("n").empty());

    CHECK(stmt.variant("i").type() == DbVariant::Type::integer);
    CHECK(stmt.variant("r").type() == DbVariant::Type::real);
    CHECK(stmt.variant("s").type() == DbVariant::Type::text);
    CHECK(stmt.variant("b").type() == DbVariant::Type::blob);
    CHECK(stmt.variant("n").is_null());

    DbRow row;
    CHECK_OK(stmt.row(&row));
    CHECK(row.size() == 5);
    CHECK_CODE(stmt.row(nullptr), ErrorCode::argument);

    CHECK(!stmt.next());
    CHECK_OK(stmt.error());
    return {};
}

std::string
test_stmt_iterates_rows_and_finalize()
{
    auto db = open_memory_db();
    CHECK_OK(db->exec("CREATE TABLE t (n INTEGER); INSERT INTO t VALUES (1), (2), (3);"));
    DbStmt stmt;
    CHECK_OK(db->query("SELECT n FROM t ORDER BY n;", &stmt));
    int64_t total = 0;
    int count = 0;
    while (stmt.next()) {
        total += stmt.integer(0);
        ++count;
    }
    CHECK_OK(stmt.error());
    CHECK(count == 3 && total == 6);
    CHECK_OK(stmt.finalize());
    CHECK(!stmt); // finalized
    CHECK_OK(stmt.finalize()); // idempotent
    return {};
}

std::string
test_stmt_step_error_is_reported_via_error()
{
    auto db = open_memory_db();
    CHECK_OK(db->exec("CREATE TABLE t (a TEXT UNIQUE); INSERT INTO t VALUES ('x');"));
    DbStmt stmt;
    CHECK_OK(db->query("INSERT INTO t VALUES (?);", {"x"}, &stmt));
    int rc = 0;
    std::string message;
    CHECK(!stmt.next(&rc, &message));
    CHECK(rc == SQLITE_CONSTRAINT);
    CHECK(message.find("UNIQUE") != std::string::npos);
    CHECK_CODE(stmt.error(), ErrorCode::db_step);
    return {};
}

std::string
test_stmt_empty_sql_gives_empty_statement()
{
    auto db = open_memory_db();
    DbStmt stmt;
    CHECK_OK(db->query("   ", &stmt));
    CHECK(!stmt); // nothing to prepare
    DbStmt comment;
    CHECK_OK(db->query("-- just a comment", &comment));
    CHECK(!comment);
    return {};
}

// Moving a DbStmt transfers the sqlite statement: the source is left empty and the statement is
// finalized once. (A defaulted move copied the raw pointer and both objects finalized it.)
std::string
test_stmt_move_semantics()
{
    auto db = open_memory_db();
    DbStmt a;
    CHECK_OK(db->query("SELECT 5;", &a));
    DbStmt b(std::move(a));
    CHECK(!a); // moved-from object no longer owns the statement
    CHECK(b.next());
    CHECK(b.integer(0) == 5);
    DbStmt c;
    c = std::move(b);
    CHECK(!b);
    CHECK(c);
    CHECK(c.sql() == "SELECT 5;");

    // move-assigning over a live statement finalizes the old one and keeps the new one usable
    DbStmt d;
    CHECK_OK(db->query("SELECT 7;", &d));
    c = std::move(d);
    CHECK(c.next());
    CHECK(c.integer(0) == 7);
    return {};
}

//------------------------------------------------------------------------------
// DbTx
//------------------------------------------------------------------------------

int64_t
count_rows(const std::shared_ptr<Db>& db)
{
    int64_t n = -1;
    if (db->query_integer("SELECT COUNT(*) FROM t;", {}, &n)) {
        return -1;
    }
    return n;
}

std::string
test_tx_commit_and_rollback()
{
    auto db = open_memory_db();
    CHECK_OK(db->exec("CREATE TABLE t (n INTEGER);"));
    CHECK(!db->in_transaction());
    {
        DbTx tx;
        CHECK(!tx.is_active());
        CHECK_OK(db->begin(&tx));
        CHECK(tx.is_active());
        CHECK(db->in_transaction());
        CHECK_OK(db->exec("INSERT INTO t VALUES (1);"));
        CHECK_OK(tx.commit());
        CHECK(!tx.is_active());
        CHECK(!db->in_transaction());
    }
    CHECK(count_rows(db) == 1);
    {
        DbTx tx;
        CHECK_OK(db->begin(&tx));
        CHECK_OK(db->exec("INSERT INTO t VALUES (2);"));
        CHECK_OK(tx.rollback());
        CHECK(!tx.is_active());
    }
    CHECK(count_rows(db) == 1);
    return {};
}

std::string
test_tx_destructor_rolls_back_uncommitted()
{
    auto db = open_memory_db();
    CHECK_OK(db->exec("CREATE TABLE t (n INTEGER);"));
    {
        DbTx tx;
        CHECK_OK(db->begin(&tx));
        CHECK_OK(db->exec("INSERT INTO t VALUES (1), (2);"));
        CHECK(count_rows(db) == 2); // visible inside the transaction
    }
    CHECK(!db->in_transaction());
    CHECK(count_rows(db) == 0);
    return {};
}

std::string
test_tx_misuse_errors()
{
    auto db = open_memory_db();
    DbTx tx;
    CHECK_CODE(tx.commit(), ErrorCode::db_no_tx);
    CHECK_CODE(tx.rollback(), ErrorCode::db_no_tx);
    CHECK_OK(db->begin(&tx));
    CHECK_CODE(tx.begin(db), ErrorCode::db_tx_active);
    CHECK_OK(tx.commit());
    CHECK_CODE(tx.commit(), ErrorCode::db_no_tx); // already committed
    // The same DbTx object can be reused after commit.
    CHECK_OK(db->begin(&tx));
    CHECK_OK(tx.rollback());
    return {};
}

std::string
test_tx_nested_begin_fails_and_try_begin_is_noop()
{
    auto db = open_memory_db();
    DbTx outer;
    CHECK_OK(db->begin(&outer));
    DbTx inner;
    CHECK_CODE(db->begin(&inner), ErrorCode::db_step); // sqlite forbids nested BEGIN
    CHECK(!inner.is_active());
    CHECK(outer.is_active());

    DbTx opt;
    CHECK_OK(db->try_begin(&opt)); // already in a transaction: does nothing
    CHECK(!opt.is_active());
    CHECK_OK(outer.rollback());

    DbTx fresh;
    CHECK_OK(db->try_begin(&fresh)); // not in a transaction: begins
    CHECK(fresh.is_active());
    CHECK_OK(fresh.rollback());
    return {};
}

std::string
test_tx_failed_statement_keeps_tx_usable()
{
    auto db = open_memory_db();
    CHECK_OK(db->exec("CREATE TABLE t (n INTEGER UNIQUE);"));
    DbTx tx;
    CHECK_OK(db->begin(&tx));
    CHECK_OK(db->exec("INSERT INTO t VALUES (1);"));
    CHECK_CODE(db->exec("INSERT INTO t VALUES (1);"), ErrorCode::db_step); // statement-level failure
    CHECK_OK(db->exec("INSERT INTO t VALUES (2);"));
    CHECK_OK(tx.commit());
    CHECK(count_rows(db) == 2);
    return {};
}

// try_commit() commits the transaction this DbTx began; with no active transaction it is a no-op.
std::string
test_tx_try_commit_commits_own_transaction()
{
    auto db = open_memory_db();
    CHECK_OK(db->exec("CREATE TABLE t (n INTEGER);"));
    {
        DbTx tx;
        CHECK_OK(db->begin(&tx));
        CHECK_OK(db->exec("INSERT INTO t VALUES (1);"));
        CHECK_OK(tx.try_commit());
    }
    CHECK(count_rows(db) == 1);
    CHECK(!db->in_transaction());

    // a DbTx that never began a transaction has nothing to commit
    DbTx idle;
    CHECK_OK(idle.try_commit());
    return {};
}

//------------------------------------------------------------------------------
// DbMigrator
//------------------------------------------------------------------------------

std::vector<DbMigration>
sample_migrations()
{
    return {
        {"0001.a", DbUp{"\n  CREATE TABLE a (id INTEGER PRIMARY KEY);\n  "}, DbDown{"DROP TABLE a;"}},
        {"0002.b", DbUp{"CREATE TABLE b (id INTEGER PRIMARY KEY, a_id INTEGER REFERENCES a(id));"}, DbDown{"DROP TABLE b;"}},
        {"0003.c", DbUp{"ALTER TABLE a ADD COLUMN name TEXT;"}, DbDown{"ALTER TABLE a DROP COLUMN name;"}},
    };
}

int64_t
applied_migrations(const std::shared_ptr<Db>& db)
{
    int64_t n = -1;
    if (db->query_integer("SELECT COUNT(*) FROM migrations;", {}, &n)) {
        return -1;
    }
    return n;
}

std::string
test_db_set_synchronous_and_migrator_restores_it()
{
    TempDir dir;
    auto db = Db::create();
    CHECK_OK(db->open((dir.path / "sync.db").string()));
    CHECK(db->synchronous() == Db::Synchronous::full);

    CHECK_OK(db->set_synchronous(Db::Synchronous::normal));
    int64_t sync = -1;
    CHECK_OK(db->query_integer("PRAGMA synchronous;", {}, &sync));
    CHECK(sync == 1); // NORMAL
    CHECK(db->synchronous() == Db::Synchronous::normal);

    // The migrator lowers it while it runs and must restore the owner's mode, not FULL.
    {
        DbMigrator migrator(db, sample_migrations());
        CHECK_OK(migrator.migrate_to_latest());
    }
    CHECK_OK(db->query_integer("PRAGMA synchronous;", {}, &sync));
    CHECK(sync == 1);

    CHECK_OK(db->set_synchronous(Db::Synchronous::full));
    {
        DbMigrator migrator(db, sample_migrations());
        CHECK_OK(migrator.migrate_to_latest());
    }
    CHECK_OK(db->query_integer("PRAGMA synchronous;", {}, &sync));
    CHECK(sync == 2); // FULL
    return {};
}

std::string
test_migrator_applies_all_and_records_them()
{
    auto db = open_memory_db();
    DbMigrator migrator(db, sample_migrations());
    CHECK_OK(migrator.migrate_to_latest());

    bool exists = false;
    CHECK_OK(db->table_exists("a", &exists));
    CHECK(exists);
    CHECK_OK(db->table_exists("b", &exists));
    CHECK(exists);
    CHECK(applied_migrations(db) == 3);

    // Both the column added by migration 3 and the order of application are visible.
    CHECK_OK(db->exec("INSERT INTO a (name) VALUES ('x');"));

    // up/down are stored trimmed.
    std::string up;
    CHECK_OK(db->query_text("SELECT up FROM migrations WHERE id = '0001.a';", {}, &up));
    CHECK(up == "CREATE TABLE a (id INTEGER PRIMARY KEY);");
    std::string down;
    CHECK_OK(db->query_text("SELECT down FROM migrations WHERE id = '0003.c';", {}, &down));
    CHECK(down == "ALTER TABLE a DROP COLUMN name;");
    CHECK(!db->in_transaction());
    return {};
}

std::string
test_migrator_is_idempotent_and_incremental()
{
    auto db = open_memory_db();
    auto all = sample_migrations();
    {
        DbMigrator first(db, {all[0], all[1]});
        CHECK_OK(first.migrate_to_latest());
        CHECK(applied_migrations(db) == 2);
    }
    {
        DbMigrator again(db, {all[0], all[1]});
        CHECK_OK(again.migrate_to_latest());
        CHECK(applied_migrations(db) == 2);
    }
    {
        DbMigrator full(db, all);
        CHECK_OK(full.migrate_to_latest());
        CHECK(applied_migrations(db) == 3);
    }
    return {};
}

std::string
test_migrator_with_empty_list_only_creates_table()
{
    auto db = open_memory_db();
    DbMigrator migrator(db, {});
    CHECK_OK(migrator.migrate_to_latest());
    bool exists = false;
    CHECK_OK(db->table_exists("migrations", &exists));
    CHECK(exists);
    CHECK(applied_migrations(db) == 0);
    return {};
}

std::string
test_migrator_rejects_duplicate_ids_before_applying_anything()
{
    auto db = open_memory_db();
    auto m = sample_migrations();
    m.push_back(m[0]); // duplicate id 0001.a
    DbMigrator migrator(db, m);
    CHECK_CODE(migrator.migrate_to_latest(), ErrorCode::db_duplicate_migration);
    bool exists = true;
    CHECK_OK(db->table_exists("a", &exists));
    CHECK(!exists);
    CHECK(applied_migrations(db) == 0);
    return {};
}

std::string
test_migrator_failing_migration_rolls_back_only_itself()
{
    auto db = open_memory_db();
    std::vector<DbMigration> m = {
        {"0001.ok", DbUp{"CREATE TABLE ok (id INTEGER);"}, DbDown{"DROP TABLE ok;"}},
        // The first statement is valid, the second is not: the whole migration must be undone.
        {"0002.bad", DbUp{"CREATE TABLE half (id INTEGER); INSERT INTO nonexistent VALUES (1);"}, DbDown{"DROP TABLE half;"}},
        {"0003.never", DbUp{"CREATE TABLE never (id INTEGER);"}, DbDown{"DROP TABLE never;"}},
    };
    DbMigrator migrator(db, m);
    CHECK(migrator.migrate_to_latest().code() == ErrorCode::db_prepare_statement);
    CHECK(!db->in_transaction());

    bool exists = false;
    CHECK_OK(db->table_exists("ok", &exists));
    CHECK(exists); // earlier migration was committed
    CHECK_OK(db->table_exists("half", &exists));
    CHECK(!exists); // partial work rolled back
    CHECK_OK(db->table_exists("never", &exists));
    CHECK(!exists); // later migrations not attempted
    CHECK(applied_migrations(db) == 1);

    // After fixing the migration list, a rerun resumes at the failed migration.
    m[1].up = DbUp{"CREATE TABLE half (id INTEGER);"};
    DbMigrator fixed(db, m);
    CHECK_OK(fixed.migrate_to_latest());
    CHECK(applied_migrations(db) == 3);
    return {};
}

std::string
test_migrator_constraint_failure_in_data_migration()
{
    auto db = open_memory_db();
    std::vector<DbMigration> m = {
        {"0001.t", DbUp{"CREATE TABLE t (id INTEGER PRIMARY KEY, v TEXT NOT NULL);"}, DbDown{"DROP TABLE t;"}},
        {"0002.data", DbUp{"INSERT INTO t (v) VALUES ('a'); INSERT INTO t (v) VALUES (NULL);"}, DbDown{"DELETE FROM t;"}},
    };
    DbMigrator migrator(db, m);
    CHECK(migrator.migrate_to_latest().code() == ErrorCode::db_step);
    CHECK(count_rows(db) == 0); // the first INSERT was rolled back with the failed migration
    CHECK(applied_migrations(db) == 1);
    return {};
}

std::string
test_migrator_fix_callback()
{
    auto db = open_memory_db();
    int calls = 0;
    auto m = sample_migrations();
    {
        DbMigrator migrator(db, m, [&]() -> Error { ++calls; return OK; });
        CHECK_OK(migrator.migrate_to_latest());
        CHECK(calls == 1);
    }
    {
        // The callback runs after the migrations table exists and can rewrite ids,
        // so a renamed migration is not applied twice.
        std::vector<DbMigration> renamed = m;
        renamed[0].id = "0001.renamed";
        DbMigrator migrator(db, renamed, [&]() -> Error {
            return db->exec("UPDATE migrations SET id = '0001.renamed' WHERE id = '0001.a';");
        });
        CHECK_OK(migrator.migrate_to_latest());
        CHECK(applied_migrations(db) == 3);
    }
    {
        DbMigrator migrator(db, m, []() -> Error { return MAKE_ERROR(ErrorCode::invalid_state, "fix failed"); });
        CHECK_CODE(migrator.migrate_to_latest(), ErrorCode::invalid_state);
    }
    return {};
}

std::string
test_migrator_persists_in_file_db()
{
    TempDir dir;
    auto path = (dir.path / "m.db").string();
    {
        auto db = Db::create();
        CHECK_OK(db->open(path));
        DbMigrator migrator(db, sample_migrations());
        CHECK_OK(migrator.migrate_to_latest());
    }
    auto db = Db::create();
    CHECK_OK(db->open(path));
    CHECK(applied_migrations(db) == 3);
    DbMigrator migrator(db, sample_migrations());
    CHECK_OK(migrator.migrate_to_latest()); // nothing pending after reopen
    CHECK(applied_migrations(db) == 3);
    return {};
}

} // namespace

int
main(int argc, char** argv)
{
    const std::vector<TestCase> tests = {
        {"variant_types_and_values", test_variant_types_and_values},
        {"variant_to_string", test_variant_to_string},
        {"variant_copy_and_move", test_variant_copy_and_move},
        {"variant_wrong_type_access_returns_default", test_variant_wrong_type_access_returns_default},
        {"db_open_close", test_db_open_close},
        {"db_operations_on_closed_db_fail_cleanly", test_db_operations_on_closed_db_fail_cleanly},
        {"in_transaction_without_handle_is_false", test_in_transaction_without_handle_is_false},
        {"db_open_failure", test_db_open_failure},
        {"db_is_not_open_after_failed_open", test_db_is_not_open_after_failed_open},
        {"db_open_sets_pragmas", test_db_open_sets_pragmas},
        {"db_set_synchronous_and_migrator_restores_it", test_db_set_synchronous_and_migrator_restores_it},
        {"db_data_persists_across_reopen", test_db_data_persists_across_reopen},
        {"db_exec_multiple_statements_and_rows_affected", test_db_exec_multiple_statements_and_rows_affected},
        {"db_exec_empty_and_whitespace_sql", test_db_exec_empty_and_whitespace_sql},
        {"db_exec_with_args_and_result_code", test_db_exec_with_args_and_result_code},
        {"db_sql_errors_report_codes", test_db_sql_errors_report_codes},
        {"db_foreign_keys_enforced", test_db_foreign_keys_enforced},
        {"db_bind_edge_cases", test_db_bind_edge_cases},
        {"db_bind_count_mismatch", test_db_bind_count_mismatch},
        {"db_query_row_and_rows", test_db_query_row_and_rows},
        {"db_null_output_pointers", test_db_null_output_pointers},
        {"db_scalar_queries", test_db_scalar_queries},
        {"db_table_exists", test_db_table_exists},
        {"db_query_tail_sql", test_db_query_tail_sql},
        {"db_string_helpers", test_db_string_helpers},
        {"db_escape_like", test_db_escape_like},
        {"db_error_names", test_db_error_names},
        {"stmt_columns_and_typed_getters", test_stmt_columns_and_typed_getters},
        {"stmt_iterates_rows_and_finalize", test_stmt_iterates_rows_and_finalize},
        {"stmt_step_error_is_reported_via_error", test_stmt_step_error_is_reported_via_error},
        {"stmt_empty_sql_gives_empty_statement", test_stmt_empty_sql_gives_empty_statement},
        {"stmt_move_semantics", test_stmt_move_semantics},
        {"tx_commit_and_rollback", test_tx_commit_and_rollback},
        {"tx_destructor_rolls_back_uncommitted", test_tx_destructor_rolls_back_uncommitted},
        {"tx_misuse_errors", test_tx_misuse_errors},
        {"tx_nested_begin_fails_and_try_begin_is_noop", test_tx_nested_begin_fails_and_try_begin_is_noop},
        {"tx_failed_statement_keeps_tx_usable", test_tx_failed_statement_keeps_tx_usable},
        {"tx_try_commit_commits_own_transaction", test_tx_try_commit_commits_own_transaction},
        {"migrator_applies_all_and_records_them", test_migrator_applies_all_and_records_them},
        {"migrator_is_idempotent_and_incremental", test_migrator_is_idempotent_and_incremental},
        {"migrator_with_empty_list_only_creates_table", test_migrator_with_empty_list_only_creates_table},
        {"migrator_rejects_duplicate_ids_before_applying_anything", test_migrator_rejects_duplicate_ids_before_applying_anything},
        {"migrator_failing_migration_rolls_back_only_itself", test_migrator_failing_migration_rolls_back_only_itself},
        {"migrator_constraint_failure_in_data_migration", test_migrator_constraint_failure_in_data_migration},
        {"migrator_fix_callback", test_migrator_fix_callback},
        {"migrator_persists_in_file_db", test_migrator_persists_in_file_db},
    };

    // Known or suspected product bugs: run only with --disabled, so CI stays green.
    const std::vector<TestCase> disabled = {
    };

    bool run_disabled = argc > 1 && std::string(argv[1]) == "--disabled";
    std::vector<TestCase> selected = run_disabled ? disabled : tests;
    if (run_disabled && argc > 2) {
        // run a single disabled test by name (a crashing one cannot share a process with the others)
        std::erase_if(selected, [&](const TestCase& t) { return std::string(t.name) != argv[2]; });
    }

    int failed = 0;
    for (const auto& test : selected) {
        const std::string failure = test.run();
        if (failure.empty()) {
            std::printf("[PASS] %s\n", test.name);
        } else {
            std::printf("[FAIL] %s: %s\n", test.name, failure.c_str());
            ++failed;
        }
    }
    std::printf("%zu passed, %d failed\n", selected.size() - failed, failed);
    return failed == 0 ? 0 : 1;
}
