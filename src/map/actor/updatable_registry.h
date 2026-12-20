#pragma once

#include "character_state.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace bahamut::map
{

struct UpdatableEntity
{
    std::uint32_t     actorId = 0;
    std::uint32_t     classId = 0;
    std::uint32_t     zoneId  = 0;
    std::string       zoneName;
    std::string       scriptPath;
    CharacterPosition position;
    std::uint64_t     lastTickMillis = 0;
};

class UpdatableRegistry
{
public:
    [[nodiscard]] UpdatableEntity&       GetOrCreate(std::uint32_t actorId);
    [[nodiscard]] UpdatableEntity*       Get(std::uint32_t actorId);
    [[nodiscard]] const UpdatableEntity* Get(std::uint32_t actorId) const;
    void                                 Remove(std::uint32_t actorId);
    // Returns a snapshot so tick callbacks may mutate the registry safely.
    [[nodiscard]] std::vector<std::uint32_t> UpdatableIds() const;
    [[nodiscard]] std::size_t                Size() const;

private:
    std::unordered_map<std::uint32_t, UpdatableEntity> entities_;
};

} // namespace bahamut::map
