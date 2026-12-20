#include "map_runtime.h"

#include "map_runtime_internal.h"

#include <cstdint>
#include <vector>

namespace bahamut::map
{

namespace
{

// DESIGN: no retail value; seeds the ally's hate on a picked foe.
inline constexpr double kAllyAssistEnmity = 30.0;

[[nodiscard]] bool isFightingMob(const MobState& mob)
{
    return mob.currentAIState == MobAIState::Aggro || mob.currentAIState == MobAIState::Engaged;
}

} // namespace

void MapRuntime::StepAllyAssist(MobState& state)
{
    if (!state.assistsPlayers || IsMobEnemyToPlayer(state) || state.IsKO() || state.Hp() == 0U ||
        !state.isAttackable || state.currentAIState == MobAIState::Dead || state.owningContentAreaId == 0U)
    {
        return;
    }
    const std::uint32_t        ownerId = FindContentAreaOwnerSessionId(state.actorId);
    const MapSession*          owner   = ownerId == 0U ? nullptr : sessions_.GetSession(ownerId);
    const MapContentAreaState* area    = owner == nullptr ? nullptr : FindContentArea(*owner, state.owningContentAreaId);
    if (area == nullptr)
    {
        return;
    }

    const std::uint64_t instanceId = ContentInstanceIdOf(*area);

    struct Fighter
    {
        std::uint32_t actorId  = 0U;
        std::uint32_t targetId = 0U;
    };

    std::vector<Fighter> party;
    for (const std::uint32_t sessionId : sessions_.SessionIds())
    {
        const MapSession* player = sessions_.GetSession(sessionId);
        if (player != nullptr && player->character.has_value() &&
            player->character->currentContentInstanceId == instanceId &&
            player->playerState == PlayerLifeState::Normal && player->Hp() > 0U)
        {
            party.push_back({ player->character->id, player->attackTarget });
        }
    }
    if (party.empty())
    {
        return;
    }

    const auto hatesParty = [&party](const MobState& foe)
    {
        for (const Fighter& member : party)
        {
            if (foe.enmity.EnmityForEntity(member.actorId).has_value())
            {
                return true;
            }
        }
        return false;
    };

    // Scans every mob against the party; a duty's party and mob count stay small.
    std::uint32_t pick       = 0U;
    bool          pickTarget = false;
    for (const std::uint32_t mobId : mobs_.MobIds())
    {
        const MobState* foe = mobs_.Get(mobId);
        if (foe == nullptr || mobId == state.actorId || !IsMobEnemyToPlayer(*foe) || foe->IsKO() ||
            foe->Hp() == 0U || foe->currentAIState == MobAIState::Dead || !foe->isAttackable ||
            foe->zoneId != state.zoneId || foe->owningSessionId != state.owningSessionId ||
            foe->owningContentAreaId != state.owningContentAreaId)
        {
            continue;
        }
        const bool hated = hatesParty(*foe);
        if (!hated)
        {
            // Only a foe a player has already pulled is fair game.
            state.enmity.RemoveEntity(mobId);
            continue;
        }
        if (!isFightingMob(*foe))
        {
            continue;
        }
        bool targeted = false;
        for (const Fighter& member : party)
        {
            targeted = targeted || member.targetId == mobId;
        }
        if (pick == 0U || (targeted && !pickTarget))
        {
            pick       = mobId;
            pickTarget = targeted;
        }
    }

    if (pick != 0U && state.enmity.Size() == 0U)
    {
        state.enmity.AddEnmity(pick, kAllyAssistEnmity);
        state.scriptEngaged = true;
    }
}

void MapRuntime::RehomeAlly(MobState& state, const bool fought)
{
    if (state.currentAIState == MobAIState::Dead || state.IsKO())
    {
        return;
    }
    if (!fought && !isFightingMob(state) && state.enmity.Size() == 0U)
    {
        return;
    }
    state.homePosition = state.position;
    if (state.currentAIState == MobAIState::Returning)
    {
        state.currentAIState = MobAIState::Idle;
    }
}

} // namespace bahamut::map
