#include "retainer_group_manager.h"

#include "hash/murmur2.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace bahamut::world
{
namespace
{

[[nodiscard]] std::optional<RetainerGroupMemberRecord> MakeRetainer(const db::ResultSet& rset)
{
    if (rset.IsNull("id") || rset.IsNull("name") || rset.IsNull("actor_class_id") || rset.IsNull("cd_id_offset") || rset.IsNull("place_name") || rset.IsNull("conditions") || rset.IsNull("level"))
    {
        return std::nullopt;
    }

    const std::uint32_t id           = rset.Get<std::uint32_t>("id");
    const std::uint32_t actorClassId = rset.Get<std::uint32_t>("actor_class_id");
    if (id == 0 || actorClassId == 0)
    {
        return std::nullopt;
    }

    return RetainerGroupMemberRecord{
        id | kRetainerActorIdHighBits,
        rset.Get<std::string>("name"),
        actorClassId,
        rset.Get<std::uint16_t>("cd_id_offset"),
        rset.Get<std::uint16_t>("place_name"),
        rset.Get<std::uint8_t>("conditions"),
        rset.Get<std::uint8_t>("level")
    };
}

[[nodiscard]] RetainerGroupLoadResult MakeInvalidRowResult(std::string_view message)
{
    return {
        RetainerGroupRepositoryError::InvalidRow,
        { db::DbError::QueryFailed, std::string(message) },
        {}
    };
}

} // namespace

bool RetainerGroupLoadResult::Succeeded() const
{
    return error == RetainerGroupRepositoryError::None && dbStatus.Succeeded();
}

RetainerGroupLoadResult LoadWorldRetainers(std::uint32_t characterId)
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kLoadWorldRetainersSql), characterId);
    if (rset == nullptr)
    {
        return { RetainerGroupRepositoryError::QueryFailed, { db::DbError::QueryFailed, "world retainer group query failed" }, {} };
    }

    RetainerGroupLoadResult result;

    while (rset->Next())
    {
        std::optional<RetainerGroupMemberRecord> retainer = MakeRetainer(*rset);
        if (!retainer.has_value())
        {
            return MakeInvalidRowResult("world retainer group query returned an invalid row");
        }

        result.retainers.push_back(std::move(*retainer));
    }

    return result;
}

bool WorldRetainerGroupLoadResult::Succeeded() const
{
    return error == WorldRetainerGroupError::None && group.has_value();
}

WorldRetainerGroupManager::WorldRetainerGroupManager(
    std::shared_ptr<WorldGroupIdAllocator> groupIdAllocator)
: groupIdAllocator_(std::move(groupIdAllocator))
{
    if (groupIdAllocator_ == nullptr)
    {
        groupIdAllocator_ = std::make_shared<WorldGroupIdAllocator>();
    }
}

void WorldRetainerGroupManager::SetCharacterName(
    std::uint32_t    characterId,
    std::string_view name)
{
    characterNames_[characterId] = std::string(name);
}

WorldRetainerGroupLoadResult WorldRetainerGroupManager::LoadRetainerGroup(
    std::uint32_t characterId)
{
    if (characterId == 0)
    {
        return { WorldRetainerGroupError::InvalidCharacter, RetainerGroupRepositoryError::None, {} };
    }

    auto cached = groupsByOwner_.find(characterId);
    if (cached != groupsByOwner_.end())
    {
        return { WorldRetainerGroupError::None, RetainerGroupRepositoryError::None, cached->second };
    }

    RetainerGroupLoadResult loaded = LoadWorldRetainers(characterId);
    if (!loaded.Succeeded())
    {
        return { WorldRetainerGroupError::RepositoryFailure, loaded.error, {} };
    }

    WorldRetainerGroupSnapshot group;
    group.ownerActorId = characterId;
    group.groupId      = AllocateGroupId();
    group.members      = std::move(loaded.retainers);

    ownersByGroupId_[group.groupId] = characterId;
    auto inserted                   = groupsByOwner_.emplace(characterId, std::move(group));
    return { WorldRetainerGroupError::None, RetainerGroupRepositoryError::None, inserted.first->second };
}

