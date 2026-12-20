#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

namespace bahamut::map
{

// Retail field monsters belong to a type 10002 group whose id is 0x26800000
// in the high word and a running number in the low word. Ids are never reused.
inline constexpr std::uint64_t kMonsterGroupIdBase = 0x2680000000000000ULL;
// Running numbers start here. A low word as small as a session id matched the
// player's own party group (0x80000000_<session>) on the client, and that pack
// showed purple; this range stays clear of session and actor ids [DESIGN].
inline constexpr std::uint32_t kMonsterGroupNumberBase = 0x20000000U;

struct MobClaimViewer
{
    std::uint32_t sessionId              = 0;
    std::uint64_t registrationGeneration = 0;
};

// The player party that holds a mob. A viewer is listed in `viewers` once it
// has this mob's claim shown (the group occupancy, then hateType 3).
struct MobClaim
{
    std::uint32_t holderActorId = 0;
    // Party group id of the holder as clients know it.
    std::uint64_t occupyingGroupId = 0;
    // Holder party members, refreshed while the holder is present.
    std::vector<std::uint32_t>  memberActorIds;
    std::vector<MobClaimViewer> viewers;
};

// What one viewer's client holds of a monster group: the members its header
// listed and the occupancy it was last sent.
struct MonsterGroupViewer
{
    std::uint32_t                sessionId              = 0;
    std::uint64_t                registrationGeneration = 0;
    std::vector<std::uint32_t>   memberActorIds;
    std::optional<std::uint64_t> occupyingGroupId;
};

// A pack's MonsterParty group. Linked mobs share one, so one occupancy claims
// the pack. It outlives kills and resets and goes with its last member's
// despawn [RCAP].
struct MonsterGroup
{
    std::uint64_t              groupId = 0;
    std::vector<std::uint32_t> memberActorIds;
    // Occupying party group id; zero is unoccupied.
    std::uint64_t                   occupyingGroupId = 0;
    std::vector<MonsterGroupViewer> viewers;
};

[[nodiscard]] inline bool MobClaimIncludes(const MobClaim& claim, std::uint32_t actorId) noexcept
{
    return actorId == claim.holderActorId ||
           std::find(claim.memberActorIds.begin(), claim.memberActorIds.end(), actorId) !=
               claim.memberActorIds.end();
}

} // namespace bahamut::map
