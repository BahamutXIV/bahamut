#include "group_relation_manager.h"

#include "hash/murmur2.h"

#include <memory>
#include <utility>

namespace bahamut::world
{

WorldGroupRelationManager::WorldGroupRelationManager(
    WorldGroupRelationKind                 kind,
    std::shared_ptr<WorldGroupIdAllocator> groupIdAllocator)
: kind_(kind)
, groupIdAllocator_(std::move(groupIdAllocator))
{
    if (groupIdAllocator_ == nullptr)
    {
        groupIdAllocator_ = std::make_shared<WorldGroupIdAllocator>();
    }
}

bool WorldGroupRelationResult::Succeeded() const
{
    return error == WorldGroupRelationError::None;
}

WorldGroupRelationResult WorldGroupRelationManager::Create(
    std::uint32_t hostActorId,
    std::uint32_t otherActorId,
    std::uint64_t topicGroupId)
{
    if (kind_.rejectSelf && hostActorId == otherActorId)
    {
        return { WorldGroupRelationError::SelfRelation, std::nullopt };
    }

    if (groupIdsByActorId_.contains(hostActorId) || groupIdsByActorId_.contains(otherActorId))
    {
        return { WorldGroupRelationError::DuplicateRelation, std::nullopt };
    }

    WorldGroupRelationSnapshot relation;
    relation.groupId      = AllocateGroupId(topicGroupId);
    relation.topicGroupId = topicGroupId;
    relation.hostActorId  = hostActorId;
    relation.otherActorId = otherActorId;
    relation.command      = kind_.command;

    relationsByGroupId_.insert_or_assign(relation.groupId, relation);
    groupIdsByActorId_.insert_or_assign(hostActorId, relation.groupId);
    groupIdsByActorId_.insert_or_assign(otherActorId, relation.groupId);

    return { WorldGroupRelationError::None, relation };
}

std::optional<WorldGroupRelationSnapshot> WorldGroupRelationManager::Get(
    std::uint32_t actorId) const
{
    auto foundGroupId = groupIdsByActorId_.find(actorId);
    if (foundGroupId == groupIdsByActorId_.end())
    {
        return std::nullopt;
    }

    return GetById(foundGroupId->second);
}

std::optional<WorldGroupRelationSnapshot> WorldGroupRelationManager::GetById(
    std::uint64_t groupId) const
{
    auto found = relationsByGroupId_.find(groupId);
    if (found == relationsByGroupId_.end())
    {
        return std::nullopt;
    }

    return found->second;
}

std::vector<WorldGroupRelationSnapshot> WorldGroupRelationManager::GetByTopic(
    std::uint64_t topicGroupId) const
{
    std::vector<WorldGroupRelationSnapshot> relations;
    for (const auto& entry : relationsByGroupId_)
    {
        if (entry.second.topicGroupId == topicGroupId)
        {
            relations.push_back(entry.second);
        }
    }
    return relations;
}

bool WorldGroupRelationManager::Accept(std::uint64_t groupId)
{
    const auto found = relationsByGroupId_.find(groupId);
    if (found == relationsByGroupId_.end() || found->second.accepted)
    {
        return false;
    }
    found->second.accepted = true;
    found->second.command  = kInactiveTradeInvitationVariation;
    return true;
}

bool WorldGroupRelationManager::Delete(std::uint64_t groupId)
{
    auto found = relationsByGroupId_.find(groupId);
    if (found == relationsByGroupId_.end())
    {
        return false;
    }

    groupIdsByActorId_.erase(found->second.hostActorId);
    groupIdsByActorId_.erase(found->second.otherActorId);
    relationsByGroupId_.erase(found);
    return true;
}

std::size_t WorldGroupRelationManager::Count() const
{
    return relationsByGroupId_.size();
}

WorldGroupRelationCache WorldGroupRelationManager::BuildCache(
    std::uint32_t                        playerActorId,
    std::uint32_t                        locationCode,
    const WorldGroupRelationSnapshot&    relation,
    const WorldGroupRelationMemberState& host,
    const WorldGroupRelationMemberState& other) const
{
    WorldGroupRelationCache cache;
    cache.roster.playerActorId       = playerActorId;
    cache.roster.locationCode        = locationCode;
    cache.roster.sequenceId          = 0;
    cache.roster.group.groupId       = relation.groupId;
    cache.roster.group.typeId        = kind_.groupType;
    cache.roster.group.localizedName = -1;
    cache.roster.group.groupName     = "";
    cache.roster.group.memberCount   = 2;
    cache.roster.members             = {
        protocol::map::GroupMember{ host.actorId, -1, 0, false, host.isOnline, host.name },
        protocol::map::GroupMember{ other.actorId, -1, 0, false, other.isOnline, other.name }
    };

    cache.initWorkValues.push_back(protocol::map::MakeGroupWorkUInt64(
        hash::MurmurHash2("work._globalTemp.host"),
        (static_cast<std::uint64_t>(relation.hostActorId) << 32) | kGroupRelationHostLowBits));
    cache.initWorkValues.push_back(protocol::map::MakeGroupWorkUInt32(
        hash::MurmurHash2("work._globalTemp.variableCommand"),
        relation.command));
    return cache;
}

std::uint64_t WorldGroupRelationManager::AllocateGroupId(std::uint64_t topicGroupId)
{
    // The relation id must not collide with a live relation or with its own topic group.
    std::uint64_t groupId = groupIdAllocator_->Allocate();
    while (groupId == topicGroupId || relationsByGroupId_.contains(groupId))
    {
        groupId = groupIdAllocator_->Allocate();
    }

    return groupId;
}

} // namespace bahamut::world
