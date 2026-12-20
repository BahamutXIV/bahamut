#pragma once

#include "db/database.h"
#include "protocol/game/s2c/0x017a_synch_group_work_values.h"
#include "protocol/game/support/group_wire.h"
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

inline constexpr std::uint32_t kRetainerGroupType = protocol::game::support::GROUP_TYPE_RETAINER;

inline constexpr std::uint32_t kRetainerActorIdHighBits = 0xE0000000U;

inline constexpr std::string_view kLoadWorldRetainersSql =
    "SELECT id, name, actor_class_id, cd_id_offset, place_name, conditions, level "
    "FROM retainers "
    "INNER JOIN chara_retainers ON retainer_id = retainers.id "
    "WHERE character_id = ? "
    "ORDER BY retainers.id";

enum class RetainerGroupRepositoryError
{
    None,
    QueryFailed,
    InvalidRow
};

struct RetainerGroupMemberRecord
{
    std::uint32_t actorId = 0;
    std::string   name;
    std::uint32_t actorClassId = 0;
    std::uint16_t cdIDOffset   = 0;
    std::uint16_t placeName    = 0;
    std::uint8_t  conditions   = 0;
    std::uint8_t  level        = 0;
};

struct RetainerGroupLoadResult
{
    RetainerGroupRepositoryError           error = RetainerGroupRepositoryError::None;
    db::DbStatus                           dbStatus;
    std::vector<RetainerGroupMemberRecord> retainers;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] RetainerGroupLoadResult LoadWorldRetainers(std::uint32_t characterId);

enum class WorldRetainerGroupError
{
    None,
    InvalidCharacter,
    RepositoryFailure
};

struct WorldRetainerGroupSnapshot
{
    std::uint32_t                          ownerActorId = 0;
    std::uint64_t                          groupId      = 0;
    std::vector<RetainerGroupMemberRecord> members;
};

struct WorldRetainerGroupLoadResult
{
    WorldRetainerGroupError                   error           = WorldRetainerGroupError::None;
    RetainerGroupRepositoryError              repositoryError = RetainerGroupRepositoryError::None;
    std::optional<WorldRetainerGroupSnapshot> group;

    [[nodiscard]] bool Succeeded() const;
};

struct WorldRetainerGroupCache
{
    WorldGroupRosterCache                      roster;
    std::vector<protocol::map::GroupWorkValue> initWorkValues;
};

class WorldRetainerGroupManager
{
public:
    explicit WorldRetainerGroupManager(
        std::shared_ptr<WorldGroupIdAllocator> groupIdAllocator = nullptr);

    void SetCharacterName(std::uint32_t characterId, std::string_view name);

    [[nodiscard]] WorldRetainerGroupLoadResult LoadRetainerGroup(std::uint32_t characterId);
    // Rereads the owner's rows into the cached group, keeping its group id.
    // A failed read evicts the group so a stale roster is never served.
    [[nodiscard]] WorldRetainerGroupLoadResult ReloadRetainerGroup(std::uint32_t characterId);
    // Drops the owner's cached group so the next login rereads the database.
    void                                                 EvictRetainerGroup(std::uint32_t characterId);
    [[nodiscard]] std::optional<WorldRetainerGroupCache> BuildRetainerGroupCache(
        std::uint32_t playerActorId,
        std::uint32_t locationCode,
        std::uint64_t groupId) const;
    [[nodiscard]] std::size_t GetWorldGroupCount() const;

private:
    [[nodiscard]] WorldRetainerGroupCache BuildCache(
        std::uint32_t                     playerActorId,
        std::uint32_t                     locationCode,
        const WorldRetainerGroupSnapshot& group) const;
    [[nodiscard]] std::string   CharacterName(std::uint32_t characterId) const;
    [[nodiscard]] std::uint32_t HashWorkProperty(std::string_view name) const;
    [[nodiscard]] std::uint64_t AllocateGroupId();

    std::shared_ptr<WorldGroupIdAllocator>                        groupIdAllocator_;
    std::unordered_map<std::uint32_t, WorldRetainerGroupSnapshot> groupsByOwner_;
    std::unordered_map<std::uint64_t, std::uint32_t>              ownersByGroupId_;
    std::unordered_map<std::uint32_t, std::string>                characterNames_;
};

} // namespace bahamut::world
