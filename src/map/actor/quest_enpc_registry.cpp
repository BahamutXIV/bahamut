#include "quest_enpc_registry.h"

#include <utility>
#include <vector>

namespace bahamut::map
{

void QuestEnpcRegistry::Register(QuestEnpcRegistryEntry entry)
{
    const std::uint32_t key = entry.actorClassId;
    auto                it  = entries_.find(key);
    if (it == entries_.end())
    {
        entries_.emplace(key, std::move(entry));
        return;
    }
    std::vector<std::string> merged;
    if (!it->second.uniqueId.empty() && it->second.uniqueId != entry.uniqueId)
    {
        merged.push_back(std::move(it->second.uniqueId));
    }
    for (std::string& alt : it->second.altUniqueIds)
    {
        if (alt != entry.uniqueId)
        {
            merged.push_back(std::move(alt));
        }
    }
    for (std::string& carried : merged)
    {
        bool present = false;
        for (const std::string& alt : entry.altUniqueIds)
        {
            if (alt == carried)
            {
                present = true;
                break;
            }
        }
        if (!present)
        {
            entry.altUniqueIds.push_back(std::move(carried));
        }
    }
    it->second = std::move(entry);
}

const QuestEnpcRegistryEntry* QuestEnpcRegistry::Lookup(std::uint32_t actorClassId) const
{
    auto it = entries_.find(actorClassId);
    if (it == entries_.end())
    {
        return nullptr;
    }
    return &it->second;
}

std::size_t QuestEnpcRegistry::Size() const
{
    return entries_.size();
}

#include "quest_enpc_registry_data.inc"

QuestEnpcRegistry MakeStarterQuestEnpcRegistry()
{
    QuestEnpcRegistry registry;
    for (QuestEnpcRegistryEntry& entry : detail::MakeStarterQuestEnpcRegistryEntries())
    {
        registry.Register(std::move(entry));
    }
    return registry;
}

} // namespace bahamut::map
