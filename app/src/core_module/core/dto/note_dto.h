#pragma once

#include <string>
#include <vector>
#include <common/src/dto/dto_member.h>
#include <common/src/error.h>
#include <core/dto/profile_dto.h>

namespace orion {

// A note in the Notes page (orion://notes/). Stored locally, per profile.
struct NoteDto {
    DTO_MEMBER(id, int64_t, 0);
    DTO_MEMBER(profile_id, ProfileId, ProfileId(0));
    DTO_MEMBER(text, std::string);
    DTO_MEMBER(format, std::string, "txt"); // "txt" or "md"
    DTO_MEMBER(created_at, int64_t, 0);     // Unix time, seconds
    DTO_MEMBER(updated_at, int64_t, 0);     // Unix time, seconds
};

struct GetNotesReply {
    DTO_MEMBER(notes, std::vector<NoteDto>); // newest change first
    DTO_MEMBER(err, Error);
};

struct CreateNoteReply {
    DTO_MEMBER(note, NoteDto);
    DTO_MEMBER(err, Error);
};

} // namespace orion
