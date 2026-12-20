#pragma once

#include "actor/actor_event_conditions.h"
#include "protocol/sub_packet.h"

#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace bahamut::map
{

enum class SpawnPlanError
{
    None,
    PacketBuildFailed
};

template <typename EntryKind>
struct SpawnPlanEntry
{
    using Kind = EntryKind;

    Kind                               kind{};
    std::optional<protocol::SubPacket> packet;

    [[nodiscard]] bool HasPacket() const
    {
        return packet.has_value();
    }
};

// Entries of actors that register event conditions also carry the condition.
template <typename EntryKind>
struct ConditionSpawnPlanEntry : SpawnPlanEntry<EntryKind>
{
    ActorEventConditionEntryKind actorEventConditionKind =
        ActorEventConditionEntryKind::SetTalkEventConditionPacket;
    std::string conditionName;
};

template <typename Entry>
struct SpawnPlan
{
    SpawnPlanError     error = SpawnPlanError::None;
    std::vector<Entry> entries;

    [[nodiscard]] bool Succeeded() const
    {
        return error == SpawnPlanError::None;
    }
};

// A plan that fails keeps no partial entries.
template <typename Entry>
bool FailSpawnPlan(SpawnPlan<Entry>& plan)
{
    plan.entries.clear();
    plan.error = SpawnPlanError::PacketBuildFailed;
    return false;
}

template <typename Entry>
[[nodiscard]] bool AddSpawnPacketEntry(
    SpawnPlan<Entry>&                  plan,
    typename Entry::Kind               kind,
    std::optional<protocol::SubPacket> packet)
{
    if (!packet.has_value())
    {
        return FailSpawnPlan(plan);
    }

    Entry entry;
    entry.kind   = kind;
    entry.packet = std::move(packet);
    plan.entries.push_back(std::move(entry));
    return true;
}

// Appends one entry of the given kind per event condition packet.
template <typename Entry>
[[nodiscard]] bool AddEventConditionSpawnEntries(
    SpawnPlan<Entry>&                    plan,
    typename Entry::Kind                 kind,
    const ActorEventConditionPacketPlan& conditionPlan)
{
    if (!conditionPlan.Succeeded())
    {
        return FailSpawnPlan(plan);
    }

    for (const ActorEventConditionEntry& conditionEntry : conditionPlan.entries)
    {
        if (!conditionEntry.packet.has_value())
        {
            return FailSpawnPlan(plan);
        }

        Entry entry;
        entry.kind   = kind;
        entry.packet = conditionEntry.packet;
        if constexpr (std::is_same_v<Entry, ConditionSpawnPlanEntry<typename Entry::Kind>>)
        {
            entry.actorEventConditionKind = conditionEntry.kind;
            entry.conditionName           = conditionEntry.conditionName;
        }
        plan.entries.push_back(std::move(entry));
    }

    return true;
}

} // namespace bahamut::map
