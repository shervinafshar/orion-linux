#include <core/profiles_db/profiles_db.h>
#include <format>

namespace orion {

//-------------------------------------------------------------------------
// Containers
//-------------------------------------------------------------------------

namespace {

struct DefaultContainer {
    const char* name;
    const char* color;
    const char* icon_name;
};

// The same starting set as Orion for Mac.
constexpr DefaultContainer default_containers[] = {
    {"Shopping", "orange", "cart-symbolic"},
    {"Social media", "blue", "people-symbolic"},
    {"Flights", "green", "airplane-mode-symbolic"},
};

void
load_container_from_stmt(const DbStmt& stmt, ContainerDto* container)
{
    container->id = stmt.integer("id");
    container->profile_id = ProfileId(stmt.integer("profile_id"));
    container->name = stmt.text("name");
    container->color = stmt.text("color");
    container->icon_name = stmt.text("icon_name");
    container->seq_num = stmt.real("seq_num");
}

} // namespace

Error
ProfilesDb::get_containers(ProfileId profile_id, std::vector<ContainerDto>* containers, ContainersChange* change)
{
    if (profile_id == ProfileId(0)) {
        RAISE(ErrorCode::argument, "profile_id is not set");
    }

    DbTx tx;
    VERIFY(m_db->begin(&tx));

    // Seed the default containers once per profile. Deleting them later
    // does not bring them back.
    {
        bool seeded = true;
        {
            DbStmt seeded_stmt;
            VERIFY(m_db->query(R"(SELECT containers_seeded FROM profiles WHERE id = ?1;)",
                {profile_id.value}, &seeded_stmt));
            bool has_row = seeded_stmt.next();
            VERIFY(seeded_stmt.error());
            if (!has_row) {
                RAISE(ErrorCode::not_found, "profile with id %lld not found", profile_id.value);
            }
            seeded = seeded_stmt.integer("containers_seeded");
        }
        if (!seeded) {
            double seq = 0;
            for (const auto& c : default_containers) {
                DbStmt stmt;
                VERIFY(m_db->query(R"(
                    INSERT INTO containers (profile_id, name, color, icon_name, seq_num)
                    VALUES (?1, ?2, ?3, ?4, ?5)
                    RETURNING id, profile_id, name, color, icon_name, seq_num;
                )", {profile_id.value, std::string(c.name), std::string(c.color), std::string(c.icon_name), seq}, &stmt));
                bool has_row = stmt.next();
                VERIFY(stmt.error());
                RAISE_CHECK(has_row);
                if (change) {
                    ContainerDto created{};
                    load_container_from_stmt(stmt, &created);
                    change->profile_id = profile_id;
                    change->created.push_back(created);
                }
                seq += 1;
            }
            VERIFY(m_db->exec(R"(UPDATE profiles SET containers_seeded = 1 WHERE id = ?1;)", {profile_id.value}));
        }
    }

    DbStmt stmt;
    VERIFY(m_db->query(R"(
        SELECT id, profile_id, name, color, icon_name, seq_num FROM containers
        WHERE profile_id = ?1 ORDER BY seq_num, id;
    )", {profile_id.value}, &stmt));
    while (stmt.next()) {
        ContainerDto container{};
        load_container_from_stmt(stmt, &container);
        containers->push_back(std::move(container));
    }
    VERIFY(stmt.error());

    VERIFY(tx.commit());
    SUCCEED();
}

Error
ProfilesDb::get_container(int64_t id, ContainerDto* container)
{
    DbStmt stmt;
    VERIFY(m_db->query(R"(
        SELECT id, profile_id, name, color, icon_name, seq_num FROM containers WHERE id = ?1;
    )", {id}, &stmt));
    bool has_row = stmt.next();
    VERIFY(stmt.error());
    if (!has_row) {
        RAISE(ErrorCode::not_found, "container with id %lld not found", (long long)id);
    }
    load_container_from_stmt(stmt, container);
    SUCCEED();
}

Error
ProfilesDb::create_container(ContainerDto query, int64_t* out_id, ContainersChange* change)
{
    if (query.profile_id == ProfileId(0)) {
        RAISE(ErrorCode::argument, "profile_id is not set");
    }
    if (query.name.empty()) {
        RAISE(ErrorCode::argument, "container name is empty");
    }

    DbStmt stmt;
    VERIFY(m_db->query(R"(
        INSERT INTO containers (profile_id, name, color, icon_name, seq_num)
        VALUES (?1, ?2, ?3, ?4,
            (SELECT COALESCE(MAX(seq_num), -1) + 1 FROM containers WHERE profile_id = ?1))
        RETURNING id, profile_id, name, color, icon_name, seq_num;
    )", {query.profile_id.value, query.name, query.color, query.icon_name}, &stmt));
    bool has_row = stmt.next();
    VERIFY(stmt.error());
    RAISE_CHECK(has_row);

    ContainerDto created{};
    load_container_from_stmt(stmt, &created);
    if (out_id) {
        *out_id = created.id;
    }
    if (change) {
        change->profile_id = created.profile_id;
        change->created.push_back(created);
    }
    SUCCEED();
}

Error
ProfilesDb::update_container(ContainerDto query, ContainersChange* change)
{
    if (query.id == 0) {
        RAISE(ErrorCode::argument, "container id is not set");
    }
    if (query.name.empty()) {
        RAISE(ErrorCode::argument, "container name is empty");
    }

    DbStmt stmt;
    VERIFY(m_db->query(R"(
        UPDATE containers SET name = ?2, color = ?3, icon_name = ?4
        WHERE id = ?1
        RETURNING id, profile_id, name, color, icon_name, seq_num;
    )", {query.id, query.name, query.color, query.icon_name}, &stmt));
    bool has_row = stmt.next();
    VERIFY(stmt.error());
    if (!has_row) {
        RAISE(ErrorCode::not_found, "container with id %lld not found", (long long)query.id);
    }

    ContainerDto updated{};
    load_container_from_stmt(stmt, &updated);
    if (change) {
        change->profile_id = updated.profile_id;
        change->updated.push_back(updated);
    }
    SUCCEED();
}

Error
ProfilesDb::delete_container(int64_t id, ContainersChange* change)
{
    if (id == 0) {
        RAISE(ErrorCode::argument, "container id is not set");
    }

    DbTx tx;
    VERIFY(m_db->begin(&tx));

    {
        // Scoped so the statement is finished before the commit.
        DbStmt stmt;
        VERIFY(m_db->query(R"(DELETE FROM containers WHERE id = ?1 RETURNING profile_id;)", {id}, &stmt));
        bool has_row = stmt.next();
        VERIFY(stmt.error());
        if (has_row && change) {
            change->profile_id = ProfileId(stmt.integer("profile_id"));
            change->deleted.push_back(id);
        }
        while (stmt.next()) {}
        VERIFY(stmt.error());
    }

    // Stored tabs of a deleted container fall back to the default jar.
    VERIFY(m_db->exec(R"(UPDATE tabs SET container_id = 0 WHERE container_id = ?1;)", {id}));

    VERIFY(tx.commit());
    SUCCEED();
}

} // namespace orion
