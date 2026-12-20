#include "map_runtime.h"

#include "actor/character_persistence.h"
#include "actor/system_actor_spawn.h"
#include "hash/murmur2.h"
#include "map_runtime_internal.h"
#include "map_runtime_inventory.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/game/s2c/0x0193_set_control_state.h"
#include "protocol/game/s2c/game_message_variants.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>
#include <span>
#include <string_view>
#include <variant>
#include <vector>

namespace bahamut::map
{

using runtime_detail::AppendUniqueActorId;

namespace
{

// The isle directors, whose synchronized work fields drive the duty timer.
constexpr std::string_view kSkirmishDirectorPrefix = "Quest/QuestDirectorNMRush";
// xivl-client-scripts:docs/nmrush-guide-director-contract.md, "Native update scalar".
constexpr std::uint8_t kSkirmishTimerSubOp = 0x16;
// "Your inventory is full." (scripts/enum/game_message.lua INVENTORY_FULL).
constexpr std::uint16_t kInventoryFullTextId = 60022;

std::optional<std::uint32_t> skirmishArgument(const lua::LuaHandleValue& value)
{
    const auto* number = std::get_if<double>(&value.value);
    if (number == nullptr || !std::isfinite(*number) || *number < 0 || *number > 4294967295.0 ||
        std::floor(*number) != *number)
    {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(*number);
}

} // namespace

bool MapRuntime::IsSkirmishEnemy(const MobState& mob) const
{
    const MapSession*          owner = mob.owningSessionId != 0U ? sessions_.GetSession(mob.owningSessionId) : nullptr;
    const MapContentAreaState* area  = owner != nullptr ? FindContentArea(*owner, mob.owningContentAreaId) : nullptr;
    return area != nullptr && !area->isFinished && area->directorPath.rfind(kSkirmishDirectorPrefix, 0) == 0;
}

void MapRuntime::PublishSkirmishTimer(MapSession& session, const std::uint64_t nowSeconds)
{
    if (!session.character)
    {
        return;
    }
    const std::uint64_t endpoint = session.character->timers.GetValue(CharacterTimerSlot::Skirmish);
    if (endpoint <= nowSeconds)
    {
        return;
    }
    if (auto timer = protocol::map::BuildSetControlStatePacket(session.ActorId(), kSkirmishTimerSubOp, static_cast<std::uint32_t>(endpoint - nowSeconds), static_cast<std::uint32_t>(nowSeconds)))
    {
        AppendPendingSessionSends(session.sessionId, { *timer });
    }
}

std::optional<lua::LuaHandleValue> MapRuntime::HandleSkirmishMethod(
    MapSession&                                session,
    const std::string_view                     method,
    const std::span<const lua::LuaHandleValue> arguments,
    const std::uint64_t                        nowSeconds)
{
    using Value = lua::LuaHandleValue;
    // Only the owner's content hook drives the run.
    const auto area = std::find_if(session.contentAreas.begin(), session.contentAreas.end(), [](const MapContentAreaState& candidate)
                                   {
                                       return !candidate.isFinished && candidate.directorPath.rfind(kSkirmishDirectorPrefix, 0) == 0;
                                   });
    if (!session.character || area == session.contentAreas.end())
    {
        return Value(false);
    }
    // The owner, then every admitted member still bound to the run.
    std::vector<MapSession*> entrants{ &session };
    for (const MapContentParticipant& participant : area->participants)
    {
        MapSession* member = sessions_.GetSession(participant.sessionId);
        if (member != nullptr && member->character && member->registrationGeneration == participant.registrationGeneration &&
            ResolveParticipantArea(*member, false) == &*area)
        {
            entrants.push_back(member);
        }
    }

    if (method == "syncSkirmishDirector" && arguments.size() == 2)
    {
        const auto limitTime    = skirmishArgument(arguments[0]);
        const auto directNumber = skirmishArgument(arguments[1]);
        if (!limitTime || !directNumber || *directNumber > 3)
        {
            return Value(false);
        }
        // QuestDirectorNMRush initialization tags limitTime as "time" and directNumber as "direct".
        using namespace protocol::map;
        const std::array<SetActorPropertyValue, 1> time{ MakeSetActorPropertyUInt32(hash::MurmurHash2("work.limitTime"), *limitTime) };
        const std::array<SetActorPropertyValue, 1> direct{ MakeSetActorPropertyByte(hash::MurmurHash2("work.directNumber"), static_cast<std::uint8_t>(*directNumber)) };
        auto                                       timePacket   = BuildSetActorPropertyValuesPacket(area->directorActorId, "work/time", time);
        auto                                       directPacket = BuildSetActorPropertyValuesPacket(area->directorActorId, "work/direct", direct);
        if (!timePacket || !directPacket)
        {
            return Value(false);
        }
        // A client still loading spawns the director after these sends, so the
        // answer is false until every entrant has finished its zone-in.
        bool arrived = true;
        for (MapSession* entrant : entrants)
        {
            AppendPendingSessionSends(entrant->sessionId, { *timePacket, *directPacket });
            arrived = arrived && (entrant->zoneInComplete || entrant->isLinkDead);
        }
        return Value(arrived);
    }

    if (method == "settleSkirmish" && arguments.size() == 3)
    {
        const auto lockoutSeconds = skirmishArgument(arguments[0]);
        const auto recipientId    = skirmishArgument(arguments[1]);
        const auto itemId         = skirmishArgument(arguments[2]);
        if (!lockoutSeconds || !recipientId || !itemId || nowSeconds + *lockoutSeconds > 0xfffffffeULL)
        {
            return Value(false);
        }
        const auto endpoint = static_cast<std::uint32_t>(nowSeconds + *lockoutSeconds);
        // The owner and every member ever admitted, so leaving early or going
        // offline escapes no outcome.
        std::vector<std::uint32_t> lockedIds{ session.ActorId() };
        for (const std::uint32_t characterId : area->admittedCharacterIds)
        {
            static_cast<void>(AppendUniqueActorId(lockedIds, characterId));
        }
        bool settled = true;
        for (const std::uint32_t characterId : lockedIds)
        {
            // The timer column survives relog and restart and needs no live session.
            if (!SaveCharacterSkirmishTimer(characterId, endpoint).Succeeded())
            {
                settled = false;
                continue;
            }
            // The session copy gates the next entry.
            if (MapSession* holder = sessions_.FindSessionByCharacterId(characterId); holder != nullptr && holder->character)
            {
                std::uint32_t& slot = holder->character->timers.values[static_cast<std::size_t>(CharacterTimerSlot::Skirmish)];
                slot                = std::max(slot, endpoint);
                PublishSkirmishTimer(*holder, nowSeconds);
            }
        }
        if (*itemId == 0)
        {
            return Value(settled);
        }
        // The reward goes only to an entrant of this run: the content's pick,
        // then the other standing entrants in random order when a bag is full.
        const auto recipient = std::find_if(entrants.begin(), entrants.end(), [&](const MapSession* entrant)
                                            {
                                                return entrant->ActorId() == *recipientId;
                                            });
        if (recipient == entrants.end())
        {
            return Value(false);
        }
        const std::uint64_t      instanceId = ContentInstanceIdOf(*area);
        std::vector<MapSession*> candidates;
        for (MapSession* entrant : entrants)
        {
            if (entrant != *recipient && !entrant->IsKO() && entrant->character->currentContentInstanceId == instanceId)
            {
                candidates.push_back(entrant);
            }
        }
        static thread_local std::mt19937 generator(std::random_device{}());
        std::shuffle(candidates.begin(), candidates.end(), generator);
        candidates.insert(candidates.begin(), *recipient);
        for (MapSession* candidate : candidates)
        {
            EventRuntimeResult granted = Inventory().ItemPackageAddItem(candidate->sessionId, candidate->ActorId(), kCharacterItemPackageNormal, *itemId, 1, 1);
            if (granted.Succeeded())
            {
                AppendPendingSessionSends(candidate->sessionId, std::move(granted.clientSends));
                return Value(settled);
            }
            if (granted.error != EventRuntimeError::InventoryFull)
            {
                return Value(false);
            }
        }
        // No entrant can hold it, so the weapon is lost. Each one is told why.
        for (MapSession* candidate : candidates)
        {
            if (auto full = protocol::map::BuildGameMessageWithoutActorPacket(kWorldMasterActorId, kWorldMasterActorId, kInventoryFullTextId, protocol::map::kMessageTypeSystem))
            {
                AppendPendingSessionSends(candidate->sessionId, { *full });
            }
        }
        return Value(settled);
    }

    return Value(false);
}

} // namespace bahamut::map
