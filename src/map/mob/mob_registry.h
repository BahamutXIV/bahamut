#pragma once

#include "mob/mob_state.h"

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace bahamut::map
{

class MobRegistry
{
public:
    [[nodiscard]] MobState&                  GetOrCreate(std::uint32_t actorId);
    [[nodiscard]] const MobState*            Get(std::uint32_t actorId) const;
    [[nodiscard]] MobState*                  Find(std::uint32_t actorId);
    void                                     Remove(std::uint32_t actorId);
    [[nodiscard]] std::vector<std::uint32_t> MobIds() const;
    [[nodiscard]] std::size_t                Size() const;

private:
    std::unordered_map<std::uint32_t, MobState> mobs_;
    std::uint64_t                               nextRegistrationGeneration_ = 1;
};

} // namespace bahamut::map
