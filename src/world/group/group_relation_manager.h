#pragma once

#include "protocol/game/s2c/0x017a_synch_group_work_values.h"
#include "world_group_cache.h"
#include "world_group_id_allocator.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace bahamut::world
{

inline constexpr std::uint32_t kTradeRelationGroupType = 50002;
inline constexpr std::uint32_t kTradeRelationCommand   = 30001;

inline constexpr std::uint32_t kInactiveTradeInvitationVariation = 0;

inline constexpr std::uint32_t kLinkshellInviteRelationGroupType = 50001;
inline constexpr std::uint32_t kLinkshellInviteRelationCommand   = 10002;

// The constants that tell one two-member invite relation group apart from another.
struct WorldGroupRelationKind
{
    std::uint32_t groupType  = 0;
    std::uint32_t command    = 0;
    bool          rejectSelf = false;
};

inline constexpr WorldGroupRelationKind kTradeRelationKind{ kTradeRelationGroupType, kTradeRelationCommand, true };
inline constexpr WorldGroupRelationKind kLinkshellInviteRelationKind{ kLinkshellInviteRelationGroupType, kLinkshellInviteRelationCommand, false };

enum class WorldGroupRelationError
{
    None,
    MissingRelation,
    SelfRelation,
    DuplicateRelation
};

struct WorldGroupRelationSnapshot
{
    std::uint64_t groupId      = 0;
    std::uint64_t topicGroupId = 0;
    std::uint32_t hostActorId  = 0;
    std::uint32_t otherActorId = 0;
    std::uint32_t command      = 0;
    bool          accepted     = false;
};

struct WorldGroupRelationMemberState
{
    std::uint32_t actorId = 0;
    std::string   name;
    bool          isOnline = false;
};

struct WorldGroupRelationCache
{
    WorldGroupRosterCache                      roster;
    std::vector<protocol::map::GroupWorkValue> initWorkValues;
};

struct WorldGroupRelationResult
{
    WorldGroupRelationError                   error = WorldGroupRelationError::None;
    std::optional<WorldGroupRelationSnapshot> relation;

    [[nodiscard]] bool Succeeded() const;
};

class WorldGroupRelationManager
{
public:
    explicit WorldGroupRelationManager(
        WorldGroupRelationKind                 kind,
        std::shared_ptr<WorldGroupIdAllocator> groupIdAllocator = nullptr);

    [[nodiscard]] WorldGroupRelationResult Create(
        std::uint32_t hostActorId,
        std::uint32_t otherActorId,
        std::uint64_t topicGroupId = 0);
    [[nodiscard]] std::optional<WorldGroupRelationSnapshot> Get(
        std::uint32_t actorId) const;
    [[nodiscard]] std::optional<WorldGroupRelationSnapshot> GetById(
        std::uint64_t groupId) const;
    [[nodiscard]] std::vector<WorldGroupRelationSnapshot> GetByTopic(
        std::uint64_t topicGroupId) const;
    [[nodiscard]] bool        Accept(std::uint64_t groupId);
    [[nodiscard]] bool        Delete(std::uint64_t groupId);
    [[nodiscard]] std::size_t Count() const;

    [[nodiscard]] WorldGroupRelationCache BuildCache(
        std::uint32_t                        playerActorId,
        std::uint32_t                        locationCode,
        const WorldGroupRelationSnapshot&    relation,
        const WorldGroupRelationMemberState& host,
        const WorldGroupRelationMemberState& other) const;

private:
    [[nodiscard]] std::uint64_t AllocateGroupId(std::uint64_t topicGroupId);

    WorldGroupRelationKind                                        kind_;
    std::shared_ptr<WorldGroupIdAllocator>                        groupIdAllocator_;
    std::unordered_map<std::uint64_t, WorldGroupRelationSnapshot> relationsByGroupId_;
    std::unordered_map<std::uint32_t, std::uint64_t>              groupIdsByActorId_;
};

} // namespace bahamut::world
