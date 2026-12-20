#include "actor/updatable_registry.h"

namespace bahamut::map
{

UpdatableEntity& UpdatableRegistry::GetOrCreate(const std::uint32_t actorId)
{
    return entities_[actorId];
}

UpdatableEntity* UpdatableRegistry::Get(const std::uint32_t actorId)
{
    const auto found = entities_.find(actorId);
    return found != entities_.end() ? &found->second : nullptr;
}

const UpdatableEntity* UpdatableRegistry::Get(const std::uint32_t actorId) const
{
    const auto found = entities_.find(actorId);
    return found != entities_.end() ? &found->second : nullptr;
}

void UpdatableRegistry::Remove(const std::uint32_t actorId)
{
    entities_.erase(actorId);
}

std::vector<std::uint32_t> UpdatableRegistry::UpdatableIds() const
{
    std::vector<std::uint32_t> ids;
    ids.reserve(entities_.size());
    for (const auto& entry : entities_)
    {
        ids.push_back(entry.first);
    }
    return ids;
}

std::size_t UpdatableRegistry::Size() const
{
    return entities_.size();
}

} // namespace bahamut::map
