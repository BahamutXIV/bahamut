#pragma once

#include "actor/script/script_actor_spawn.h"
#include "data/open_world_coffers.h"
#include "zone/zone_registry.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::map::data
{

// 1200161 and its appearance are unbound for PublicTreasureBox
// (xivl-client-scripts:docs/keyed-treasure-box-registration.md).
inline constexpr std::uint32_t kOpenWorldCofferActorClassId = 1200161;
// Selected leaf (xivl-client-scripts:docs/keyed-treasure-box-registration.md).
inline constexpr std::string_view kOpenWorldCofferClassPath = "/Chara/Npc/Object/TreasureBox/PublicTreasureBox";

// Allocates normal public script actor numbers after the existing roster.
[[nodiscard]] std::vector<ScriptActorSpawnDefinition> BuildOpenWorldCofferActors(
    std::span<const OpenWorldCoffer>            coffers,
    const ZoneRegistry&                         zones,
    std::span<const ScriptActorSpawnDefinition> existing,
    const CharacterAppearance&                  appearance,
    const ActorEventConditions&                 eventConditions = {});

} // namespace bahamut::map::data