WorldRetainerGroupLoadResult WorldRetainerGroupManager::ReloadRetainerGroup(
    std::uint32_t characterId)
{
    auto cached = groupsByOwner_.find(characterId);
    if (cached == groupsByOwner_.end())
    {
        return LoadRetainerGroup(characterId);
    }

    RetainerGroupLoadResult loaded = LoadWorldRetainers(characterId);
    if (!loaded.Succeeded())
    {
        EvictRetainerGroup(characterId);
        return { WorldRetainerGroupError::RepositoryFailure, loaded.error, {} };
    }
    cached->second.members = std::move(loaded.retainers);
    return { WorldRetainerGroupError::None, RetainerGroupRepositoryError::None, cached->second };
}

void WorldRetainerGroupManager::EvictRetainerGroup(std::uint32_t characterId)
{
    const auto cached = groupsByOwner_.find(characterId);
    if (cached == groupsByOwner_.end())
    {
        return;
    }
    ownersByGroupId_.erase(cached->second.groupId);
    groupsByOwner_.erase(cached);
}

std::optional<WorldRetainerGroupCache> WorldRetainerGroupManager::BuildRetainerGroupCache(
    std::uint32_t playerActorId,
    std::uint32_t locationCode,
    std::uint64_t groupId) const
{
    auto foundOwner = ownersByGroupId_.find(groupId);
    if (foundOwner == ownersByGroupId_.end())
    {
        return std::nullopt;
    }

    auto foundGroup = groupsByOwner_.find(foundOwner->second);
    if (foundGroup == groupsByOwner_.end() || foundGroup->second.ownerActorId != playerActorId)
    {
        return std::nullopt;
    }

    return BuildCache(playerActorId, locationCode, foundGroup->second);
}

std::size_t WorldRetainerGroupManager::GetWorldGroupCount() const
{
    return groupsByOwner_.size();
}

WorldRetainerGroupCache WorldRetainerGroupManager::BuildCache(
    std::uint32_t                     playerActorId,
    std::uint32_t                     locationCode,
    const WorldRetainerGroupSnapshot& group) const
{
    WorldRetainerGroupCache cache;
    cache.roster.playerActorId       = playerActorId;
    cache.roster.locationCode        = locationCode;
    cache.roster.sequenceId          = 0;
    cache.roster.group.groupId       = group.groupId;
    cache.roster.group.typeId        = kRetainerGroupType;
    cache.roster.group.localizedName = -1;
    cache.roster.group.groupName     = "";
    cache.roster.group.memberCount   = static_cast<std::uint32_t>(group.members.size() + 1);
    cache.roster.members.reserve(group.members.size() + 1);

    for (const RetainerGroupMemberRecord& member : group.members)
    {
        cache.roster.members.push_back(
            protocol::map::GroupMember{
                member.actorId,
                -1,
                0,
                false,
                true,
                member.name });
    }

    cache.roster.members.push_back(
        protocol::map::GroupMember{
            group.ownerActorId,
            -1,
            0,
            false,
            true,
            CharacterName(group.ownerActorId) });

    for (std::size_t index = 0; index < group.members.size(); ++index)
    {
        const RetainerGroupMemberRecord& member = group.members[index];
        const std::string                base =
            "work._memberSave[" + std::to_string(index) + "].";
        cache.initWorkValues.push_back(protocol::map::MakeGroupWorkUInt16(
            HashWorkProperty(base + "cdIDOffset"),
            member.cdIDOffset));
        cache.initWorkValues.push_back(protocol::map::MakeGroupWorkUInt16(
            HashWorkProperty(base + "placeName"),
            member.placeName));
        cache.initWorkValues.push_back(protocol::map::MakeGroupWorkByte(
            HashWorkProperty(base + "conditions"),
            member.conditions));
        cache.initWorkValues.push_back(protocol::map::MakeGroupWorkByte(
            HashWorkProperty(base + "level"),
            member.level));
    }

    return cache;
}

std::string WorldRetainerGroupManager::CharacterName(std::uint32_t characterId) const
{
    auto found = characterNames_.find(characterId);
    if (found == characterNames_.end())
    {
        return {};
    }

    return found->second;
}

std::uint32_t WorldRetainerGroupManager::HashWorkProperty(std::string_view name) const
{
    return hash::MurmurHash2(name);
}

std::uint64_t WorldRetainerGroupManager::AllocateGroupId()
{
    return groupIdAllocator_->Allocate();
}

} // namespace bahamut::world
