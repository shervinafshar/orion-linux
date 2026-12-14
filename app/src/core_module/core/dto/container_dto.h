#pragma once

#include <string>
#include <vector>
#include <common/src/dto/dto_member.h>
#include <common/src/error.h>
#include <core/dto/profile_dto.h>

namespace orion {

// A container is a separate cookie and storage jar inside a profile.
// Id 0 is the profile's default jar; it is never stored.
struct ContainerDto {
    DTO_MEMBER(id, int64_t, 0);
    DTO_MEMBER(profile_id, ProfileId, ProfileId(0));
    DTO_MEMBER(name, std::string);
    DTO_MEMBER(color, std::string);     // CSS color name, for example "blue"
    DTO_MEMBER(icon_name, std::string);
    DTO_MEMBER(seq_num, double, 0.0);
};

struct GetContainersReply {
    DTO_MEMBER(containers, std::vector<ContainerDto>);
    DTO_MEMBER(err, Error);
};

struct GetContainerReply {
    DTO_MEMBER(container, ContainerDto);
    DTO_MEMBER(err, Error);
};

struct CreateContainerReply {
    DTO_MEMBER(id, int64_t, 0);
    DTO_MEMBER(err, Error);
};

struct ContainersChange {
    DTO_MEMBER(profile_id, ProfileId, ProfileId(0));
    DTO_MEMBER(created, std::vector<ContainerDto>);
    DTO_MEMBER(updated, std::vector<ContainerDto>);
    DTO_MEMBER(deleted, std::vector<int64_t>);
};

} // namespace orion
