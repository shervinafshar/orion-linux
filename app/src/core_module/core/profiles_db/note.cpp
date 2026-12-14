#include <core/profiles_db/profiles_db.h>

namespace orion {

//-------------------------------------------------------------------------
// Notes
//-------------------------------------------------------------------------

namespace {

constexpr const char* note_columns = "id, profile_id, text, format, created_at, updated_at";

void
load_note_from_stmt(const DbStmt& stmt, NoteDto* note)
{
    note->id = stmt.integer("id");
    note->profile_id = ProfileId(stmt.integer("profile_id"));
    note->text = stmt.text("text");
    note->format = stmt.text("format");
    note->created_at = stmt.integer("created_at");
    note->updated_at = stmt.integer("updated_at");
}

} // namespace

Error
ProfilesDb::get_notes(ProfileId profile_id, std::vector<NoteDto>* notes)
{
    if (profile_id == ProfileId(0)) {
        RAISE(ErrorCode::argument, "profile_id is not set");
    }
    DbStmt stmt;
    VERIFY(m_db->query(std::string("SELECT ") + note_columns +
        " FROM notes WHERE profile_id = ?1 ORDER BY updated_at DESC, id DESC;", {profile_id.value}, &stmt));
    while (stmt.next()) {
        NoteDto note{};
        load_note_from_stmt(stmt, &note);
        notes->push_back(std::move(note));
    }
    VERIFY(stmt.error());
    SUCCEED();
}

Error
ProfilesDb::create_note(ProfileId profile_id, NoteDto* note)
{
    if (profile_id == ProfileId(0)) {
        RAISE(ErrorCode::argument, "profile_id is not set");
    }
    DbStmt stmt;
    VERIFY(m_db->query(std::string(R"(
        INSERT INTO notes (profile_id, text, format, created_at, updated_at)
        VALUES (?1, '', 'txt', CAST(strftime('%s', 'now') AS INTEGER), CAST(strftime('%s', 'now') AS INTEGER))
        RETURNING )") + note_columns + ";", {profile_id.value}, &stmt));
    bool has_row = stmt.next();
    VERIFY(stmt.error());
    RAISE_CHECK(has_row);
    load_note_from_stmt(stmt, note);
    SUCCEED();
}

Error
ProfilesDb::update_note(int64_t id, const std::string& text, const std::string& format)
{
    if (format != "txt" && format != "md") {
        RAISE(ErrorCode::argument, "unknown note format '%s'", format.c_str());
    }
    int64_t rows = 0;
    VERIFY(m_db->exec(R"(
        UPDATE notes SET text = ?2, format = ?3, updated_at = CAST(strftime('%s', 'now') AS INTEGER)
        WHERE id = ?1;
    )", {id, text, format}, &rows));
    if (rows == 0) {
        RAISE(ErrorCode::not_found, "note with id %lld not found", (long long)id);
    }
    SUCCEED();
}

Error
ProfilesDb::delete_note(int64_t id)
{
    VERIFY(m_db->exec(R"(DELETE FROM notes WHERE id = ?1;)", {id}));
    SUCCEED();
}

} // namespace orion
