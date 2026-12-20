#include "mob/mob_registry.h"

namespace bahamut::map
{

MobState& MobRegistry::GetOrCreate(const std::uint32_t actorId)
{
    auto [iter, inserted] = mobs_.try_emplace(actorId);
    if (inserted)
    {
        iter->second.actorId                = actorId;
        iter->second.registrationGeneration = nextRegistrationGeneration_++;
    }
    return iter->second;
}

const MobState* MobRegistry::Get(const std::uint32_t actorId) const
{
    const auto found = mobs_.find(actorId);
    return found != mobs_.end() ? &found->second : nullptr;
}

MobState* MobRegistry::Find(const std::uint32_t actorId)
{
    const auto found = mobs_.find(actorId);
    return found != mobs_.end() ? &found->second : nullptr;
}

void MobRegistry::Remove(const std::uint32_t actorId)
{
    mobs_.erase(actorId);
}

std::vector<std::uint32_t> MobRegistry::MobIds() const
{
    std::vector<std::uint32_t> ids;
    ids.reserve(mobs_.size());
    for (const auto& entry : mobs_)
    {
        ids.push_back(entry.first);
    }
    return ids;
}

std::size_t MobRegistry::Size() const
{
    return mobs_.size();
}

} // namespace bahamut::map
