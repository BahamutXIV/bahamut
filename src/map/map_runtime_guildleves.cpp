#include "map_runtime.h"

#include "actor/character_session_owner.h"
#include "actor/system_actor_spawn.h"
#include "crafting/synthesis_persistence.h"
#include "data/datasets/guildleves/dataset.h"
#include "data/datasets/zones/mobs/dataset.h"
#include "director/director_spawn.h"
#include "guildleve_journal.h"
#include "guildleve_publisher_data.h"
#include "hash/murmur2.h"
#include "inventory/guildleve_items.h"
#include "inventory/item_persistence.h"
#include "log/log.h"
#include "map_runtime_internal.h"
#include "map_runtime_inventory.h"
#include "map_settings.h"
#include "parameter_data.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/s2c/0x0133_user_data.h"
#include "protocol/game/s2c/0x0143_delete_group.h"
#include "protocol/game/support/lua_params.h"
#include "quest_journal.h"
#include "utils/charutils.h"
#include "utils/mobutils.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace bahamut::map
{

[[nodiscard]] MapDirectorState* FindGuildleveDirector(
    MapSession&   session,
    std::uint32_t actorId)
{
    MapDirectorState* director = FindDirector(session, actorId);
    return director != nullptr && director->isOwned && director->guildleve.has_value()
               ? director
               : nullptr;
}

[[nodiscard]] const MapDirectorState* FindGuildleveDirector(
    const MapSession& session,
    std::uint32_t     actorId)
{
    // The lookup itself does not mutate the session.
    return FindGuildleveDirector(const_cast<MapSession&>(session), actorId);
}

[[nodiscard]] CharacterRegionalGuildleve* FindRegionalGuildleve(
    MapSession&   session,
    std::uint16_t guildleveId)
{
    if (!session.character.has_value())
    {
        return nullptr;
    }
    const auto found = std::find_if(
        session.character->regionalGuildleves.begin(),
        session.character->regionalGuildleves.end(),
        [guildleveId](const CharacterRegionalGuildleve& entry)
        {
            return entry.guildleveId == guildleveId;
        });
    return found == session.character->regionalGuildleves.end()
               ? nullptr
               : &*found;
}

[[nodiscard]] const MapContentAreaState* FindOwnedGuildleveContentArea(
    const MapSession& session, std::uint32_t zoneId)
{
    if (!session.character)
    {
        return nullptr;
    }
    for (const auto& area : session.contentAreas)
    {
        if (area.isFinished || area.guildleveId == 0 || area.guildleveAttemptCount == 0 ||
            area.ownerSessionId != session.sessionId || area.registrationGeneration == 0 ||
            area.parentZoneId != zoneId || !CharacterInContentScope(session, area))
        {
            continue;
        }
        const auto master  = std::find_if(session.directors.begin(), session.directors.end(), [&](const auto& director)
                                          {
                                             return director.actorId == area.guildleveDirectorActorId && director.isOwned && director.isStarted &&
                                                    director.registrationGeneration != 0 && director.guildleve &&
                                                    director.guildleve->guildleveId == area.guildleveId && director.guildleve->attemptCount == area.guildleveAttemptCount;
                                          });
        const auto journal = std::find_if(session.character->regionalGuildleves.begin(), session.character->regionalGuildleves.end(), [&](const auto& entry)
                                          {
                                              return entry.guildleveId == area.guildleveId && entry.attemptCount == area.guildleveAttemptCount;
                                          });
        if (master != session.directors.end() && journal != session.character->regionalGuildleves.end())
        {
            return &area;
        }
    }
    return nullptr;
}

[[nodiscard]] bool CharacterInContentScope(
    const MapSession&          session,
    const MapContentAreaState& contentArea)
{
    if (!session.character.has_value())
    {
        return false;
    }
    const CharacterCore& character = *session.character;
    if (contentArea.inPlace)
    {
        const auto& link = session.contentParticipation;
        return !character.currentPrivateArea.has_value() && character.currentContentInstanceId == 0 &&
               character.currentZoneId == contentArea.parentZoneId &&
               (contentArea.ownerSessionId == session.sessionId ||
                (link.has_value() && link->ownerSessionId == contentArea.ownerSessionId &&
                 link->contentAreaId == contentArea.contentAreaId));
    }
    return character.currentContentInstanceId == ContentInstanceIdOf(contentArea) &&
           character.currentPrivateArea == contentArea.areaName &&
           character.currentPrivateAreaType == contentArea.privateAreaType;
}

namespace
{

// An empty field retains the run for at most five minutes.
constexpr std::uint64_t kGuildleveReconnectGraceMillis = 5 * 60 * 1000;
// Message 50081 reports the star level a run was lowered to.
constexpr std::uint16_t kGuildleveDifficultyLoweredTextId = 50081;

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue>
BuildGuildleveInfoValues(const MapDirectorState::Guildleve& guildleve)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(12);
    for (std::size_t index = 0; index < guildleve.aimNum.size(); ++index)
    {
        values.push_back(protocol::map::MakeSetActorPropertyByte(
            protocol::map::kGuildleveAimNumProperties[index],
            guildleve.aimNum[index]));
        values.push_back(protocol::map::MakeSetActorPropertyByte(
            protocol::map::kGuildleveAimNumNowProperties[index],
            guildleve.aimNumNow[index]));
        values.push_back(protocol::map::MakeSetActorPropertyByte(
            protocol::map::kGuildleveUiStateProperties[index],
            guildleve.uiState[index]));
    }
    return values;
}

// Counts and row states travel together, since a row redraws on a change to either.
[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue>
AdvanceGuildleveRows(MapDirectorState::Guildleve& guildleve, const std::array<std::uint8_t, 4>& counts)
{
    const auto previousCount = guildleve.aimNumNow;
    const auto previousState = guildleve.uiState;
    guildleve.SetAimNumNow(counts);
    std::vector<protocol::map::SetActorPropertyValue> values;
    for (std::size_t slot = 0; slot < counts.size(); ++slot)
    {
        if (previousCount[slot] == guildleve.aimNumNow[slot] && previousState[slot] == guildleve.uiState[slot])
        {
            continue;
        }
        values.push_back(protocol::map::MakeSetActorPropertyByte(protocol::map::kGuildleveAimNumNowProperties[slot], guildleve.aimNumNow[slot]));
        if (guildleve.uiState[slot] != 0)
        {
            values.push_back(protocol::map::MakeSetActorPropertyByte(protocol::map::kGuildleveUiStateProperties[slot], guildleve.uiState[slot]));
        }
    }
    return values;
}

// The Detect count and the Survive clock behind row 5.
// xivl-client-scripts:docs/content-director-ui-contracts.md, Detect and Survive row 5.
constexpr std::string_view kGuildleveWorkInfoTarget = "work/info";

[[nodiscard]] protocol::map::SetActorPropertyValue DetectNumberValue(std::uint8_t number)
{
    return protocol::map::MakeSetActorPropertyByte(hash::MurmurHash2("work.detectNumber"), number);
}

// xivl-client-scripts:docs/guildleve-objective-rows-by-director.md, Row 5.
[[nodiscard]] protocol::map::SetActorPropertyValue SearchNumberValue(std::uint8_t number)
{
    return protocol::map::MakeSetActorPropertyByte(hash::MurmurHash2("work.searchNumber"), number);
}

// xivl-client-scripts:docs/guildleve-objective-rows-by-director.md, Escort row 4.
[[nodiscard]] protocol::map::SetActorPropertyValue NpcHpValue(std::uint8_t percent)
{
    return protocol::map::MakeSetActorPropertyByte(hash::MurmurHash2("work.npcHP"), percent);
}

[[nodiscard]] std::array<protocol::map::SetActorPropertyValue, 2> RoundCountValues(const MapDirectorState::Guildleve::RoundCount& count)
{
    return { protocol::map::MakeSetActorPropertyByte(hash::MurmurHash2("work.roundNumber"), count.passed),
             protocol::map::MakeSetActorPropertyByte(hash::MurmurHash2("work.roundNumberMax"), count.total) };
}

[[nodiscard]] std::array<protocol::map::SetActorPropertyValue, 3>
DefenseClockValues(const MapDirectorState::Guildleve::DefenseClock& clock)
{
    return { protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("work.surviveTime"), clock.seconds),
             protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("work.surviveStartTime"), clock.startOffset),
             protocol::map::MakeSetActorPropertyByte(hash::MurmurHash2("work.surviveStop"), clock.stopped ? 1 : 0) };
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue>
BuildGuildleveWorkInfoValues(const MapDirectorState::Guildleve& guildleve)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    if (guildleve.detectNumber)
    {
        values.push_back(DetectNumberValue(*guildleve.detectNumber));
    }
    if (guildleve.searchNumber)
    {
        values.push_back(SearchNumberValue(*guildleve.searchNumber));
    }
    if (guildleve.npcHp)
    {
        values.push_back(NpcHpValue(*guildleve.npcHp));
    }
    if (guildleve.roundCount)
    {
        const auto round = RoundCountValues(*guildleve.roundCount);
        values.insert(values.end(), round.begin(), round.end());
    }
    if (guildleve.defenseClock)
    {
        const auto clock = DefenseClockValues(*guildleve.defenseClock);
        values.insert(values.end(), clock.begin(), clock.end());
    }
    return values;
}

// A kill row names its enemy on any Director. An item row needs the Gather or Orb Director,
// which label rows from the catalog item columns. A point row needs HarvestFindPoint, which labels it
// from the sheet's word text.
[[nodiscard]] bool ShowsGuildleveRow(const MapLuaGuildleveDefinition& definition, std::size_t slot)
{
    using Mode                                   = data::guildleves::ObjectiveMode;
    const auto&                        placement = *definition.catalog.placement;
    const auto&                        catalog   = definition.catalog;
    const std::array<std::uint32_t, 4> items{ catalog.item1, catalog.item2, catalog.item3, catalog.item4 };
    const std::array<std::uint32_t, 4> mobs{ catalog.mob1, catalog.mob2, catalog.mob3, catalog.mob4 };
    const bool                         itemRow = items[slot] != 0 && (definition.directorPath == "Guildleve/PrivateGLBattleGatherNormal" ||
                                                                      definition.directorPath == "Guildleve/PrivateGLBattleOrbNormal");
    // Both classes are inferred from the rows era video shows.
    // SweepEpicInTime row 4 is the item. SweepEscort row 4 is the ally's HP bar.
    if (definition.directorPath == "Guildleve/PrivateGLBattleSweepEpicInTime")
    {
        return slot == 3;
    }
    if (slot == 3 && definition.directorPath == "Guildleve/PrivateGLBattleSweepEscort")
    {
        return true;
    }
    switch (placement.objectiveMode)
    {
        case Mode::KillAll:
            return !data::guildleves::IsPointAim(placement, slot) && !data::guildleves::IsAllyAim(placement, slot);
        case Mode::KillAndCollect:
            return mobs[slot] != 0;
        case Mode::KillForItems:
        case Mode::Collect:
        case Mode::GatherItems:
            return itemRow;
        case Mode::GatherPoints:
            return definition.directorPath == "Guildleve/PrivateGLHarvestFindPoint";
        default:
            return false;
    }
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue>
BuildGuildleveMarkerValues(const MapDirectorState::Guildleve& guildleve)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(9);
    for (std::size_t index = 0; index < guildleve.markers.size(); ++index)
    {
        const CharacterPosition& marker = guildleve.markers[index];
        values.push_back(protocol::map::MakeSetActorPropertyFloat32(
            protocol::map::kGuildleveMarkerProperties[index][0],
            static_cast<float>(marker.x)));
        values.push_back(protocol::map::MakeSetActorPropertyFloat32(
            protocol::map::kGuildleveMarkerProperties[index][1],
            static_cast<float>(marker.y)));
        values.push_back(protocol::map::MakeSetActorPropertyFloat32(
            protocol::map::kGuildleveMarkerProperties[index][2],
            static_cast<float>(marker.z)));
    }
    return values;
}

struct GuildleveWorkGroup
{
    std::string_view                     target;
    protocol::map::SetActorPropertyValue value;
};

// The client raises its start notice only from the start target. A running clock leads the
// signal so a finish lands while startTime is positive, and a cleared clock trails it.
// xivl-client-scripts:docs/content-director-ui-contracts.md, Guildleve and request directors.
[[nodiscard]] std::array<GuildleveWorkGroup, 2>
BuildGuildleveSignalGroups(const MapDirectorState::Guildleve& guildleve)
{
    const GuildleveWorkGroup clock  = { protocol::map::kGuildleveStartTarget,
                                        protocol::map::MakeSetActorPropertyUInt32(protocol::map::kGuildleveStartTimeProperty, guildleve.startTime) };
    const GuildleveWorkGroup signal = { protocol::map::kGuildleveSignalTarget,
                                        protocol::map::MakeSetActorPropertyByte(protocol::map::kGuildleveSignalProperty, guildleve.signal) };
    if (guildleve.startTime != 0)
    {
        return { clock, signal };
    }
    return { signal, clock };
}

// A completed attempt saves what the run pays at its current stars and clear time, and keeps
// a lowered difficulty, so every later reward screen and the claim read the same values.
void ApplyGuildleveCompletionReward(
    CharacterRegionalGuildleve& journal, const MapLuaGuildleveEntry& catalog, std::uint32_t difficulty, std::uint32_t elapsedSeconds, std::uint32_t linked)
{
    if (journal.state != CharacterRegionalGuildleve::AttemptState::Completed)
    {
        return;
    }
    const bool fixed  = data::guildleves::HasFixedDifficulty(catalog);
    const auto stars  = fixed ? 0U : std::min<std::uint32_t>(difficulty, journal.difficulty);
    const auto reward = data::guildleves::CompletionReward(catalog, data::guildleves::FindRewardRow(data::guildleves::LoadRewardTable(), journal.guildleveId), static_cast<std::uint8_t>(stars + 1), elapsedSeconds, data::guildleves::RewardShare::Full, linked);
    // A history bonus leve adds its saved percent to the whole reward.
    const auto boosted = [&journal](std::uint32_t value)
    {
        return static_cast<std::uint32_t>(std::min<std::uint64_t>(static_cast<std::uint64_t>(value) * (100U + journal.historyBonus) / 100U, std::numeric_limits<std::uint32_t>::max()));
    };
    journal.difficulty   = static_cast<std::uint8_t>(stars);
    journal.rewardGil    = boosted(reward.TotalGil());
    journal.rewardExp    = boosted(reward.exp);
    journal.clearSeconds = elapsedSeconds;
}

// Members of a run who hold their own attempt of its leve.
[[nodiscard]] std::uint32_t LinkedGuildleveMembers(const MapContentAreaState& area)
{
    return static_cast<std::uint32_t>(std::count_if(area.participants.begin(), area.participants.end(), [](const auto& participant)
                                                    {
                                                        return participant.guildleveAttemptCount != 0;
                                                    }));
}

// True when the member's current event is the leve's camp aetheryte, parent or a gate child.
[[nodiscard]] bool AtGuildleveCamp(const ScriptActorLookup* lookup, const MapSession& member, const MapContentAreaState& area, const MapLuaGuildleveDefinition& definition)
{
    const auto* node = lookup ? lookup->FindByActorId(member.currentEventOwner) : nullptr;
    if (!definition.catalog.placement || !node || !node->spawn.privateAreaName.empty() || node->spawn.zoneId != area.parentZoneId ||
        (node->spawn.classPath != "/Chara/Npc/Object/Aetheryte/AetheryteParent" &&
         node->spawn.classPath != "/Chara/Npc/Object/Aetheryte/AetheryteChild"))
    {
        return false;
    }
    const auto camp = definition.catalog.placement->campOverride.value_or(definition.catalog.aetheryte);
    return node->spawn.actorClassId == camp ||
           std::any_of(AetheryteGatePairs().begin(), AetheryteGatePairs().end(), [camp, node](const auto& pair)
                       {
                           return pair.first == camp && pair.second == node->spawn.actorClassId;
                       });
}

// Message 50023 is the completion notice and takes the leve id.
constexpr std::uint16_t kGuildleveCompletedTextId = 50023;
// Message 50043 reports an obtained objective item: item, quantity, count now and target.
constexpr std::uint16_t kGuildleveItemObtainedTextId = 50043;
// Message 50080 announces a member's leve link to the member and the party.
constexpr std::uint16_t kGuildleveLinkedTextId = 50080;
// Message 25031 reports the gil a player received.
constexpr std::uint16_t kGilReceivedTextId = 25031;
// Message 33931 reports the gil a levequest reward claim paid.
constexpr std::uint16_t kGuildleveClaimGilTextId = 33931;
// A refused reward claim reads 60022 for a full inventory, or 40279 with the item and its
// quality for a unique item already held.
constexpr std::uint16_t kInventoryFullTextId   = 60022;
constexpr std::uint16_t kUniqueItemLimitTextId = 40279;

// Visits every connected participant of a leve area other than its owner.
template <typename Visit>
void ForEachConnectedHelper(
    MapSessionContainer& sessions, const MapContentAreaState& area, const std::uint32_t ownerId, const Visit& visit)
{
    for (const auto& participant : area.participants)
    {
        const auto* member = sessions.GetSession(participant.sessionId);
        if (member && member->character && !member->isLinkDead && participant.sessionId != ownerId &&
            member->registrationGeneration == participant.registrationGeneration)
        {
            visit(participant.sessionId, member->character->id);
        }
    }
}

// Visits the helpers of the unfinished leve area the owner is running.
template <typename Visit>
void ForEachLeveRunHelper(MapSessionContainer& sessions, const MapSession& owner, const Visit& visit)
{
    for (const auto& area : owner.contentAreas)
    {
        if (!area.isFinished && area.guildleveDirectorActorId != 0)
        {
            ForEachConnectedHelper(sessions, area, owner.sessionId, visit);
        }
    }
}

} // namespace

namespace runtime_detail
{

bool AppendDutyGroupRelease(
    const MapSession&                 session,
    const std::uint32_t               directorActorId,
    const std::uint64_t               groupId,
    std::vector<protocol::SubPacket>& packets)
{
    if (!session.character.has_value())
    {
        return true;
    }
    const protocol::map::SetActorPropertyValue clear =
        protocol::map::MakeSetActorPropertyUInt32(hash::MurmurHash2("charaWork.currentContentGroup"), 0);
    auto deleted  = protocol::map::BuildDeleteGroupPacket(directorActorId, groupId);
    auto property = protocol::map::BuildSetActorPropertyValuesPacket(
        session.character->id, "charaWork/currentContentGroup", std::span(&clear, 1));
    if (!deleted || !property)
    {
        return false;
    }
    packets.push_back(std::move(*deleted));
    packets.push_back(std::move(*property));
    return true;
}

bool AppendGuildleveDirectorSync(
    const MapDirectorState&           director,
    std::vector<protocol::SubPacket>& packets)
{
    if (!director.guildleve || director.guildleve->phase != MapDirectorState::Guildleve::Phase::Started)
    {
        return true;
    }
    const auto info    = BuildGuildleveInfoValues(*director.guildleve);
    const auto markers = BuildGuildleveMarkerValues(*director.guildleve);
    const auto build   = [&director, &packets](std::string_view target, std::span<const protocol::map::SetActorPropertyValue> values)
    {
        auto packet = protocol::map::BuildSetActorPropertyValuesPacket(director.actorId, target, values, false, false);
        if (!packet)
        {
            return false;
        }
        packets.push_back(std::move(*packet));
        return true;
    };
    if (!build(protocol::map::kGuildleveInfoTarget, info) || !build(protocol::map::kGuildleveMarkerTarget, markers))
    {
        return false;
    }
    if (const auto rowFive = BuildGuildleveWorkInfoValues(*director.guildleve); !rowFive.empty() && !build(kGuildleveWorkInfoTarget, rowFive))
    {
        return false;
    }
    for (const auto& [target, value] : BuildGuildleveSignalGroups(*director.guildleve))
    {
        if (!build(target, std::span(&value, 1)))
        {
            return false;
        }
    }
    return true;
}

} // namespace runtime_detail

// A resent value changes nothing on the client. A changed count and then the held one make it
// run its row update, which opens a missing tracker. A hidden row is used when there is one.
void MapRuntime::TickGuildleveTrackerRefresh(const std::uint64_t nowMillis)
{
    for (const std::uint32_t sessionId : sessions_.SessionIds())
    {
        MapSession* session = sessions_.GetSession(sessionId);
        if (session == nullptr || session->guildleveTrackerRefreshAtMs == 0U || nowMillis < session->guildleveTrackerRefreshAtMs ||
            !session->zoneInComplete || session->pendingZoneIn || session->needsZoneIn || session->updatesLocked || session->isLinkDead)
        {
            continue;
        }
        session->guildleveTrackerRefreshAtMs = 0U;
        const std::uint32_t zoneId           = ActiveCharacterZoneId(*session);
        for (const MapDirectorState& director : session->directors)
        {
            if (!director.guildleve || director.guildleve->phase != MapDirectorState::Guildleve::Phase::Started ||
                (director.zoneId != 0 && zoneId != 0 && director.zoneId != zoneId))
            {
                continue;
            }
            const auto&       states = director.guildleve->uiState;
            const auto        hidden = std::find(states.begin(), states.end(), std::uint8_t{ 0 });
            const std::size_t slot   = hidden == states.end() ? 0 : static_cast<std::size_t>(hidden - states.begin());
            const auto        held   = director.guildleve->aimNumNow[slot];
            for (const std::uint8_t count : { static_cast<std::uint8_t>(held ^ 1U), held })
            {
                const auto value = protocol::map::MakeSetActorPropertyByte(protocol::map::kGuildleveAimNumNowProperties[slot], count);
                auto       sent  = SetActorPropertyValues(sessionId, director.actorId, protocol::map::kGuildleveInfoTarget, std::span(&value, 1));
                AppendPendingSessionSends(sessionId, std::move(sent.clientSends));
            }
        }
    }
}

bool MapRuntime::ApplyLuaSendGuildleveLine(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    const MapSession* owner = sessions_.GetSession(status.sessionId);
    if (owner == nullptr || !owner->character)
    {
        SetLuaActionFailure(result, status, "missing Guildleve line owner");
        return false;
    }
    std::vector<std::uint8_t> params;
    protocol::game::support::AppendLuaEnd(params);
    const auto lineFor = [&](const std::uint32_t sessionId, const std::uint32_t characterId)
    {
        return SendGameMessage(sessionId, characterId, kWorldMasterActorId, action.textId, protocol::map::kMessageTypeSystem, params);
    };
    if (!AppendLuaActionResult(result, status, lineFor(status.sessionId, owner->character->id), "SendGuildleveLine"))
    {
        return false;
    }
    // CALIBRATION: like the completion notice, every connected area participant gets the line.
    ForEachLeveRunHelper(sessions_, *owner, [&](const std::uint32_t sessionId, const std::uint32_t characterId)
                         {
                             AppendPendingSessionSends(sessionId, lineFor(sessionId, characterId).clientSends);
                         });
    return true;
}

bool MapRuntime::ApplyLuaSendGuildleveAttention(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    const MapSession* owner = sessions_.GetSession(status.sessionId);
    if (owner == nullptr || !owner->character)
    {
        SetLuaActionFailure(result, status, "missing Guildleve attention owner");
        return false;
    }
    std::array<MapLuaRuntimeActionArgument, 5> toast{};
    toast[0].type        = MapLuaRuntimeActionArgumentType::String;
    toast[0].stringValue = "attention";
    toast[1].type        = MapLuaRuntimeActionArgumentType::ActorId;
    toast[1].actorId     = kWorldMasterActorId;
    toast[2].type        = MapLuaRuntimeActionArgumentType::String;
    toast[3].type        = MapLuaRuntimeActionArgumentType::Number;
    toast[3].numberValue = static_cast<double>(action.textId);
    toast[4].type        = MapLuaRuntimeActionArgumentType::Number;
    toast[4].numberValue = static_cast<double>(action.quantity);
    const auto banner    = runtime_detail::EncodeLuaRuntimeActionParams(toast);
    if (!banner)
    {
        SetLuaActionFailure(result, status, "failed to encode Guildleve attention");
        return false;
    }
    // Each participant's packet carries that participant's own character id.
    if (!AppendLuaActionResult(result, status, SendUserData(status.sessionId, *banner), "SendGuildleveAttention"))
    {
        return false;
    }
    // CALIBRATION: every connected area participant gets the toast.
    ForEachLeveRunHelper(sessions_, *owner, [&](const std::uint32_t sessionId, const std::uint32_t)
                         {
                             AppendPendingSessionSends(sessionId, SendUserData(sessionId, *banner).clientSends);
                         });
    return true;
}

bool MapRuntime::JoinLeaderGuildleve(MapSession& member, const bool checkOnly)
{
    // Party warnings are client-visible; admission is server policy.
    // xivl-client-scripts:docs/aetheryte-guildleve-events.md, eventGLStart.
    // A trust never joins a guildleve.
    if (!member.character || member.isClientless || !member.currentParty || member.currentParty->isLocalContentBoundary ||
        member.currentParty->ownerActorId == member.ActorId())
    {
        return false;
    }
    auto*      owner     = sessions_.FindSessionByCharacterId(member.currentParty->ownerActorId);
    const auto confirmed = [this, &member](const MapSession& session)
    {
        const auto held = worldPartySnapshots_.find(session.sessionId);
        return held != worldPartySnapshots_.end() && held->second.mapGeneration == session.registrationGeneration &&
               held->second.worldGeneration == session.worldRegistrationGeneration &&
               held->second.party.groupId == member.currentParty->groupId &&
               held->second.party.ownerActorId == member.currentParty->ownerActorId &&
               held->second.party.memberActorIds == member.currentParty->memberActorIds;
    };
    if (!owner || !owner->character || !confirmed(*owner) || !confirmed(member) ||
        owner->guildleveTerminalSaving || member.guildleveTerminalSaving || member.guildleveRewardSaving || member.guildleveInteractionSaving)
    {
        return false;
    }
    const auto* currentArea = FindOwnedGuildleveContentArea(*owner, member.zoneId);
    auto*       area        = currentArea ? FindContentArea(*owner, currentArea->contentAreaId) : nullptr;
    auto*       master      = area ? FindGuildleveDirector(*owner, area->guildleveDirectorActorId) : nullptr;
    const auto* source      = area ? FindRegionalGuildleve(*owner, area->guildleveId) : nullptr;
    if (!area || !master || !source || !area->warpComplete || area->isFinished ||
        master->guildleve->phase != MapDirectorState::Guildleve::Phase::Started || master->guildleve->pendingTerminalJournal ||
        source->state != CharacterRegionalGuildleve::AttemptState::Active ||
        area->participants.size() + 1 >= kContentMaxPartySizeLimit)
    {
        return false;
    }
    if (ResolveParticipantArea(member) == area)
    {
        return true;
    }
    const auto definition = luaRuntime_ ? luaRuntime_->FindGuildleveDefinition(area->guildleveId) : std::nullopt;
    if (!definition || !AtGuildleveCamp(scriptActorLookup_, member, *area, *definition))
    {
        return false;
    }
    // The camp event is the entry prompt, not a competing duty.
    MapSession copy        = member;
    copy.currentEventOwner = 0;
    copy.currentEventName.clear();
    copy.eventCoroutineWait.reset();
    const bool fieldcraft = definition->catalog.placement->objectiveMode == data::guildleves::ObjectiveMode::GatherItems ||
                            definition->catalog.placement->objectiveMode == data::guildleves::ObjectiveMode::GatherPoints;
    if (EvaluateContentEntrant(copy, member.currentParty->groupId, area->parentZoneId, std::nullopt, 0, false, fieldcraft) != ContentEntrantCheck::Ready ||
        std::any_of(member.directors.begin(), member.directors.end(), [area, master](const auto& director)
                    {
                        return (director.isOwned && director.guildleve) || director.actorId == master->actorId || director.actorId == area->directorActorId;
                    }) ||
        member.directorActorIdAliases.contains(master->actorId) || member.directorActorIdAliases.contains(area->directorActorId))
    {
        return false;
    }
    if (checkOnly)
    {
        return true;
    }
    const bool ownerSaving         = owner->guildleveTerminalSaving;
    owner->guildleveTerminalSaving = true;
    member.guildleveTerminalSaving = true;
    GenericVarScopeExit saveScope{ [owner, &member, ownerSaving]
                                   {
                                       owner->guildleveTerminalSaving = ownerSaving;
                                       member.guildleveTerminalSaving = false;
                                   } };
    // Every member joins as a helper. One holding the same leve links it from the camp menu.
    const auto areaId   = area->contentAreaId;
    const auto masterId = master->actorId;
    RegisterContentParticipants(*owner, areaId, kContentMaxPartySizeLimit, { member.sessionId });
    area                                               = FindContentArea(*owner, areaId);
    area->guildlevePartyGroupId                        = member.currentParty->groupId;
    area->participants.back().guildleveAttemptCount    = 0;
    member.contentParticipation->guildleveId           = area->guildleveId;
    member.contentParticipation->guildleveAttemptCount = 0;
    // A party-scaled battlefield's living enemies follow the grown party.
    if (data::guildleves::PartyScalingPercent(area->guildleveId, data::guildleves::kPartyScalingBaseline + 1).first != 100)
    {
        RescaleGuildleveEnemies(*area, 0);
    }
    MapDirectorState mirror       = *FindGuildleveDirector(*owner, masterId);
    mirror.isParticipantMirror    = true;
    mirror.registrationGeneration = 0;
    member.directors.push_back(std::move(mirror));
    member.RegisterDirector(member.directors.back());
    // Fieldcraft party members reserve each gathering source separately.
    for (const auto& actor : area->spawnedActors)
    {
        if (actor.guildleveGatherSource)
        {
            auto reserved                                    = actor;
            reserved.guildleveGatherSource->attemptCount     = 0;
            reserved.guildleveGatherSource->masterGeneration = member.directors.back().registrationGeneration;
            member.guildleveGatherSources.push_back(std::move(reserved));
        }
    }
    member.guildleveParticipationView = [this, sessionId = member.sessionId, generation = member.registrationGeneration]() -> const MapContentAreaState*
    {
        const auto* participant = sessions_.GetSession(sessionId);
        if (!participant || participant->registrationGeneration != generation)
        {
            return nullptr;
        }
        return ResolveParticipantArea(*participant, false);
    };
    member.guildleveTerminalSaving = false;
    static_cast<void>(SyncGuildleveParticipants(*owner, *area));
    return true;
}

bool MapRuntime::LinkLeaderGuildleve(MapSession& member, const bool checkOnly)
{
    if (!member.character || !member.contentParticipation || member.guildleveTerminalSaving || member.guildleveRewardSaving ||
        member.guildleveInteractionSaving || member.pendingGuildleveGatherAction)
    {
        return false;
    }
    const auto link  = *member.contentParticipation;
    auto*      owner = sessions_.GetSession(link.ownerSessionId);
    auto*      area  = owner && owner->registrationGeneration == link.ownerRegistrationGeneration ? FindContentArea(*owner, link.contentAreaId) : nullptr;
    if (!area || area->guildleveId == 0 || area->isFinished || area->registrationGeneration != link.areaRegistrationGeneration ||
        ResolveParticipantArea(member) != area || !owner->character || owner->guildleveTerminalSaving)
    {
        return false;
    }
    const auto* master      = FindGuildleveDirector(*owner, area->guildleveDirectorActorId);
    const auto* source      = FindRegionalGuildleve(*owner, area->guildleveId);
    auto*       entry       = FindRegionalGuildleve(member, area->guildleveId);
    const auto  participant = std::find_if(area->participants.begin(), area->participants.end(), [&member](const auto& row)
                                           {
                                              return row.sessionId == member.sessionId && row.registrationGeneration == member.registrationGeneration;
                                           });
    const auto  definition  = luaRuntime_ ? luaRuntime_->FindGuildleveDefinition(area->guildleveId) : std::nullopt;
    // A faction leve keeps its fixed difficulty and takes no link. Only a helper holding its own
    // accepted attempt of the running leve links, at the leve's camp.
    if (!master || !source || master->guildleve->phase != MapDirectorState::Guildleve::Phase::Started || master->guildleve->pendingTerminalJournal ||
        source->state != CharacterRegionalGuildleve::AttemptState::Active || source->attemptCount != area->guildleveAttemptCount ||
        participant == area->participants.end() || participant->guildleveAttemptCount != 0 || !entry ||
        entry->state != CharacterRegionalGuildleve::AttemptState::Accepted || entry->aimTargets != source->aimTargets || !definition ||
        data::guildleves::HasFixedDifficulty(definition->catalog) || !AtGuildleveCamp(scriptActorLookup_, member, *area, *definition))
    {
        return false;
    }
    if (checkOnly)
    {
        return true;
    }
    const bool ownerSaving         = owner->guildleveTerminalSaving;
    owner->guildleveTerminalSaving = true;
    member.guildleveTerminalSaving = true;
    GenericVarScopeExit saveScope{ [owner, &member, ownerSaving]
                                   {
                                       owner->guildleveTerminalSaving = ownerSaving;
                                       member.guildleveTerminalSaving = false;
                                   } };
    auto started = *entry;
    started.SetAttemptState(CharacterRegionalGuildleve::AttemptState::Active);
    started.startTime  = source->startTime;
    started.difficulty = source->difficulty;
    if (!SaveRegionalGuildleve(member.ActorId(), started).Succeeded())
    {
        return false;
    }
    *entry = started;
    if (const auto update = BuildRegionalGuildleveUpdatePacket(member.ActorId(), *entry))
    {
        AppendPendingSessionSends(member.sessionId, { *update });
    }
    participant->guildleveAttemptCount                 = entry->attemptCount;
    participant->guildleveCacheDirty                   = true;
    member.contentParticipation->guildleveAttemptCount = entry->attemptCount;
    for (auto& reserved : member.guildleveGatherSources)
    {
        if (reserved.contentAreaId == area->contentAreaId && reserved.guildleveGatherSource && reserved.guildleveGatherSource->guildleveId == area->guildleveId)
        {
            reserved.guildleveGatherSource->attemptCount = entry->attemptCount;
        }
    }
    // The member and everyone else on the run read the leve and the member who linked it.
    std::vector<std::uint8_t> params;
    protocol::game::support::AppendLuaInt32(params, static_cast<std::int32_t>(area->guildleveId));
    protocol::game::support::AppendLuaActor(params, member.ActorId());
    protocol::game::support::AppendLuaEnd(params);
    std::vector<std::uint32_t> recipients{ member.sessionId };
    if (!area->guildleveOwnerRemoved)
    {
        recipients.push_back(owner->sessionId);
    }
    for (const auto& row : area->participants)
    {
        if (row.sessionId != member.sessionId)
        {
            recipients.push_back(row.sessionId);
        }
    }
    for (const auto sessionId : recipients)
    {
        const MapSession* recipient = sessions_.GetSession(sessionId);
        if (!recipient || !recipient->character || recipient->isLinkDead)
        {
            continue;
        }
        auto sent = SendGameMessage(sessionId, recipient->character->id, kWorldMasterActorId, kGuildleveLinkedTextId, protocol::map::kMessageTypeSystem, params);
        if (sent.error == EventRuntimeError::None)
        {
            AppendPendingSessionSends(sessionId, std::move(sent.clientSends));
        }
    }
    member.guildleveTerminalSaving = false;
    static_cast<void>(SyncGuildleveParticipants(*owner, *area, member.sessionId));
    return true;
}

// A party member who helped without linking is paid the helper share at completion. A save known
// not to have committed is retried on a later sync; an unknown outcome is never paid again.
void MapRuntime::PayGuildleveHelperShare(MapContentAreaState& area, const MapDirectorState& master, const CharacterRegionalGuildleve& source, MapSession& member)
{
    const auto held       = std::find_if(area.participants.begin(), area.participants.end(), [&member](const auto& row)
                                         {
                                       return row.sessionId == member.sessionId && row.registrationGeneration == member.registrationGeneration;
                                         });
    const auto definition = luaRuntime_ ? luaRuntime_->FindGuildleveDefinition(area.guildleveId) : std::nullopt;
    if (held == area.participants.end() || held->guildleveAttemptCount != 0 || held->guildleveHelperPaid || !definition || !master.guildleve || !member.character)
    {
        return;
    }
    held->guildleveHelperPaid              = true;
    const auto*                     row    = data::guildleves::FindRewardRow(data::guildleves::LoadRewardTable(), area.guildleveId);
    const auto                      reward = data::guildleves::CompletionReward(definition->catalog, row, static_cast<std::uint8_t>(source.difficulty + 1), master.guildleve->elapsedSeconds, data::guildleves::RewardShare::Helper, 0);
    const auto                      gil    = reward.TotalGil();
    std::vector<InventoryOperation> operations;
    if (gil != 0)
    {
        InventoryOperation grant;
        grant.packageId = kCharacterItemPackageCurrencyCrystals;
        grant.itemId    = kGilItemId;
        grant.quality   = 1;
        grant.quantity  = gil;
        operations.push_back(grant);
    }
    MapLuaRuntimeStatus status;
    status.sessionId         = member.sessionId;
    status.sessionGeneration = member.registrationGeneration;
    status.characterId       = member.character->id;
    MapLuaRuntimeAction action;
    action.expAmount            = reward.exp;
    action.expReward            = true;
    InventorySaveResult outcome = InventorySaveResult::NotSaved;
    MapRuntimeResult    paid;
    if (!ApplyLuaPlayerAddExp(paid, status, action, operations, &outcome) || outcome != InventorySaveResult::Saved)
    {
        if (outcome == InventorySaveResult::NotSaved)
        {
            for (auto& entry : area.participants)
            {
                if (entry.sessionId == status.sessionId && entry.registrationGeneration == status.sessionGeneration)
                {
                    entry.guildleveHelperPaid = false;
                }
            }
        }
        return;
    }
    auto* live = sessions_.GetSession(status.sessionId);
    if (!live || live->registrationGeneration != status.sessionGeneration)
    {
        return;
    }
    // A helper earns the gil but holds no levequest to complete.
    std::vector<protocol::SubPacket> achievementSends;
    if (!UpdateAchievements(*live, LevequestAchievementChanges(LevequestKind::None, gil), achievementSends))
    {
        ShowErrorFmt("levequest achievement update failed for character {}", status.characterId);
    }
    if (live->isLinkDead)
    {
        return;
    }
    AppendPendingSessionSends(status.sessionId, std::move(paid.clientSends));
    AppendPendingSessionSends(status.sessionId, std::move(achievementSends));
    if (gil != 0)
    {
        std::vector<std::uint8_t> params;
        protocol::game::support::AppendLuaInt32(params, static_cast<std::int32_t>(std::min<std::uint32_t>(gil, std::numeric_limits<std::int32_t>::max())));
        protocol::game::support::AppendLuaEnd(params);
        auto sent = SendGameMessage(status.sessionId, status.characterId, kWorldMasterActorId, kGilReceivedTextId, protocol::map::kMessageTypeSystem, params);
        if (sent.error == EventRuntimeError::None)
        {
            AppendPendingSessionSends(status.sessionId, std::move(sent.clientSends));
        }
    }
}

bool MapRuntime::SyncGuildleveParticipants(MapSession& owner, MapContentAreaState& area, std::uint32_t memberSessionId)
{
    if (area.guildleveId == 0 || area.participants.empty())
    {
        return true;
    }
    const auto* master            = FindGuildleveDirector(owner, area.guildleveDirectorActorId);
    const auto* source            = FindRegionalGuildleve(owner, area.guildleveId);
    const bool  current           = master && source && source->attemptCount == area.guildleveAttemptCount;
    const bool  terminal          = current && (source->state == CharacterRegionalGuildleve::AttemptState::Completed ||
                                                source->state == CharacterRegionalGuildleve::AttemptState::Failed);
    const bool  ownerSaving       = owner.guildleveTerminalSaving;
    owner.guildleveTerminalSaving = true;
    GenericVarScopeExit ownerSave{ [&owner, ownerSaving]
                                   {
                                       owner.guildleveTerminalSaving = ownerSaving;
                                   } };
    bool       synced       = true;
    const auto participants = area.participants;
    for (const auto& participant : participants)
    {
        if (memberSessionId != 0 && participant.sessionId != memberSessionId)
        {
            continue;
        }
        auto* member = sessions_.GetSession(participant.sessionId);
        if (!member || member->registrationGeneration != participant.registrationGeneration || !member->character)
        {
            std::erase_if(area.participants, [&participant](const auto& row)
                          {
                              return row.sessionId == participant.sessionId && row.registrationGeneration == participant.registrationGeneration;
                          });
            continue;
        }
        auto* mirror = FindGuildleveDirector(*member, area.guildleveDirectorActorId);
        auto* entry  = FindRegionalGuildleve(*member, area.guildleveId);
        if (!member->contentParticipation || member->contentParticipation->ownerSessionId != owner.sessionId ||
            member->contentParticipation->contentAreaId != area.contentAreaId)
        {
            std::erase_if(area.participants, [&participant](const auto& row)
                          {
                              return row.sessionId == participant.sessionId;
                          });
            continue;
        }
        if (member->contentParticipation->guildleveDetachPending || !current || !mirror || !mirror->isParticipantMirror ||
            (participant.guildleveAttemptCount != 0 && (!entry || entry->attemptCount != participant.guildleveAttemptCount)))
        {
            DetachContentParticipation(*member, "guildleve-stale-participant");
            synced = !member->contentParticipation && synced;
            continue;
        }
        if (member->guildleveTerminalSaving || member->guildleveInteractionSaving || member->guildleveRewardSaving)
        {
            if (terminal && participant.guildleveAttemptCount != 0 && entry->state == CharacterRegionalGuildleve::AttemptState::Active)
            {
                synced = false;
            }
            continue;
        }
        if (member->pendingGuildleveGatherAction)
        {
            synced = !terminal && synced;
            continue;
        }
        member->guildleveTerminalSaving = true;
        GenericVarScopeExit memberSave{ [this, id = participant.sessionId, generation = participant.registrationGeneration]
                                        {
                                            if (auto* held = sessions_.GetSession(id); held && held->registrationGeneration == generation)
                                            {
                                                held->guildleveTerminalSaving = false;
                                            }
                                        } };
        if (participant.guildleveAttemptCount != 0)
        {
            if (!entry || entry->attemptCount != participant.guildleveAttemptCount)
            {
                continue;
            }
            if (entry->state == CharacterRegionalGuildleve::AttemptState::Active && entry->aimCurrent != source->aimCurrent)
            {
                auto progress       = *entry;
                progress.aimCurrent = source->aimCurrent;
                if (!SaveRegionalGuildleve(member->ActorId(), progress).Succeeded())
                {
                    synced = !terminal && synced;
                    continue;
                }
                *entry = progress;
                if (const auto update = BuildRegionalGuildleveUpdatePacket(member->ActorId(), *entry); update && !member->isLinkDead)
                {
                    AppendPendingSessionSends(member->sessionId, { *update });
                }
            }
            if (entry->state == CharacterRegionalGuildleve::AttemptState::Active &&
                (source->state == CharacterRegionalGuildleve::AttemptState::Completed || source->state == CharacterRegionalGuildleve::AttemptState::Failed))
            {
                auto terminalJournal = *entry;
                terminalJournal.SetAttemptState(source->state);
                terminalJournal.startTime      = 0;
                terminalJournal.completionTime = source->completionTime;
                // A linked member earns the owner's stars and clear time with the same link bonus.
                if (const auto definition = luaRuntime_ ? luaRuntime_->FindGuildleveDefinition(entry->guildleveId) : std::nullopt)
                {
                    ApplyGuildleveCompletionReward(terminalJournal, definition->catalog, source->difficulty, source->completionTime > entry->startTime && entry->startTime != 0 ? source->completionTime - entry->startTime : 0, LinkedGuildleveMembers(area));
                }
                std::vector<protocol::SubPacket> experienceSends;
                if (terminalJournal.state == CharacterRegionalGuildleve::AttemptState::Completed)
                {
                    MapRuntimeResult recovery;
                    const auto       saved = SaveGuildleveCompletion(participant.sessionId, terminalJournal, recovery, experienceSends);
                    // A reload or level-up can replace the member's journal rows.
                    member = sessions_.GetSession(participant.sessionId);
                    if (!member || member->registrationGeneration != participant.registrationGeneration || !member->character)
                    {
                        synced = false;
                        continue;
                    }
                    if (!member->isLinkDead)
                    {
                        AppendPendingSessionSends(member->sessionId, std::move(recovery.clientSends));
                    }
                    mirror = FindGuildleveDirector(*member, area.guildleveDirectorActorId);
                    entry  = FindRegionalGuildleve(*member, area.guildleveId);
                    if (!saved.Succeeded() || !mirror || !entry)
                    {
                        synced = false;
                        continue;
                    }
                }
                else if (!SaveRegionalGuildleve(member->ActorId(), terminalJournal).Succeeded())
                {
                    synced = false;
                    continue;
                }
                *entry = terminalJournal;
                if (const auto update = BuildRegionalGuildleveUpdatePacket(member->ActorId(), *entry); update && !member->isLinkDead)
                {
                    AppendPendingSessionSends(member->sessionId, { *update });
                }
                if (!experienceSends.empty() && !member->isLinkDead)
                {
                    AppendPendingSessionSends(member->sessionId, std::move(experienceSends));
                }
            }
        }
        else if (terminal && source->state == CharacterRegionalGuildleve::AttemptState::Completed)
        {
            PayGuildleveHelperShare(area, *master, *source, *member);
        }
        auto held = std::find_if(area.participants.begin(), area.participants.end(), [&participant](const auto& row)
                                 {
                                     return row.sessionId == participant.sessionId;
                                 });
        if (held == area.participants.end())
        {
            continue;
        }
        if (member->isLinkDead)
        {
            held->guildleveCacheDirty = true;
            continue;
        }
        const auto& previous = *mirror->guildleve;
        const auto& next     = *master->guildleve;
        if (held->guildleveCacheDirty && participant.guildleveAttemptCount != 0)
        {
            if (const auto update = BuildRegionalGuildleveUpdatePacket(member->ActorId(), *entry))
            {
                AppendPendingSessionSends(member->sessionId, { *update });
            }
        }
        const bool infoChanged    = held->guildleveCacheDirty || previous.aimNum != next.aimNum || previous.aimNumNow != next.aimNumNow || previous.uiState != next.uiState;
        const bool rowFiveChanged = held->guildleveCacheDirty || previous.detectNumber != next.detectNumber || previous.searchNumber != next.searchNumber || previous.npcHp != next.npcHp || previous.roundCount != next.roundCount || previous.defenseClock != next.defenseClock;
        const bool markersChanged = held->guildleveCacheDirty || !std::equal(previous.markers.begin(), previous.markers.end(), next.markers.begin(), [](const auto& left, const auto& right)
                                                                             {
                                                                                 return left.x == right.x && left.y == right.y && left.z == right.z;
                                                                             });
        const bool signalChanged  = held->guildleveCacheDirty || previous.signal != next.signal || previous.startTime != next.startTime;
        mirror->guildleve         = master->guildleve;
        if (participant.guildleveAttemptCount != 0)
        {
            mirror->guildleve->attemptCount = participant.guildleveAttemptCount;
        }
        mirror->guildleve->pendingTerminalJournal.reset();
        if (infoChanged)
        {
            const auto info = BuildGuildleveInfoValues(*mirror->guildleve);
            auto       sent = SetActorPropertyValues(member->sessionId, mirror->actorId, protocol::map::kGuildleveInfoTarget, info);
            AppendPendingSessionSends(member->sessionId, std::move(sent.clientSends));
        }
        if (const auto rowFive = BuildGuildleveWorkInfoValues(*mirror->guildleve); rowFiveChanged && !rowFive.empty())
        {
            auto sent = SetActorPropertyValues(member->sessionId, mirror->actorId, kGuildleveWorkInfoTarget, rowFive);
            AppendPendingSessionSends(member->sessionId, std::move(sent.clientSends));
        }
        if (markersChanged)
        {
            const auto markers = BuildGuildleveMarkerValues(*mirror->guildleve);
            auto       sent    = SetActorPropertyValues(member->sessionId, mirror->actorId, protocol::map::kGuildleveMarkerTarget, markers);
            AppendPendingSessionSends(member->sessionId, std::move(sent.clientSends));
        }
        if (signalChanged)
        {
            for (const auto& [target, value] : BuildGuildleveSignalGroups(*mirror->guildleve))
            {
                auto sent = SetActorPropertyValues(member->sessionId, mirror->actorId, target, std::span(&value, 1));
                AppendPendingSessionSends(member->sessionId, std::move(sent.clientSends));
            }
        }
        held->guildleveCacheDirty = false;
    }
    return synced;
}

bool MapRuntime::RemoveGuildleveParticipant(MapSession& member)
{
    if (!ReconcileGuildleveGatherAction(member) || !ReconcileGuildleveHelperGather(member))
    {
        return false;
    }
    if (!member.contentParticipation)
    {
        return true;
    }
    const auto link  = *member.contentParticipation;
    auto*      owner = sessions_.GetSession(link.ownerSessionId);
    auto*      area  = owner && owner->registrationGeneration == link.ownerRegistrationGeneration ? FindContentArea(*owner, link.contentAreaId) : nullptr;
    if (area && area->guildleveId != 0 && area->registrationGeneration == link.areaRegistrationGeneration)
    {
        const auto* master = FindGuildleveDirector(*owner, area->guildleveDirectorActorId);
        if (master && master->guildleve->pendingTerminalJournal && link.guildleveAttemptCount != 0)
        {
            const auto* entry = FindRegionalGuildleve(member, link.guildleveId);
            if (entry && entry->attemptCount == link.guildleveAttemptCount && entry->state == CharacterRegionalGuildleve::AttemptState::Active)
            {
                return false;
            }
        }
        if (master && (master->guildleve->phase == MapDirectorState::Guildleve::Phase::Completed || master->guildleve->phase == MapDirectorState::Guildleve::Phase::Failed) &&
            !SyncGuildleveParticipants(*owner, *area, member.sessionId))
        {
            return false;
        }
    }
    DetachContentParticipation(member, "guildleve-participant-left");
    return !member.contentParticipation;
}

bool MapRuntime::TickGuildleveParticipants(MapSession& owner, MapContentAreaState& area, std::uint64_t nowMillis)
{
    if (area.guildleveId == 0)
    {
        return true;
    }
    std::erase_if(area.guildleveGatherReservations, [this, &area, &owner](const auto& reservation)
                  {
                      const auto* player = sessions_.FindSessionByCharacterId(reservation.second);
                      return !player || player->isLinkDead || player->guildleveSessionSuspended ||
                             (player == &owner ? area.guildleveOwnerRemoved : ResolveParticipantArea(*player, false) != &area);
                  });
    const auto participants = area.participants;
    for (const auto& participant : participants)
    {
        auto* member = sessions_.GetSession(participant.sessionId);
        if (!member || member->registrationGeneration != participant.registrationGeneration)
        {
            continue;
        }
        auto held = std::find_if(area.participants.begin(), area.participants.end(), [&participant](const auto& row)
                                 {
                                     return row.sessionId == participant.sessionId;
                                 });
        if (held == area.participants.end())
        {
            continue;
        }
        const auto party   = worldPartySnapshots_.find(member->sessionId);
        const bool inParty = party != worldPartySnapshots_.end() && party->second.mapGeneration == member->registrationGeneration &&
                             party->second.party.groupId == area.guildlevePartyGroupId;
        if (!inParty)
        {
            const auto zone     = participant.returnZoneId;
            const auto position = participant.returnPosition;
            if (RemoveGuildleveParticipant(*member))
            {
                if (!TryReturnContentParticipant(*member, zone, position))
                {
                    pendingParticipantReturns_[member->sessionId] = { member->registrationGeneration, zone, position };
                }
            }
        }
    }
    if (area.guildlevePartyGroupId != 0 && !area.guildleveOwnerRemoved)
    {
        const auto party = worldPartySnapshots_.find(owner.sessionId);
        if (party == worldPartySnapshots_.end() || party->second.party.groupId != area.guildlevePartyGroupId)
        {
            // A departing leader leaves participation without abandoning the run.
            area.guildleveOwnerRemoved = true;
            for (auto& group : owner.contentGroups)
            {
                if (group.directorActorId == area.directorActorId)
                {
                    std::erase(group.memberActorIds, owner.ActorId());
                }
            }
            if (auto* director = FindDirector(owner, area.directorActorId))
            {
                std::erase(director->memberActorIds, owner.ActorId());
            }
        }
    }
    // The entry coroutine must finish its camp event before the zone-in clears its actor table.
    MapLuaRuntimeAction warp;
    warp.destinationPosition = owner.character->position;
    warp.spawnType           = 16;
    WarpContentParticipants(owner.sessionId, area.contentAreaId, warp);
    const bool synced  = SyncGuildleveParticipants(owner, area);
    const auto onField = [&area](const MapSession& session)
    {
        return !session.isLinkDead && !session.guildleveSessionSuspended && session.character &&
               CharacterInContentScope(session, area);
    };
    bool fieldOccupied = !area.guildleveOwnerRemoved && onField(owner);
    for (const auto& participant : area.participants)
    {
        const auto* member = sessions_.GetSession(participant.sessionId);
        fieldOccupied      = fieldOccupied || (member && member->registrationGeneration == participant.registrationGeneration && onField(*member));
    }
    const bool noParticipants = area.guildleveOwnerRemoved && area.participants.empty();
    if (!fieldOccupied && !noParticipants && area.guildleveReconnectDeadline == 0)
    {
        const auto  definition = luaRuntime_ ? luaRuntime_->FindGuildleveDefinition(area.guildleveId) : std::nullopt;
        const auto* master     = FindGuildleveDirector(owner, area.guildleveDirectorActorId);
        if (definition && master && master->guildleve->startTime != 0)
        {
            // Suspension grace starts only on an empty field and cannot extend the leve.
            const std::uint64_t limit       = (static_cast<std::uint64_t>(master->guildleve->startTime) + definition->catalog.timeLimit * 60ULL) * 1000;
            area.guildleveReconnectDeadline = std::min(nowMillis + kGuildleveReconnectGraceMillis, limit);
        }
    }
    const bool expired = area.guildleveReconnectDeadline != 0 && nowMillis >= area.guildleveReconnectDeadline;
    if (noParticipants || expired)
    {
        auto* master = FindGuildleveDirector(owner, area.guildleveDirectorActorId);
        if (master && master->guildleve->phase == MapDirectorState::Guildleve::Phase::Started)
        {
            MapLuaRuntimeStatus status;
            status.sessionId   = owner.sessionId;
            status.characterId = owner.ActorId();
            status.zoneId      = area.parentZoneId;
            MapLuaRuntimeAction abandon;
            abandon.actorId = master->actorId;
            MapRuntimeResult result;
            static_cast<void>(ApplyLuaGuildleveAbandon(result, status, abandon));
            AppendPendingSessionSends(owner.sessionId, std::move(result.clientSends));
        }
    }
    else if (fieldOccupied)
    {
        area.guildleveReconnectDeadline = 0;
    }
    const auto* master = FindGuildleveDirector(owner, area.guildleveDirectorActorId);
    return synced || master == nullptr || master->guildleve->phase != MapDirectorState::Guildleve::Phase::Failed;
}

bool MapRuntime::ReconcileGuildleveGatherAction(MapSession& session)
{
    if (!session.pendingGuildleveGatherAction)
    {
        return true;
    }
    const auto pending            = *session.pendingGuildleveGatherAction;
    const auto ownerId            = session.sessionId;
    const auto ownerGeneration    = session.registrationGeneration;
    const bool wasSaving          = session.guildleveGatherSaving;
    session.guildleveGatherSaving = true;
    GenericVarScopeExit saving{ [this, ownerId, ownerGeneration, wasSaving]
                                {
                                    if (auto* live = sessions_.GetSession(ownerId); live && live->registrationGeneration == ownerGeneration)
                                    {
                                        live->guildleveGatherSaving = wasSaving;
                                    }
                                } };
    const auto resolved = ResolveGuildleveGatherAction(session.ActorId(), pending.update);
    auto*      live     = sessions_.GetSession(ownerId);
    if (!live || live != &session || live->registrationGeneration != ownerGeneration || !resolved.save.Succeeded())
    {
        // A superseded login can never settle this action; keeping it would pin the session live forever.
        if (live && live == &session && live->registrationGeneration == ownerGeneration &&
            ReadCharacterSessionOwnership(session.ActorId()) == CharacterSessionOwnership::Superseded)
        {
            ShowWarningFmt("Guildleve gather action discarded for superseded session characterId={}", session.ActorId());
            session.pendingGuildleveGatherAction.reset();
            session.guildleveItemReloadPending = false;
            return true;
        }
        return false;
    }
    const auto*                 area              = FindContentArea(session, pending.areaId);
    const MapContentActorState* source            = FindOwnedGatherSource(session, pending.update.action.sourceActorId);
    bool                        sharedAttemptGone = false;
    if (session.contentParticipation)
    {
        const auto& link   = *session.contentParticipation;
        auto*       owner  = sessions_.GetSession(link.ownerSessionId);
        area               = owner && owner->registrationGeneration == link.ownerRegistrationGeneration && link.contentAreaId == pending.areaId
                                 ? FindContentArea(*owner, pending.areaId)
                                 : nullptr;
        const auto held    = std::find_if(session.guildleveGatherSources.begin(), session.guildleveGatherSources.end(), [&pending](const auto& actor)
                                          {
                                           return actor.actorId == pending.update.action.sourceActorId;
                                          });
        source             = held != session.guildleveGatherSources.end() ? &*held : nullptr;
        const auto* shared = area ? FindRegionalGuildleve(*owner, area->guildleveId) : nullptr;
        sharedAttemptGone  = !area || area->registrationGeneration != pending.areaGeneration ||
                             area->registrationGeneration != link.areaRegistrationGeneration || !shared ||
                             shared->attemptCount != area->guildleveAttemptCount;
    }
    auto* master  = FindGuildleveDirector(session, pending.masterId);
    auto* journal = FindRegionalGuildleve(session, pending.update.journal.guildleveId);
    if (!journal || journal->attemptCount != pending.update.journal.attemptCount ||
        (!sharedAttemptGone && (!area || area->registrationGeneration != pending.areaGeneration || !master || master->registrationGeneration != pending.masterGeneration || !source || source->registrationGeneration != pending.sourceGeneration)))
    {
        return false;
    }
    if (master && master->registrationGeneration != pending.masterGeneration)
    {
        master = nullptr;
    }
    if (!resolved.found)
    {
        session.pendingGuildleveGatherAction.reset();
        session.guildleveItemReloadPending = false;
        return false;
    }
    const auto savedRow = std::find_if(resolved.character->regionalGuildleves.begin(), resolved.character->regionalGuildleves.end(), [&](const auto& row)
                                       {
                                           return row.guildleveId == journal->guildleveId && row.attemptCount == journal->attemptCount;
                                       });
    if (savedRow == resolved.character->regionalGuildleves.end())
    {
        return false;
    }
    MapSession copy = session;
    ApplyAirshipInventory(*copy.character, *resolved.character, session.character->nextGeneratedServerItemIdFloor);
    copy.character->classExperience     = resolved.character->classExperience;
    copy.character->classLevels         = resolved.character->classLevels;
    copy.character->restBonus           = resolved.character->restBonus;
    copy.character->restBonusCheckpoint = resolved.character->restBonusCheckpoint;
    // Level-up placement saves hotbar rows through a copy, so the
    // locked saved read is the current hotbar, including on a retry.
    if (resolved.character->parameters.mainSkill == copy.character->parameters.mainSkill)
    {
        copy.character->hotbar = resolved.character->hotbar;
        for (CharacterHotbarEntry& entry : copy.character->hotbar.entries)
        {
            entry.maxRecastSeconds = HotbarMaxRecastSeconds(commandAcquisition_, entry.commandId);
        }
    }
    if (!RecalculateCharacterStats(*copy.character))
    {
        return false;
    }
    RefreshRestedExperienceRate(*copy.character);
    RefreshBonusPointPolicy(copy);
    std::vector<protocol::SubPacket> sends;
    // A retry after a failed first reconciliation must still show placed commands.
    if (!BuildInventoryResync(copy.ActorId(), *copy.character, *session.character, sends) ||
        !AppendCharaExperienceRefresh(sends, *copy.character) || !AppendPlayerStatProperties(sends, copy) ||
        !AppendHotbarTransition(sends, copy.ActorId(), session.character->hotbar, copy.character->hotbar, PrepareAdditionalActionLayout(*session.character, commandAcquisition_), PrepareAdditionalActionLayout(*copy.character, commandAcquisition_)))
    {
        return false;
    }
    auto* progressOwner   = sharedAttemptGone ? nullptr : &session;
    auto* progressMaster  = master;
    bool  progressChanged = progressOwner == &session && journal->aimCurrent != savedRow->aimCurrent;
    if (session.contentParticipation && !sharedAttemptGone)
    {
        progressChanged = false;
        progressOwner   = sessions_.GetSession(session.contentParticipation->ownerSessionId);
        progressMaster  = progressOwner ? FindGuildleveDirector(*progressOwner, pending.masterId) : nullptr;
        auto* shared    = progressOwner ? FindRegionalGuildleve(*progressOwner, journal->guildleveId) : nullptr;
        // The owner's unknown receipt still owns its captured shared increment.
        if (!shared || !progressMaster || shared->attemptCount != area->guildleveAttemptCount ||
            (shared->state == CharacterRegionalGuildleve::AttemptState::Active &&
             (progressOwner->guildleveGatherSaving ||
              (progressOwner->pendingGuildleveGatherAction &&
               progressOwner->pendingGuildleveGatherAction->update.journal.attemptCount == shared->attemptCount))))
        {
            return false;
        }
        if (shared->state == CharacterRegionalGuildleve::AttemptState::Active)
        {
            auto       next = *shared;
            const auto aim  = pending.update.action.aimSlot;
            if (aim >= next.aimCurrent.size())
            {
                return false;
            }
            if (next.aimCurrent[aim] < next.aimTargets[aim])
            {
                ++next.aimCurrent[aim];
                progressChanged = true;
            }
            const bool ownerWasSaving            = progressOwner->guildleveGatherSaving;
            progressOwner->guildleveGatherSaving = true;
            const auto saved                     = SaveRegionalGuildleve(progressOwner->ActorId(), next);
            progressOwner->guildleveGatherSaving = ownerWasSaving;
            if (!saved.Succeeded())
            {
                return false;
            }
            *shared              = next;
            const auto rowValues = AdvanceGuildleveRows(*progressMaster->guildleve, next.aimCurrent);
            if (const auto update = BuildRegionalGuildleveUpdatePacket(progressOwner->ActorId(), next))
            {
                AppendPendingSessionSends(progressOwner->sessionId, { *update });
            }
            if (!rowValues.empty())
            {
                auto sent = SetActorPropertyValues(progressOwner->sessionId, progressMaster->actorId, protocol::map::kGuildleveInfoTarget, rowValues);
                AppendPendingSessionSends(progressOwner->sessionId, std::move(sent.clientSends));
            }
        }
    }
    *session.character        = std::move(*copy.character);
    journal                   = FindRegionalGuildleve(session, pending.update.journal.guildleveId);
    *journal                  = *savedRow;
    const auto* sharedJournal = progressOwner ? FindRegionalGuildleve(*progressOwner, journal->guildleveId) : nullptr;
    if (master)
    {
        const auto rowValues = AdvanceGuildleveRows(*master->guildleve, sharedJournal ? sharedJournal->aimCurrent : journal->aimCurrent);
        if (!rowValues.empty())
        {
            auto properties = SetActorPropertyValues(session.sessionId, master->actorId, protocol::map::kGuildleveInfoTarget, rowValues);
            sends.insert(sends.end(), std::make_move_iterator(properties.clientSends.begin()), std::make_move_iterator(properties.clientSends.end()));
        }
    }
    session.pendingGuildleveGatherAction.reset();
    session.guildleveItemReloadPending = false;
    CopyPlayerParametersToBattleEntity(session.character->parameters, session);
    session.pendingClientSends.insert(session.pendingClientSends.end(), std::make_move_iterator(sends.begin()), std::make_move_iterator(sends.end()));
    if (const auto update = BuildRegionalGuildleveUpdatePacket(session.ActorId(), *journal))
    {
        session.pendingClientSends.push_back(*update);
    }
    if (master)
    {
        for (const auto& [target, value] : BuildGuildleveSignalGroups(*master->guildleve))
        {
            auto properties = SetActorPropertyValues(session.sessionId, master->actorId, target, std::span(&value, 1));
            session.pendingClientSends.insert(session.pendingClientSends.end(), std::make_move_iterator(properties.clientSends.begin()), std::make_move_iterator(properties.clientSends.end()));
        }
    }
    if (progressChanged && progressMaster && !progressMaster->guildleve->pendingTerminalJournal &&
        progressMaster->guildleve->phase == MapDirectorState::Guildleve::Phase::Started &&
        sharedJournal && sharedJournal->state == CharacterRegionalGuildleve::AttemptState::Active && sharedJournal->aimCurrent == sharedJournal->aimTargets)
    {
        auto terminal = *sharedJournal;
        terminal.SetAttemptState(CharacterRegionalGuildleve::AttemptState::Completed);
        terminal.startTime                                = 0;
        terminal.completionTime                           = resolved.finalProgressTimeUtc;
        progressMaster->guildleve->pendingTerminalJournal = terminal;
        progressMaster->guildleve->terminalRetryAtMillis  = 0;
    }
    return true;
}

bool MapRuntime::ReconcileGuildleveHelperGather(MapSession& session)
{
    if (!session.pendingGuildleveHelperGather || session.pendingGuildleveHelperGather->settled)
    {
        return true;
    }
    const auto* link  = session.contentParticipation ? &*session.contentParticipation : nullptr;
    auto*       owner = link ? sessions_.GetSession(link->ownerSessionId) : nullptr;
    const auto* area  = owner && owner->registrationGeneration == link->ownerRegistrationGeneration
                            ? FindContentArea(*owner, link->contentAreaId)
                            : nullptr;
    if (!area || area->registrationGeneration != link->areaRegistrationGeneration)
    {
        session.pendingGuildleveHelperGather->settled = true;
        return true;
    }
    auto*      journal = owner ? FindRegionalGuildleve(*owner, area->guildleveId) : nullptr;
    auto*      master  = owner ? FindGuildleveDirector(*owner, area->guildleveDirectorActorId) : nullptr;
    const auto pending = *session.pendingGuildleveHelperGather;
    if (!journal || journal->guildleveId != pending.guildleveId || journal->attemptCount != pending.attemptCount)
    {
        session.pendingGuildleveHelperGather->settled = true;
        return true;
    }
    if (journal->state == CharacterRegionalGuildleve::AttemptState::Completed || journal->state == CharacterRegionalGuildleve::AttemptState::Failed)
    {
        session.pendingGuildleveHelperGather->settled = true;
        return true;
    }
    if (!master || journal->state != CharacterRegionalGuildleve::AttemptState::Active ||
        owner->guildleveGatherSaving ||
        (owner->pendingGuildleveGatherAction && owner->pendingGuildleveGatherAction->update.journal.attemptCount == journal->attemptCount))
    {
        return false;
    }
    auto next = *journal;
    if (pending.aimSlot >= next.aimCurrent.size())
    {
        return false;
    }
    if (next.aimCurrent[pending.aimSlot] < next.aimTargets[pending.aimSlot])
    {
        ++next.aimCurrent[pending.aimSlot];
    }
    const bool progressChanged   = next.aimCurrent != journal->aimCurrent;
    const bool ownerWasSaving    = owner->guildleveGatherSaving;
    owner->guildleveGatherSaving = true;
    const auto saved             = SaveRegionalGuildleve(owner->ActorId(), next);
    owner->guildleveGatherSaving = ownerWasSaving;
    if (!saved.Succeeded())
    {
        return false;
    }
    *journal             = next;
    const auto rowValues = AdvanceGuildleveRows(*master->guildleve, next.aimCurrent);
    if (const auto update = BuildRegionalGuildleveUpdatePacket(owner->ActorId(), next))
    {
        AppendPendingSessionSends(owner->sessionId, { *update });
    }
    if (!rowValues.empty())
    {
        auto sent = SetActorPropertyValues(owner->sessionId, master->actorId, protocol::map::kGuildleveInfoTarget, rowValues);
        AppendPendingSessionSends(owner->sessionId, std::move(sent.clientSends));
    }
    if (progressChanged && !master->guildleve->pendingTerminalJournal &&
        master->guildleve->phase == MapDirectorState::Guildleve::Phase::Started && next.aimCurrent == next.aimTargets)
    {
        next.SetAttemptState(CharacterRegionalGuildleve::AttemptState::Completed);
        next.startTime                            = 0;
        next.completionTime                       = pending.observedTimeUtc;
        master->guildleve->pendingTerminalJournal = next;
        master->guildleve->terminalRetryAtMillis  = 0;
    }
    session.pendingGuildleveHelperGather->settled = true;
    return true;
}

bool MapRuntime::HasGuildleveReservation(const MapSession& session, std::uint64_t nowMillis) const
{
    const MapContentAreaState* area  = nullptr;
    const MapSession*          owner = &session;
    if (session.contentParticipation && session.contentParticipation->guildleveId != 0)
    {
        area  = ResolveParticipantArea(session, false);
        owner = area ? sessions_.GetSession(area->ownerSessionId) : nullptr;
    }
    else
    {
        for (const auto& candidate : session.contentAreas)
        {
            if (!candidate.isFinished && candidate.guildleveId != 0 && !candidate.guildleveOwnerRemoved)
            {
                area = &candidate;
                break;
            }
        }
    }
    if (!owner || !area || area->isFinished ||
        (area->guildleveReconnectDeadline != 0 && nowMillis >= area->guildleveReconnectDeadline))
    {
        return false;
    }
    const auto* master     = FindGuildleveDirector(*owner, area->guildleveDirectorActorId);
    const auto  definition = luaRuntime_ ? luaRuntime_->FindGuildleveDefinition(area->guildleveId) : std::nullopt;
    if (!master || !definition || master->guildleve->phase != MapDirectorState::Guildleve::Phase::Started ||
        master->guildleve->pendingTerminalJournal || master->guildleve->startTime == 0 ||
        nowMillis >= (static_cast<std::uint64_t>(master->guildleve->startTime) + definition->catalog.timeLimit * 60ULL) * 1000)
    {
        return false;
    }
    if (area->guildlevePartyGroupId == 0)
    {
        return owner == &session;
    }
    const auto party = worldPartySnapshots_.find(session.sessionId);
    return party != worldPartySnapshots_.end() && party->second.mapGeneration == session.registrationGeneration &&
           party->second.worldGeneration == session.worldRegistrationGeneration &&
           party->second.party.groupId == area->guildlevePartyGroupId &&
           std::find(party->second.party.memberActorIds.begin(), party->second.party.memberActorIds.end(), session.ActorId()) != party->second.party.memberActorIds.end();
}

void MapRuntime::ReleaseSuspendedGuildleveSessions(std::uint64_t nowMillis)
{
    for (const auto id : sessions_.SessionIds())
    {
        auto* session = sessions_.GetSession(id);
        if (!session || !session->guildleveSessionSuspended || HasGuildleveReservation(*session, nowMillis) ||
            session->guildleveGatherSaving || session->guildleveTerminalSaving || session->guildleveInteractionSaving ||
            session->guildleveRewardSaving || !ReconcileGuildleveGatherAction(*session) || !ReconcileGuildleveHelperGather(*session))
        {
            continue;
        }
        if (const auto* shared = ResolveParticipantArea(*session, false))
        {
            auto*       owner  = sessions_.GetSession(shared->ownerSessionId);
            auto*       area   = owner ? FindContentArea(*owner, shared->contentAreaId) : nullptr;
            const auto* master = area ? FindGuildleveDirector(*owner, area->guildleveDirectorActorId) : nullptr;
            if (master && (master->guildleve->phase == MapDirectorState::Guildleve::Phase::Started ||
                           master->guildleve->pendingTerminalJournal || !SyncGuildleveParticipants(*owner, *area)))
            {
                continue;
            }
        }
        DetachContentParticipation(*session, "guildleve-suspension-ended");
        if (session->contentParticipation)
        {
            continue;
        }
        std::vector<std::uint32_t> areas;
        for (const auto& area : session->contentAreas)
        {
            if (!area.isFinished)
            {
                areas.push_back(area.contentAreaId);
            }
        }
        for (const auto areaId : areas)
        {
            auto*       area   = FindContentArea(*session, areaId);
            const auto* master = area && area->guildleveId != 0 ? FindGuildleveDirector(*session, area->guildleveDirectorActorId) : nullptr;
            if (!master || master->guildleve->pendingTerminalJournal ||
                master->guildleve->phase == MapDirectorState::Guildleve::Phase::Started ||
                (master->guildleve->phase == MapDirectorState::Guildleve::Phase::Completed && !area->participants.empty()))
            {
                continue;
            }
            MapLuaRuntimeStatus status;
            status.sessionId = id;
            MapLuaRuntimeAction finish;
            finish.contentAreaId = areaId;
            MapRuntimeResult result;
            static_cast<void>(ApplyLuaContentAreaContentFinished(result, status, finish));
        }
        if (std::any_of(session->contentAreas.begin(), session->contentAreas.end(), [](const auto& area)
                        {
                            return !area.isFinished || !area.participants.empty();
                        }))
        {
            continue;
        }
        ClearLuaEventCoroutineWaits(*session, "guildleve-suspension-ended");
        bahamut::ipc::SessionEnd ended{ id };
        ended.worldRegistrationGeneration = session->worldRegistrationGeneration;
        // The original SessionEnd owns logout persistence and confirmation.
        static_cast<void>(sessions_.ApplySessionEnd(ended, [](MapSession& held)
                                                    {
                                                        held.guildleveSessionSuspended = false;
                                                    }));
        RefreshLuaPlayersInWorld();
    }
}

void MapRuntime::RebindGuildleveReservation(MapSession& session)
{
    // same-map admission resumes an unexpired reservation in its participation party.
    if (auto party = worldPartySnapshots_.find(session.sessionId); party != worldPartySnapshots_.end())
    {
        party->second.mapGeneration   = session.registrationGeneration;
        party->second.worldGeneration = session.worldRegistrationGeneration;
    }
    for (auto id : sessions_.SessionIds())
    {
        auto* held = sessions_.GetSession(id);
        if (held->contentParticipation && held->contentParticipation->ownerSessionId == session.sessionId)
        {
            held->contentParticipation->ownerRegistrationGeneration = session.registrationGeneration;
        }
        for (auto& area : held->contentAreas)
        {
            std::erase_if(area.guildleveGatherReservations, [&session](const auto& reservation)
                          {
                              return reservation.second == session.ActorId();
                          });
            for (auto& participant : area.participants)
            {
                if (participant.sessionId == session.sessionId)
                {
                    participant.registrationGeneration      = session.registrationGeneration;
                    participant.worldRegistrationGeneration = session.worldRegistrationGeneration;
                    participant.guildleveCacheDirty         = true;
                }
            }
        }
    }
    // The suspension withdrew an in-place run's enemies from the zone; the rows kept
    // their state, so the zone sees them again. The resuming client itself is reached
    // by its zone-in spawn and the duty stream once it finishes loading.
    for (auto& area : session.contentAreas)
    {
        if (!area.inPlace || area.isFinished)
        {
            continue;
        }
        for (const auto& actor : area.spawnedActors)
        {
            const MobState* mob = actor.isBattleNpc && !actor.isDefeated ? mobs_.Get(actor.actorId) : nullptr;
            if (mob != nullptr && !mob->IsKO())
            {
                static_cast<void>(PresentInPlaceContentActor(area, actor));
            }
        }
    }
    if (session.contentParticipation)
    {
        session.guildleveParticipationView = [this, sessionId = session.sessionId, generation = session.registrationGeneration]() -> const MapContentAreaState*
        {
            const auto* member = sessions_.GetSession(sessionId);
            return member && member->registrationGeneration == generation ? ResolveParticipantArea(*member, false) : nullptr;
        };
    }
}

MapLuaGuildleveInteractionHandler MapRuntime::MakeGuildleveInteractionHandlerForSession(
    MapRuntimeResult& result, const MapSession& owner, std::uint32_t eventOwner)
{
    const auto  requesterId         = owner.sessionId;
    const auto  requesterGeneration = owner.registrationGeneration;
    const auto* shared              = ResolveParticipantArea(owner);
    const auto* areaOwner           = shared && shared->guildleveId != 0 ? sessions_.GetSession(shared->ownerSessionId) : &owner;
    const auto  sessionId           = areaOwner->sessionId;
    const auto  sessionGeneration   = areaOwner->registrationGeneration;
    return [this, &result, sessionId, sessionGeneration, requesterId, requesterGeneration, eventOwner](std::uint32_t                        actorId,
                                                                                                       std::string_view                     method,
                                                                                                       std::span<const lua::LuaHandleValue> arguments) -> std::optional<lua::LuaHandleValue>
    {
        using Value     = lua::LuaHandleValue;
        using State     = CharacterRegionalGuildleve::AttemptState;
        auto stateValue = [](const char* state)
        {
            return Value(std::string(state));
        };
        auto*      session   = sessions_.GetSession(sessionId);
        auto*      requester = sessions_.GetSession(requesterId);
        const bool records   = method == "recordGuildleveInteraction";
        if (!session || !session->character || session->registrationGeneration != sessionGeneration ||
            !requester || requester->registrationGeneration != requesterGeneration || (records && requester->isLinkDead) ||
            (requesterId != sessionId && (!ResolveParticipantArea(*requester) || ResolveParticipantArea(*requester)->ownerSessionId != sessionId)) ||
            !arguments.empty() || outerGenericVars_ || session->guildleveInteractionSaving ||
            (records && (eventOwner == 0 || actorId != eventOwner || requester->currentEventOwner != eventOwner)) ||
            (!records && (method != "syncGuildleveInteraction" || eventOwner != 0)))
        {
            return stateValue("held");
        }
        const auto          sendsBefore     = result.clientSends.size();
        const auto          zoneSendsBefore = result.zoneInClientSends.size();
        GenericVarScopeExit routeSharedSends{ [this, &result, sessionId, requesterId, sendsBefore, zoneSendsBefore]
                                              {
                                                  if (sessionId != requesterId)
                                                  {
                                                      RouteResultTailToSession(result, sendsBefore, zoneSendsBefore, sessionId);
                                                  }
                                              } };
        MapContentAreaState*  area        = nullptr;
        MapContentActorState* sourceActor = nullptr;
        MapDirectorState*     master      = nullptr;
        for (auto& candidate : session->contentAreas)
        {
            if (candidate.isFinished || (records && requesterId == sessionId && candidate.guildleveOwnerRemoved) || !candidate.warpComplete || candidate.ownerSessionId != sessionId || candidate.guildleveId == 0 ||
                candidate.registrationGeneration == 0 || (!candidate.guildleveOwnerRemoved && (!CharacterInContentScope(*session, candidate) || candidate.parentZoneId != session->character->EffectiveZoneId())))
            {
                continue;
            }
            auto* director = FindGuildleveDirector(*session, candidate.guildleveDirectorActorId);
            if (!director || !director->isOwned || !director->isStarted || director->registrationGeneration == 0 ||
                director->guildleve->guildleveId != candidate.guildleveId ||
                director->guildleve->attemptCount != candidate.guildleveAttemptCount)
            {
                continue;
            }
            if (records)
            {
                auto found = std::find_if(candidate.spawnedActors.begin(), candidate.spawnedActors.end(), [actorId](const auto& actor)
                                          {
                                              return actor.actorId == actorId;
                                          });
                if (found == candidate.spawnedActors.end() || found->isBattleNpc || found->registrationGeneration == 0 ||
                    found->contentAreaId != candidate.contentAreaId || found->className != "PopulaceStandard")
                {
                    continue;
                }
                sourceActor = &*found;
            }
            else if (director->actorId != actorId)
            {
                continue;
            }
            if (area)
            {
                return stateValue("held");
            }
            area   = &candidate;
            master = director;
        }
        if (!area || !master || !luaRuntime_)
        {
            return stateValue("held");
        }
        const auto definition = luaRuntime_->FindGuildleveDefinition(area->guildleveId);
        if (!definition || !definition->catalog.placement || definition->contentScript != area->contentScript ||
            definition->directorPath != master->scriptPath || definition->catalog.timeLimit == 0)
        {
            return stateValue("held");
        }
        const auto placement  = definition->catalog.placement;
        const bool tutorial   = placement->objectiveMode == data::guildleves::ObjectiveMode::Tutorial;
        const bool collection = placement->objectiveMode == data::guildleves::ObjectiveMode::Collect;
        if ((!tutorial && !collection && placement->objectiveMode != data::guildleves::ObjectiveMode::Interact) ||
            !placement->interactionSources || placement->interactionSources->empty() || placement->contentAreaName != area->areaName)
        {
            return stateValue("held");
        }
        const auto&                     sources = *placement->interactionSources;
        std::vector<std::uint8_t>       slots;
        std::vector<InventoryOperation> stageOutputs;
        std::optional<std::uint16_t>    stage;
        for (std::size_t index = 0; index < sources.size(); ++index)
        {
            const auto& source = sources[index];
            if (source.stageIndex != index || source.markerIndex >= placement->markers.size() ||
                (collection ? source.itemId == 0 || source.quantity != 1 || source.aimSlot >= 4 : source.itemId != 0 || source.quantity != 0 || source.aimSlot != (tutorial ? 255 : 0)))
            {
                return stateValue("held");
            }
            slots.push_back(source.aimSlot);
            if (collection)
            {
                const auto                         item = luaRuntime_->FindItemData(source.itemId);
                const std::array<std::uint32_t, 4> itemIds{ definition->catalog.item1, definition->catalog.item2, definition->catalog.item3, definition->catalog.item4 };
                if (!item || item->itemId != itemIds[source.aimSlot] || item->isRare)
                {
                    return stateValue("held");
                }
                InventoryOperation output;
                output.packageId   = kCharacterItemPackageNormal;
                output.itemId      = item->itemId;
                output.quantity    = source.quantity;
                output.maxStack    = item->maxStack;
                output.isExclusive = item->isExclusive;
                stageOutputs.push_back(output);
            }
            if (records && source.actorClassId == sourceActor->actorClassId && source.uniqueId == sourceActor->uniqueId)
            {
                if (stage)
                {
                    return stateValue("held");
                }
                const auto& marker = placement->markers[source.markerIndex];
                if (marker.zoneId != area->parentZoneId || sourceActor->position.x != marker.x ||
                    sourceActor->position.y != marker.y || sourceActor->position.z != marker.z ||
                    std::count_if(area->spawnedActors.begin(), area->spawnedActors.end(), [&](const auto& actor)
                                  {
                                      return actor.uniqueId == source.uniqueId;
                                  }) != 1)
                {
                    return stateValue("held");
                }
                stage = source.stageIndex;
            }
        }
        if (records && !stage)
        {
            return stateValue("held");
        }
        auto* journal = FindRegionalGuildleve(*session, area->guildleveId);
        if (!journal || journal->attemptCount != area->guildleveAttemptCount)
        {
            return stateValue("held");
        }
        if (master->guildleve->phase == MapDirectorState::Guildleve::Phase::Completed && journal->state == State::Completed && !master->guildleve->pendingTerminalJournal)
        {
            return stateValue("completed");
        }
        if (master->guildleve->phase == MapDirectorState::Guildleve::Phase::Failed && journal->state == State::Failed && !master->guildleve->pendingTerminalJournal)
        {
            return stateValue("failed");
        }
        MapLuaRuntimeStatus status;
        status.sessionId   = sessionId;
        status.characterId = session->character->id;
        status.zoneId      = area->parentZoneId;
        if (master->guildleve->pendingTerminalJournal)
        {
            // Tick owns the bounded retry cadence and frozen Q1 snapshot.
            return stateValue("held");
        }
        if (master->guildleve->phase != MapDirectorState::Guildleve::Phase::Started || journal->state != State::Active ||
            master->guildleve->startTime != journal->startTime)
        {
            return stateValue("held");
        }
        const std::uint64_t deadline = static_cast<std::uint64_t>(journal->startTime) + definition->catalog.timeLimit * 60U;
        if (deadline > std::numeric_limits<std::uint32_t>::max())
        {
            return stateValue("held");
        }
        const auto areaId           = area->contentAreaId;
        const auto areaGeneration   = area->registrationGeneration;
        const auto masterId         = master->actorId;
        const auto masterGeneration = master->registrationGeneration;
        const auto sourceGeneration = records ? sourceActor->registrationGeneration : 0;
        const auto sourceClass      = records ? sourceActor->actorClassId : 0;
        const auto sourceUniqueId   = records ? sourceActor->uniqueId : std::string();
        const auto quote            = *journal;
        if (collection && (session->airshipInventoryStatus != AirshipInventoryStatus::Current ||
                           session->normalLootInventoryUnknown || session->materiaConversionInventoryUnknown || session->synthesisReloadPending ||
                           session->guildleveRewardReloadPending || session->craftingFacilityReloadPending))
        {
            return stateValue("held");
        }
        const bool collectionReloadWasPending = session->guildleveItemReloadPending;
        session->guildleveInteractionSaving   = true;
        GuildleveInteractionProgress progress;
        std::optional<CharacterCore> collectionCharacter;
        InventorySaveResult          collectionResultCode = InventorySaveResult::NotSaved;
        if (collection)
        {
            session->guildleveItemReloadPending = true;
            GuildleveCollectionStageRequest request{ quote, slots, stageOutputs, records ? stage : std::nullopt, static_cast<std::uint32_t>(deadline) };
            auto                            saved = AcquireGuildleveCollectionStage(session->character->id, request);
            progress                              = saved.progress;
            collectionResultCode                  = saved.items.resultCode;
            collectionCharacter                   = std::move(saved.items.character);
        }
        else
        {
            progress = records ? RecordGuildleveInteractionStage(session->character->id, quote, slots, *stage, static_cast<std::uint32_t>(deadline))
                               : ReadGuildleveInteractionProgress(session->character->id, quote, slots, static_cast<std::uint32_t>(deadline));
        }
        session = sessions_.GetSession(sessionId);
        if (!session || session->registrationGeneration != sessionGeneration || !session->character)
        {
            return stateValue("held");
        }
        session->guildleveInteractionSaving = false;
        if (collection)
        {
            session->guildleveItemReloadPending = collectionReloadWasPending || collectionResultCode != InventorySaveResult::NotSaved;
        }
        area                         = FindContentArea(*session, areaId);
        master                       = FindGuildleveDirector(*session, masterId);
        sourceActor                  = records ? FindContentActor(*session, actorId) : nullptr;
        journal                      = FindRegionalGuildleve(*session, quote.guildleveId);
        const auto currentDefinition = luaRuntime_->FindGuildleveDefinition(quote.guildleveId);
        if (!area || area->registrationGeneration != areaGeneration || area->isFinished || !area->warpComplete ||
            area->ownerSessionId != sessionId || area->guildleveDirectorActorId != masterId ||
            area->guildleveId != quote.guildleveId || area->guildleveAttemptCount != quote.attemptCount ||
            (!area->guildleveOwnerRemoved && (!CharacterInContentScope(*session, *area) || area->parentZoneId != session->character->EffectiveZoneId())) ||
            !master || master->registrationGeneration != masterGeneration || master->guildleve->pendingTerminalJournal ||
            master->guildleve->guildleveId != quote.guildleveId || master->guildleve->attemptCount != quote.attemptCount ||
            !journal || journal->attemptCount != quote.attemptCount || !currentDefinition || currentDefinition->catalog.placement != placement ||
            currentDefinition->contentScript != definition->contentScript || currentDefinition->directorPath != definition->directorPath ||
            (records && (!sessions_.GetSession(requesterId) || sessions_.GetSession(requesterId)->registrationGeneration != requesterGeneration ||
                         sessions_.GetSession(requesterId)->currentEventOwner != eventOwner || !sourceActor || sourceActor->registrationGeneration != sourceGeneration ||
                         sourceActor->actorClassId != sourceClass || sourceActor->uniqueId != sourceUniqueId)))
        {
            return stateValue("held");
        }
        if (!progress.save.Succeeded())
        {
            result.characterRepositoryError = progress.save.error;
            return stateValue("held");
        }
        if (collection)
        {
            std::vector<protocol::SubPacket> sends;
            if (!collectionCharacter || !BuildInventoryResync(session->ActorId(), *collectionCharacter, *session->character, sends))
            {
                session->guildleveItemReloadPending = true;
                return stateValue("held");
            }
            ApplyAirshipInventory(*session->character, *collectionCharacter, collectionCharacter->nextGeneratedServerItemIdFloor);
            session->guildleveItemReloadPending = false;
            result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(sends.begin()), std::make_move_iterator(sends.end()));
        }
        *journal             = progress.journal;
        const auto rowValues = AdvanceGuildleveRows(*master->guildleve, journal->aimCurrent);
        if (!rowValues.empty() && !AppendLuaActionResult(result, status, SetActorPropertyValues(sessionId, masterId, protocol::map::kGuildleveInfoTarget, rowValues), "GuildleveInteraction"))
        {
            return stateValue("held");
        }
        if (progress.stageCount == sources.size())
        {
            if (progress.lastRecordedAt == 0 || journal->aimCurrent != journal->aimTargets)
            {
                return stateValue("held");
            }
            auto terminal = *journal;
            terminal.SetAttemptState(State::Completed);
            terminal.startTime                        = 0;
            terminal.completionTime                   = progress.lastRecordedAt;
            master->guildleve->pendingTerminalJournal = terminal;
            if (!SaveGuildleveTerminal(result, status, *session, *master))
            {
                return stateValue("held");
            }
            return stateValue("completed");
        }
        return stateValue("active");
    };
}

bool MapRuntime::RecoverGuildleveReward(MapRuntimeResult& result, std::uint32_t id)
{
    auto* live = sessions_.GetSession(id);
    if (!live || !live->character || outerGenericVars_ || live->guildleveRewardSaving)
    {
        return false;
    }
    if (!live->guildleveRewardReloadPending)
    {
        return true;
    }
    const auto generation = live->registrationGeneration;
    auto       loaded     = LoadSynthesisCharacterFenced(live->character->id);
    live                  = sessions_.GetSession(id);
    if (!loaded.Succeeded() || !live || !live->character || live->registrationGeneration != generation)
    {
        return false;
    }
    MapSession copy = *live;
    ApplyAirshipInventory(*copy.character, *loaded.character, live->character->nextGeneratedServerItemIdFloor);
    copy.character->classExperience    = loaded.character->classExperience;
    copy.character->classLevels        = loaded.character->classLevels;
    copy.character->regionalGuildleves = loaded.character->regionalGuildleves;
    copy.character->hotbar             = loaded.character->hotbar;
    // Keep rested EXP that accrued since the last save.
    copy.character->restBonus           = std::max(live->character->restBonus, loaded.character->restBonus);
    copy.character->restBonusCheckpoint = std::max(live->character->restBonusCheckpoint, loaded.character->restBonusCheckpoint);
    if (!RecalculateCharacterStats(*copy.character))
    {
        return false;
    }
    RefreshRestedExperienceRate(*copy.character);
    RefreshBonusPointPolicy(copy);
    std::vector<protocol::SubPacket> sends;
    if (!BuildInventoryResync(copy.ActorId(), *copy.character, *live->character, sends) ||
        !AppendCharaExperienceRefresh(sends, *copy.character) || !AppendPlayerStatProperties(sends, copy))
    {
        return false;
    }
    for (const auto& journal : copy.character->regionalGuildleves)
    {
        auto packet = BuildRegionalGuildleveUpdatePacket(copy.ActorId(), journal);
        if (!packet)
        {
            return false;
        }
        sends.push_back(std::move(*packet));
    }
    auto& current = *live->character;
    auto& saved   = *copy.character;
    ApplyAirshipInventory(current, saved, saved.nextGeneratedServerItemIdFloor);
    current.classExperience          = saved.classExperience;
    current.classLevels              = saved.classLevels;
    current.regionalGuildleves       = std::move(saved.regionalGuildleves);
    current.hotbar                   = std::move(saved.hotbar);
    current.parameters               = saved.parameters;
    current.battleTemp               = saved.battleTemp;
    current.foodBonuses              = saved.foodBonuses;
    current.attributeMedicineBonuses = saved.attributeMedicineBonuses;
    current.restBonus                = saved.restBonus;
    current.restBonusCheckpoint      = saved.restBonusCheckpoint;
    current.restBonusExpRate         = saved.restBonusExpRate;
    live->bonusPointBudget           = copy.bonusPointBudget;
    live->bonusPointCap              = copy.bonusPointCap;
    live->charaExperienceStep        = 0;
    live->charaExperiencePosition    = 0;
    CopyPlayerParametersToBattleEntity(current.parameters, *live);
    live->guildleveRewardReloadPending = false;
    result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(sends.begin()), std::make_move_iterator(sends.end()));
    return true;
}

MapLuaGuildleveRewardHandler MapRuntime::MakeGuildleveRewardHandlerForSession(
    MapRuntimeResult& result, const MapSession& owner, std::uint32_t eventOwner)
{
    const auto id         = owner.sessionId;
    const auto generation = owner.registrationGeneration;
    return [this, &result, id, generation, eventOwner](std::uint32_t actorId, std::string_view method, std::span<const lua::LuaHandleValue> arguments) -> std::optional<lua::LuaHandleValue>
    {
        using Value              = lua::LuaHandleValue;
        using State              = CharacterRegionalGuildleve::AttemptState;
        auto*      live          = sessions_.GetSession(id);
        const bool isAchievement = method == "unlockAchievementCategory" || method == "claimAchievementReward";
        if (!live || !live->character || live->registrationGeneration != generation || live->character->id != actorId ||
            eventOwner == 0 || live->currentEventOwner != eventOwner || outerGenericVars_)
        {
            if (isAchievement)
            {
                return Value();
            }
            if (method == "openGuildleveBonusChest")
            {
                return Value(static_cast<double>(GuildleveBonusChestOpenResult::Busy));
            }
            return Value(false);
        }
        if (isAchievement)
        {
            const auto* category = arguments.size() == 1 ? std::get_if<double>(&arguments[0].value) : nullptr;
            if (category == nullptr || *category < 0 || *category > 2000)
            {
                return Value();
            }
            const auto categoryId = static_cast<std::uint32_t>(*category);
            if (method == "claimAchievementReward")
            {
                return ClaimAchievementReward(*live, categoryId, result.clientSends);
            }
            const auto unlocked = UnlockAchievementCategory(*live, categoryId, result.clientSends);
            return unlocked ? Value(*unlocked) : Value();
        }
        if (method == "openGuildleveBonusChest")
        {
            return Value(static_cast<double>(arguments.empty() ? OpenGuildleveBonusChest(*live, eventOwner) : GuildleveBonusChestOpenResult::NotEligible));
        }
        if (method == "joinLeaderGuildleve")
        {
            const bool checkOnly = arguments.size() == 1 && std::holds_alternative<bool>(arguments[0].value) && std::get<bool>(arguments[0].value);
            return Value((arguments.empty() || checkOnly) && JoinLeaderGuildleve(*live, checkOnly));
        }
        if (method == "linkLeaderGuildleve")
        {
            const bool checkOnly = arguments.size() == 1 && std::holds_alternative<bool>(arguments[0].value) && std::get<bool>(arguments[0].value);
            return Value((arguments.empty() || checkOnly) && LinkLeaderGuildleve(*live, checkOnly));
        }
        if (method == "getLocalGuildleveDeliveries" || method == "claimLocalGuildleveReward" || method == "abandonLocalGuildleve")
        {
            if (!luaRuntime_ || live->localGuildleveSaving || live->synthesisReloadPending || live->synthesisTransaction ||
                live->character->currentPrivateArea)
            {
                return Value(false);
            }
            const auto definitions = luaRuntime_->LocalGuildleveDefinitions();
            if (definitions.empty() || !AirshipInventoryReady(*live))
            {
                return Value(false);
            }
            const bool abandon      = method == "abandonLocalGuildleve";
            const auto eventType    = live->currentEventType;
            const auto eventName    = live->currentEventName;
            const auto eventCodes   = live->currentEventServerCodes;
            const auto eventUnknown = live->currentEventUnknown;
            const auto zoneId       = live->character->EffectiveZoneId();
            const auto coroutine    = live->eventCoroutineWait ? live->eventCoroutineWait->coroutineId : (live->backgroundCoroutineWait ? live->backgroundCoroutineWait->coroutineId : 0);
            auto       ownsEvent    = [&]()
            {
                live = sessions_.GetSession(id);
                return live && live->character && live->registrationGeneration == generation && live->character->id == actorId &&
                       live->currentEventOwner == eventOwner && live->currentEventType == eventType && live->currentEventName == eventName &&
                       live->currentEventServerCodes == eventCodes && live->currentEventUnknown == eventUnknown &&
                       !live->character->currentPrivateArea && live->character->EffectiveZoneId() == zoneId && !outerGenericVars_ &&
                       (live->eventCoroutineWait ? live->eventCoroutineWait->coroutineId : (live->backgroundCoroutineWait ? live->backgroundCoroutineWait->coroutineId : 0)) == coroutine;
            };
            std::optional<ScriptActorSpawnDefinition> contact;
            for (const auto& actor : forcedInstanceActorSpawn_)
            {
                if (actor.actorId == eventOwner && actor.zoneId == live->character->EffectiveZoneId() &&
                    actor.privateAreaName.empty() && !actor.isPrivateArea && !actor.customDisplayName && actor.displayNameId &&
                    actor.displayNameId != 0xFFFFFFFFU)
                {
                    if (contact)
                    {
                        return Value(false);
                    }
                    contact = actor;
                }
            }
            const auto contactGeneration = contact ? contact->registrationGeneration : 0;
            auto       matchingContact   = [&](const MapLuaLocalGuildleveEntry& source)
            {
                if (!ownsEvent() || !IsActorStreamed(*live, eventOwner) || !contact || live->currentEventType != 1 || contact->displayNameId != source.deliveryDisplayName ||
                    std::count_if(forcedInstanceActorSpawn_.begin(), forcedInstanceActorSpawn_.end(), [&](const auto& actor)
                                  {
                                      return actor.actorId == eventOwner && actor.registrationGeneration == contactGeneration && actor.zoneId == zoneId &&
                                             actor.privateAreaName.empty() && !actor.isPrivateArea && !actor.customDisplayName && actor.displayNameId == source.deliveryDisplayName &&
                                             actor.actorClassId == contact->actorClassId && actor.classPath == contact->classPath &&
                                             actor.position.x == contact->position.x && actor.position.y == contact->position.y && actor.position.z == contact->position.z;
                                  }) != 1)
                {
                    return false;
                }
                const auto&  position = live->character->position;
                const double dx       = position.x - contact->position.x;
                const double dz       = position.z - contact->position.z;
                return dx * dx + dz * dz < 49.0;
            };
            if (abandon && eventOwner != (kCharacterGuildleveQuestPrefix | 24241U))
            {
                return Value(false);
            }
            if (method == "getLocalGuildleveDeliveries")
            {
                if (!arguments.empty())
                {
                    return Value(false);
                }
                const auto                    owned = live->character->localGuildleves;
                std::map<std::int64_t, Value> rows;
                for (const auto& entry : owned)
                {
                    if (!entry.attempt || entry.attempt->state != CharacterLocalGuildleveAttempt::State::Completed)
                    {
                        continue;
                    }
                    const auto source = std::find_if(definitions.begin(), definitions.end(), [&](const auto& row)
                                                     {
                                                         return row.guildleveId == entry.questId;
                                                     });
                    if (source == definitions.end() || !matchingContact(*source))
                    {
                        continue;
                    }
                    const auto snapshot = ReadLocalGuildleveCraftSnapshot(actorId, entry.questId, definitions);
                    live                = sessions_.GetSession(id);
                    if (!live || !live->character || live->registrationGeneration != generation || live->character->id != actorId ||
                        !matchingContact(*source) || !snapshot.applied || !snapshot.appraisalReady || !snapshot.journal.attempt ||
                        snapshot.journal.attempt->generation != entry.attempt->generation || snapshot.journal.attempt->variant != entry.attempt->variant ||
                        snapshot.journal.attempt->state != CharacterLocalGuildleveAttempt::State::Completed ||
                        std::any_of(snapshot.receipts.begin(), snapshot.receipts.end(), [](const auto& row)
                                    {
                                        return row.outcome == LocalGuildleveCraftReceipt::Outcome::Reserved;
                                    }))
                    {
                        return Value(false);
                    }
                    rows.emplace(static_cast<std::int64_t>(rows.size() + 1), Value::Table({ { "quest", Value::Reference(lua::LuaHandleKey::Quest({ actorId, entry.questId })) }, { "guildleveId", static_cast<double>(entry.questId) }, { "variant", static_cast<double>(entry.attempt->variant) }, { "generation", std::to_string(entry.attempt->generation) }, { "commissionId", static_cast<double>(snapshot.commissionId) } }));
                }
                return Value::Table({}, std::move(rows));
            }
            if (arguments.size() != 4)
            {
                return Value(false);
            }
            const auto    guildleveId       = DolUnsigned<std::uint32_t>(arguments[0]);
            const auto    variant           = DolUnsigned<std::uint8_t>(arguments[1]);
            const auto    text              = std::get_if<std::string>(&arguments[2].value);
            const auto    commission        = DolUnsigned<std::uint32_t>(arguments[3]);
            std::uint64_t attemptGeneration = 0;
            if (!guildleveId || !variant || *variant < 1 || *variant > 4 || !text || !commission || !*commission)
            {
                return Value(false);
            }
            const auto parsed = std::from_chars(text->data(), text->data() + text->size(), attemptGeneration);
            if (parsed.ec != std::errc{} || parsed.ptr != text->data() + text->size() || !attemptGeneration || *text != std::to_string(attemptGeneration))
            {
                return Value(false);
            }
            const auto source = std::find_if(definitions.begin(), definitions.end(), [&](const auto& row)
                                             {
                                                 return row.guildleveId == *guildleveId;
                                             });
            if (source == definitions.end() || (!abandon && !matchingContact(*source)))
            {
                return Value(false);
            }
            std::optional<LocalGuildleveTerminalReceipt> stored;
            if (!ReadLocalGuildleveTerminalReceipt(actorId, *commission, definitions, stored))
            {
                return Value(false);
            }
            LocalGuildleveTerminalReceipt expected;
            if (stored)
            {
                expected = *stored;
            }
            else
            {
                const auto snapshot = ReadLocalGuildleveCraftSnapshot(actorId, *guildleveId, definitions);
                if (!snapshot.applied || !snapshot.journal.attempt || snapshot.commissionId != *commission ||
                    (!abandon && (!snapshot.appraisalReady || !snapshot.rewardFrozen)))
                {
                    return Value(false);
                }
                expected = { snapshot.commissionId, snapshot.journal, snapshot.firstGeneration, abandon ? LocalGuildleveTerminalReceipt::Outcome::Abandoned : LocalGuildleveTerminalReceipt::Outcome::Delivered, abandon ? 0U : snapshot.rewardItemId, abandon ? 0U : snapshot.plannedRewardQuantity };
            }
            if (!expected.journal.attempt || expected.journal.questId != *guildleveId || expected.journal.attempt->variant != *variant ||
                expected.journal.attempt->generation != attemptGeneration ||
                expected.outcome != (abandon ? LocalGuildleveTerminalReceipt::Outcome::Abandoned : LocalGuildleveTerminalReceipt::Outcome::Delivered))
            {
                return Value(false);
            }
            live = sessions_.GetSession(id);
            if (!ownsEvent() || (!abandon && !matchingContact(*source)) || live->localGuildleveSaving || live->synthesisReloadPending || live->synthesisTransaction)
            {
                return Value(false);
            }
            if (stored)
            {
                if (std::any_of(live->character->localGuildleves.begin(), live->character->localGuildleves.end(), [&](const auto& row)
                                {
                                    return row.questId == *guildleveId && row.attempt && row.attempt->variant == *variant && row.attempt->generation == attemptGeneration;
                                }))
                {
                    Inventory().MarkSynthesisReload(*live, false);
                    return Value(false);
                }
                return Value(true);
            }
            MapSession                      copy = *live;
            std::vector<InventoryOperation> grants;
            if (expected.rewardQuantity)
            {
                if (expected.rewardQuantity > std::numeric_limits<std::uint32_t>::max())
                {
                    return Value(false);
                }
                const auto item = luaRuntime_->FindItemData(expected.rewardItemId);
                if (!item || !item->maxStack)
                {
                    return Value(false);
                }
                InventoryOperation grant;
                grant.itemId      = expected.rewardItemId;
                grant.quantity    = static_cast<std::uint32_t>(expected.rewardQuantity);
                grant.quality     = 1;
                grant.packageId   = grant.itemId >= 1000000 && grant.itemId <= 1999999 ? kCharacterItemPackageCurrencyCrystals : grant.itemId >= 2000001 && grant.itemId <= 2002048 ? kCharacterItemPackageKeyItems
                                                                                                                                                                                    : kCharacterItemPackageNormal;
                grant.maxStack    = item->maxStack;
                grant.isRare      = item->isRare;
                grant.isExclusive = item->isExclusive;
                if (item->durability)
                {
                    CharacterItemModifiers modifiers;
                    modifiers.durability = item->durability;
                    grant.modifiers      = modifiers;
                }
                grants.push_back(grant);
            }
            auto planned = ApplyInventoryOperations(*copy.character, actorId, grants);
            if (!planned.Succeeded())
            {
                return Value(false);
            }
            live->character->nextGeneratedServerItemIdFloor = std::max(live->character->nextGeneratedServerItemIdFloor,
                                                                       copy.character->nextGeneratedServerItemIdFloor);
            Inventory().MarkSynthesisReload(*live, false);
            Inventory().synthesisReloads_.at(actorId).saving = true;
            live->localGuildleveSaving                       = true;
            LocalCraftSaveScope scope{ sessions_, id, generation, [this, actorId]()
                                       {
                                           if (const auto found = Inventory().synthesisReloads_.find(actorId); found != Inventory().synthesisReloads_.end())
                                           {
                                               found->second.saving = false;
                                           }
                                       } };
            InventorySaveResult resultCode = InventorySaveResult::NotSaved;
            bool                replayed   = false;
            const auto          saved      = SaveLocalGuildleveTerminal(actorId, expected, definitions, planned.stateChanges, resultCode, replayed);
            live                           = sessions_.GetSession(id);
            if (!live || !live->character || live->registrationGeneration != generation || live->character->id != actorId)
            {
                return Value(false);
            }
            live->character->nextGeneratedServerItemIdFloor = std::max(live->character->nextGeneratedServerItemIdFloor,
                                                                       copy.character->nextGeneratedServerItemIdFloor);
            if (const auto reload = Inventory().synthesisReloads_.find(actorId); reload != Inventory().synthesisReloads_.end())
            {
                reload->second.reservedItemIdFloor = live->character->nextGeneratedServerItemIdFloor;
            }
            if (resultCode == InventorySaveResult::Unknown || !ownsEvent() || (!abandon && !matchingContact(*source)))
            {
                return Value(false);
            }
            Inventory().synthesisReloads_.erase(actorId);
            live->synthesisReloadPending = false;
            if (!saved.Succeeded() || resultCode != InventorySaveResult::Saved)
            {
                return Value(false);
            }
            if (replayed)
            {
                Inventory().MarkSynthesisReload(*live, false);
                return Value(false);
            }
            if (!abandon)
            {
                const auto gil = expected.rewardItemId == kGilItemId ? static_cast<std::uint32_t>(expected.rewardQuantity) : 0U;
                if (!UpdateAchievements(*live, LevequestAchievementChanges(LevequestKind::Local, gil), result.clientSends))
                {
                    ShowErrorFmt("levequest achievement update failed for character {}", actorId);
                }
            }
            ApplyAirshipInventory(*live->character, *copy.character, copy.character->nextGeneratedServerItemIdFloor);
            std::erase_if(live->character->localGuildleves, [&](const auto& row)
                          {
                              return row.slot == expected.journal.slot && row.questId == *guildleveId && row.attempt &&
                                     row.attempt->variant == *variant && row.attempt->generation == attemptGeneration;
                          });
            const auto packet = BuildLocalGuildleveClearPacket(actorId, expected.journal.slot);
            if (packet)
            {
                result.clientSends.push_back(*packet);
            }
            result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(planned.clientSends.begin()), std::make_move_iterator(planned.clientSends.end()));
            luaPlayersInWorldStale_ = true;
            // Dialogue remains owned by the source NPC caller. The inventory and
            // local slot are projected only after the one saved terminal claim.
            return Value(true);
        }
        bool aetheryte = false;
        bool warpPoint = false;
        if (scriptActorLookup_)
        {
            if (const auto* actor = scriptActorLookup_->FindByActorId(eventOwner))
            {
                aetheryte = actor->spawn.zoneId == live->character->EffectiveZoneId() &&
                            (actor->spawn.classPath == "/Chara/Npc/Object/Aetheryte/AetheryteParent" ||
                             actor->spawn.classPath == "/Chara/Npc/Object/Aetheryte/AetheryteChild");
            }
        }
        if (const auto* actor = FindContentActor(*live, eventOwner))
        {
            warpPoint = actor->actorClassId == 1200040 && actor->classPath == "/chara/npc/object/GuildleveWarpPoint";
        }
        const auto* shared = ResolveParticipantArea(*live);
        if (shared && shared->guildleveId != 0)
        {
            warpPoint = std::any_of(shared->spawnedActors.begin(), shared->spawnedActors.end(), [eventOwner](const auto& actor)
                                    {
                                        return actor.actorId == eventOwner && actor.actorClassId == 1200040 && actor.classPath == "/chara/npc/object/GuildleveWarpPoint";
                                    });
        }
        if (!aetheryte && !warpPoint)
        {
            return Value(false);
        }
        if (!RecoverGuildleveReward(result, id))
        {
            return Value(false);
        }
        live = sessions_.GetSession(id);
        if (!live || !live->character || live->registrationGeneration != generation || !AirshipInventoryReady(*live))
        {
            return Value(false);
        }
        auto currentDirector = [&]() -> MapDirectorState*
        {
            for (auto& director : live->directors)
            {
                if (director.isOwned && director.guildleve)
                {
                    return &director;
                }
            }
            return nullptr;
        };
        // A saved, finished run does not hold back the aetheryte claim.
        auto unsettledRun = [&]
        {
            const auto* director = currentDirector();
            return director && (director->guildleve->phase != MapDirectorState::Guildleve::Phase::Completed ||
                                director->guildleve->pendingTerminalJournal);
        };
        // The faction and credits the leve's catalog entry pays on a first claimed completion.
        // Other leves pay zero.
        auto catalogAward = [this](const CharacterRegionalGuildleve& entry) -> data::guildleves::FactionRules
        {
            const auto definition = luaRuntime_ ? luaRuntime_->FindGuildleveDefinition(entry.guildleveId) : std::nullopt;
            return definition ? data::guildleves::FactionCreditAward(definition->catalog) : data::guildleves::FactionRules{ 0, 0, std::nullopt };
        };
        // The credits the reward screen shows: none once an earlier attempt was claimed. The claim decides again
        // inside its transaction; a failed read here refuses the preview rather than showing a wrong amount.
        auto factionAward = [&catalogAward, actorId](const CharacterRegionalGuildleve& entry) -> std::optional<data::guildleves::FactionRules>
        {
            auto rules = catalogAward(entry);
            if (entry.rewardClaimed)
            {
                rules.creditReward = 0;
                return rules;
            }
            const auto first = IsFirstClaimedCompletion(actorId, entry.guildleveId, entry.attemptCount);
            if (!first)
            {
                return std::nullopt;
            }
            if (!*first)
            {
                rules.creditReward = 0;
            }
            return rules;
        };
        auto reward = [this, &factionAward](const CharacterRegionalGuildleve& entry, std::uint32_t elapsedSeconds = 0) -> std::optional<Value>
        {
            const auto award = factionAward(entry);
            if (!award)
            {
                return std::nullopt;
            }
            const auto& faction = *award;
            // The window splits the saved gil into its parts.
            // Whatever the formula cannot place is completion gil.
            data::guildleves::RewardBreakdown parts;
            if (const auto definition = luaRuntime_ ? luaRuntime_->FindGuildleveDefinition(entry.guildleveId) : std::nullopt)
            {
                parts = data::guildleves::CompletionReward(definition->catalog, data::guildleves::FindRewardRow(data::guildleves::LoadRewardTable(), entry.guildleveId), static_cast<std::uint8_t>(entry.difficulty + 1), elapsedSeconds, data::guildleves::RewardShare::Full, 0);
            }
            const std::uint64_t placed = static_cast<std::uint64_t>(parts.levequestGil) + parts.difficultyBonusGil + parts.factionBonusGil;
            if (placed > entry.rewardGil)
            {
                parts = {};
            }
            parts.completionGil = static_cast<std::uint32_t>(entry.rewardGil - (placed > entry.rewardGil ? 0 : placed));
            // Display slots: the levequest gil as the gil item, then the offer items, two at most.
            std::vector<std::pair<std::uint32_t, std::uint32_t>> slots;
            if (parts.levequestGil != 0)
            {
                slots.emplace_back(kGilItemId, parts.levequestGil);
            }
            if (const auto* offer = FindGuildlevePublisherReward(entry.guildleveId))
            {
                for (const auto& [itemId, quantity] : { std::pair{ offer->item1, offer->quantity1 }, std::pair{ offer->item2, offer->quantity2 } })
                {
                    if (slots.size() < 2 && itemId != 0 && itemId != kGilItemId && quantity != 0)
                    {
                        slots.emplace_back(itemId, quantity);
                    }
                }
            }
            slots.resize(2);
            return Value::Table({ { "guildleveId", static_cast<double>(entry.guildleveId) },
                                  { "completionGil", static_cast<double>(parts.completionGil) },
                                  { "difficultyBonusGil", static_cast<double>(parts.difficultyBonusGil) },
                                  { "factionBonusGil", static_cast<double>(parts.factionBonusGil) },
                                  { "rewardItem1", static_cast<double>(slots[0].first) },
                                  { "rewardQuantity1", static_cast<double>(slots[0].second) },
                                  { "rewardItem2", static_cast<double>(slots[1].first) },
                                  { "rewardQuantity2", static_cast<double>(slots[1].second) },
                                  { "attemptCount", static_cast<double>(entry.attemptCount) },
                                  { "gil", static_cast<double>(entry.rewardGil) },
                                  { "experience", static_cast<double>(entry.rewardExp) },
                                  { "completionTime", static_cast<double>(entry.completionTime) },
                                  { "elapsedSeconds", static_cast<double>(elapsedSeconds != 0 ? elapsedSeconds : entry.clearSeconds) },
                                  { "difficulty", static_cast<double>(entry.difficulty) },
                                  { "claimed", entry.rewardClaimed },
                                  { "factionId", static_cast<double>(faction.id) },
                                  { "factionCredit", static_cast<double>(faction.creditReward) } });
        };
        auto pending = [](const CharacterRegionalGuildleve& entry)
        {
            return entry.state == State::Completed && !entry.rewardClaimed && (entry.rewardGil != 0 || entry.rewardExp != 0);
        };
        if (method == "getPendingGuildleveRewards")
        {
            if (!aetheryte || !arguments.empty() || unsettledRun())
            {
                return Value::Table({});
            }
            auto entries = live->character->regionalGuildleves;
            std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b)
                      {
                          return a.guildleveId < b.guildleveId;
                      });
            std::map<std::int64_t, Value> rows;
            for (const auto& entry : entries)
            {
                if (pending(entry))
                {
                    if (auto row = reward(entry))
                    {
                        rows.emplace(static_cast<std::int64_t>(rows.size() + 1), std::move(*row));
                    }
                }
            }
            return Value::Table({}, std::move(rows));
        }
        if (arguments.size() != 2)
        {
            return Value(false);
        }
        const auto guildleveId  = DolUnsigned<std::uint16_t>(arguments[0]);
        const auto attemptCount = DolUnsigned<std::uint16_t>(arguments[1]);
        if (!guildleveId || !attemptCount || *attemptCount == 0)
        {
            return Value(false);
        }
        const auto found = std::find_if(live->character->regionalGuildleves.begin(), live->character->regionalGuildleves.end(), [&](const auto& entry)
                                        {
                                            return entry.guildleveId == *guildleveId && entry.attemptCount == *attemptCount;
                                        });
        if (found == live->character->regionalGuildleves.end() || found->state != State::Completed ||
            (found->rewardGil == 0 && found->rewardExp == 0))
        {
            return Value();
        }
        std::uint32_t elapsedSeconds = 0;
        if (warpPoint)
        {
            const auto* director = currentDirector();
            if (!director || !director->guildleve || director->guildleve->guildleveId != *guildleveId ||
                director->guildleve->attemptCount != *attemptCount || director->guildleve->pendingTerminalJournal)
            {
                return Value(false);
            }
            const bool owned         = std::any_of(live->contentAreas.begin(), live->contentAreas.end(), [&](const auto& area)
                                                   {
                                               return area.ownerSessionId == id && area.guildleveDirectorActorId == director->actorId &&
                                                      area.guildleveId == *guildleveId && area.guildleveAttemptCount == *attemptCount &&
                                                      std::any_of(area.spawnedActors.begin(), area.spawnedActors.end(), [&](const auto& actor)
                                                                  {
                                                                      return actor.actorId == eventOwner;
                                                                  });
                                                   });
            const bool participating = shared && shared->guildleveId == *guildleveId &&
                                       std::any_of(shared->participants.begin(), shared->participants.end(), [id, attemptCount](const auto& participant)
                                                   {
                                                       return participant.sessionId == id && participant.guildleveAttemptCount == *attemptCount;
                                                   });
            if (!owned && !participating)
            {
                return Value(false);
            }
            // The live run's elapsed time; other claim points read the saved clear time.
            elapsedSeconds = director->guildleve->elapsedSeconds;
        }
        else if (unsettledRun())
        {
            return Value(false);
        }
        const auto quote = *found;
        if (method == "getGuildleveReward")
        {
            auto row = reward(quote, elapsedSeconds);
            return row ? std::move(*row) : Value(false);
        }
        // The claim pays from the catalog entry, so it waits until the definition resolves.
        if (method != "claimGuildleveReward" || !pending(quote) || !luaRuntime_ || !luaRuntime_->FindGuildleveDefinition(quote.guildleveId))
        {
            return Value(false);
        }
        MapSession                      copy = *live;
        std::vector<InventoryOperation> operations;
        if (!BuildGuildleveAttemptItemRemovals(*copy.character, quote.guildleveId, quote.attemptCount, operations).Succeeded())
        {
            return Value(false);
        }
        if (quote.rewardGil)
        {
            const auto* currency = FindCharacterItemPackage(*copy.character, kCharacterItemPackageCurrencyCrystals);
            if (!currency)
            {
                return Value(false);
            }
            std::uint64_t gil = 0;
            for (const auto& item : currency->items)
            {
                if (item.itemId == kGilItemId && item.quality == 1)
                {
                    gil += item.quantity;
                }
            }
            if (gil + quote.rewardGil > std::numeric_limits<std::uint32_t>::max())
            {
                return Value(false);
            }
            InventoryOperation grant;
            grant.packageId = kCharacterItemPackageCurrencyCrystals;
            grant.itemId    = kGilItemId;
            grant.quality   = 1;
            grant.quantity  = quote.rewardGil;
            operations.push_back(grant);
        }
        // The offer items the card and the reward window show are granted with the gil.
        std::vector<InventoryOperation> itemGrants;
        if (const auto* offer = FindGuildlevePublisherReward(quote.guildleveId))
        {
            for (const auto& [itemId, quantity] : { std::pair{ offer->item1, offer->quantity1 }, std::pair{ offer->item2, offer->quantity2 } })
            {
                if (itemId == 0 || itemId == kGilItemId || quantity == 0)
                {
                    continue;
                }
                const auto item = luaRuntime_->FindItemData(itemId);
                if (!item || !item->maxStack)
                {
                    return Value(false);
                }
                InventoryOperation grant;
                grant.itemId      = itemId;
                grant.quantity    = quantity;
                grant.quality     = 1;
                grant.packageId   = itemId >= 1000000 && itemId <= 1999999 ? kCharacterItemPackageCurrencyCrystals : itemId >= 2000001 && itemId <= 2002048 ? kCharacterItemPackageKeyItems
                                                                                                                                                            : kCharacterItemPackageNormal;
                grant.maxStack    = item->maxStack;
                grant.isRare      = item->isRare;
                grant.isExclusive = item->isExclusive;
                if (item->durability)
                {
                    CharacterItemModifiers modifiers;
                    modifiers.durability = item->durability;
                    grant.modifiers      = modifiers;
                }
                itemGrants.push_back(grant);
            }
        }
        operations.insert(operations.end(), itemGrants.begin(), itemGrants.end());
        // An offer item that does not fit, or a rare or exclusive one already held, refuses the
        // claim before anything changes, with the client's own text. Currency stacks are not unique.
        const auto refuse = [&](std::uint16_t textId, std::uint32_t itemId)
        {
            std::vector<std::uint8_t> params;
            if (itemId != 0)
            {
                protocol::game::support::AppendLuaInt32(params, static_cast<std::int32_t>(itemId));
                protocol::game::support::AppendLuaInt32(params, 1);
            }
            protocol::game::support::AppendLuaEnd(params);
            auto sent = SendGameMessage(id, actorId, kWorldMasterActorId, textId, protocol::map::kMessageTypeSystem, params);
            if (sent.error == EventRuntimeError::None)
            {
                result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(sent.clientSends.begin()), std::make_move_iterator(sent.clientSends.end()));
            }
            return Value(false);
        };
        for (const auto& grant : itemGrants)
        {
            const bool held = std::any_of(copy.character->itemPackages.begin(), copy.character->itemPackages.end(), [&grant](const auto& package)
                                          {
                                              return std::any_of(package.items.begin(), package.items.end(), [&grant](const auto& item)
                                                                 {
                                                                     return item.itemId == grant.itemId;
                                                                 });
                                          });
            if (grant.packageId != kCharacterItemPackageCurrencyCrystals && (grant.isRare || grant.isExclusive) && held)
            {
                return refuse(kUniqueItemLimitTextId, grant.itemId);
            }
        }
        CharacterCore trial = *copy.character;
        const auto    fit   = ApplyInventoryOperations(trial, actorId, operations);
        if (fit.error == InventoryOperationError::Full)
        {
            return refuse(kInventoryFullTextId, 0);
        }
        if (fit.error == InventoryOperationError::AlreadyHasUnique)
        {
            const auto unique = std::find_if(itemGrants.begin(), itemGrants.end(), [](const auto& grant)
                                             {
                                                 return grant.isRare;
                                             });
            return refuse(kUniqueItemLimitTextId, unique != itemGrants.end() ? unique->itemId : 0);
        }
        if (!fit.Succeeded())
        {
            return Value(false);
        }
        MapLuaRuntimeStatus status;
        status.sessionId         = id;
        status.sessionGeneration = generation;
        status.characterId       = actorId;
        MapLuaRuntimeAction action;
        action.expAmount                            = quote.expPaid ? 0U : quote.rewardExp;
        action.expReward                            = true;
        InventorySaveResult              resultCode = InventorySaveResult::NotSaved;
        MapRuntimeResult                 claimed;
        std::vector<protocol::SubPacket> inventorySends;
        // The live gate blocks reentrant inventory/EXP writes while the
        // copy is saved. The database claim bit owns repeats and relog.
        live->guildleveRewardReloadPending = true;
        live->guildleveRewardSaving        = true;
        // The save callback decides first completion inside the claim transaction and aborts it if that read fails.
        const auto payout     = catalogAward(quote);
        const auto definition = luaRuntime_->FindGuildleveDefinition(quote.guildleveId);
        // Regional leves pay faction credit too, so only the placement marks a faction leve.
        const bool                  factionLeve = definition && definition->catalog.placement && definition->catalog.placement->faction;
        const GuildleveFactionAward award{ payout.id, payout.creditReward };
        const ExperienceItemOutcome items{
            .operations      = operations,
            .guildleveReward = true,
            .save            = [before = *copy.character, &quote, award, &itemGrants](std::span<const ItemChange> changes, const CharacterExperienceProgress& progress)
            {
                CharacterTransactionResult saved;
                saved.save = SaveItemChangesWithGuildleveReward(before, quote, changes, progress, saved.outcome, award, itemGrants);
                return saved;
            }
        };
        const bool applied = ApplyPlayerExperienceWithItems(claimed, status, action, copy, items, inventorySends, resultCode);
        live               = sessions_.GetSession(id);
        if (!live || !live->character || live->registrationGeneration != generation)
        {
            return Value(false);
        }
        live->guildleveRewardSaving                     = false;
        live->character->nextGeneratedServerItemIdFloor = std::max(live->character->nextGeneratedServerItemIdFloor,
                                                                   copy.character->nextGeneratedServerItemIdFloor);
        // A fenced reload resolves either save outcome and publishes only
        // saved inventory, experience and journal state.
        if (!RecoverGuildleveReward(result, id))
        {
            return Value(false);
        }
        live = sessions_.GetSession(id);
        if (!live || !live->character)
        {
            return Value(false);
        }
        if (applied && resultCode == InventorySaveResult::Saved)
        {
            result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(claimed.clientSends.begin()), std::make_move_iterator(claimed.clientSends.end()));
        }
        const auto saved      = std::find_if(live->character->regionalGuildleves.begin(), live->character->regionalGuildleves.end(), [&](const auto& entry)
                                             {
                                            return entry.guildleveId == quote.guildleveId && entry.attemptCount == quote.attemptCount;
                                             });
        const bool claimedNow = saved != live->character->regionalGuildleves.end() && saved->state == State::Completed && saved->rewardClaimed;
        // The quote was unclaimed, so a claimed row means this call committed it, even if the reply was lost.
        if (claimedNow && quote.rewardGil != 0)
        {
            std::vector<std::uint8_t> params;
            protocol::game::support::AppendLuaInt32(params, static_cast<std::int32_t>(std::min<std::uint32_t>(quote.rewardGil, std::numeric_limits<std::int32_t>::max())));
            protocol::game::support::AppendLuaEnd(params);
            auto sent = SendGameMessage(id, actorId, kWorldMasterActorId, kGuildleveClaimGilTextId, protocol::map::kMessageTypeSystem, params);
            if (sent.error == EventRuntimeError::None)
            {
                result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(sent.clientSends.begin()), std::make_move_iterator(sent.clientSends.end()));
            }
        }
        // [DESIGN] A faction levequest counts toward the faction tiers only.
        if (claimedNow &&
            !UpdateAchievements(*live, LevequestAchievementChanges(factionLeve ? LevequestKind::Faction : LevequestKind::Regional, quote.rewardGil), result.clientSends))
        {
            ShowErrorFmt("levequest achievement update failed for character {}", actorId);
        }
        return Value(claimedNow);
    };
}

bool MapRuntime::TryAdvanceGuildleveRosterClear(
    MapSession& session, MapContentAreaState& area, MapContentActorState& member, std::vector<protocol::SubPacket>& clientSends)
{
    using Mode            = data::guildleves::ObjectiveMode;
    const auto definition = luaRuntime_ == nullptr ? std::nullopt : luaRuntime_->FindGuildleveDefinition(area.guildleveId);
    if (!definition || !definition->catalog.placement)
    {
        return false;
    }
    const auto& placement = *definition->catalog.placement;
    if (placement.objectiveMode != Mode::KillAll)
    {
        return true;
    }
    auto*       director     = FindGuildleveDirector(session, area.guildleveDirectorActorId);
    auto*       journal      = FindRegionalGuildleve(session, area.guildleveId);
    const auto* areaDirector = FindDirector(session, area.directorActorId);
    if (!session.character || session.registrationGeneration == 0 || member.registrationGeneration == 0 ||
        (!area.guildleveOwnerRemoved && FindOwnedGuildleveContentArea(session, area.parentZoneId) != &area) || area.starterActorId != session.ActorId() ||
        definition->contentScript != area.contentScript || placement.contentAreaName != area.areaName ||
        !director || !journal || !areaDirector || areaDirector->registrationGeneration == 0 ||
        director->guildleve->phase != MapDirectorState::Guildleve::Phase::Started || director->guildleve->pendingTerminalJournal ||
        journal->state != CharacterRegionalGuildleve::AttemptState::Active || journal->attemptCount != area.guildleveAttemptCount ||
        !member.isBattleNpc || !member.isHostile || member.contentAreaId != area.contentAreaId || outerGenericVars_)
    {
        return false;
    }
    if (definition->catalog.objective != 10011 && (!placement.killObjectiveCodes ||
                                                   std::find(placement.killObjectiveCodes->begin(), placement.killObjectiveCodes->end(), definition->catalog.objective) == placement.killObjectiveCodes->end()))
    {
        return false;
    }
    const std::array<std::uint8_t, 4> targets{
        static_cast<std::uint8_t>(definition->catalog.aim1), static_cast<std::uint8_t>(definition->catalog.aim2), static_cast<std::uint8_t>(definition->catalog.aim3), static_cast<std::uint8_t>(definition->catalog.aim4)
    };
    if (journal->aimTargets != targets)
    {
        return false;
    }
    const auto ownedHostile = [&](const MapContentActorState& actor)
    {
        const auto* spawnPoint = mobSpawnPoints_.Find(area.parentZoneId, area.areaName, actor.battleNpcId);
        return actor.isBattleNpc && actor.isHostile && actor.registrationGeneration != 0 &&
               actor.contentAreaId == area.contentAreaId && spawnPoint && spawnPoint->actorClassId == actor.actorClassId &&
               spawnPoint->battleNpcPoolId == actor.battleNpcPoolId && spawnPoint->uniqueId == actor.uniqueId &&
               actor.actorId == MakeContentBattleNpcActorId(area.parentZoneId, area.instanceSlot, actor.battleNpcId) &&
               std::find(areaDirector->memberActorIds.begin(), areaDirector->memberActorIds.end(), actor.actorId) != areaDirector->memberActorIds.end();
    };
    // Reveal decoys and ambient adds are hostile but belong to no aim, so they never count toward or block the clear.
    const auto isDecoy = [&](const MapContentActorState& actor)
    {
        return data::guildleves::IsAmbientHostile(placement, actor.battleNpcId);
    };
    const auto aimFor = [&](const MapContentActorState& actor) -> std::optional<std::uint8_t>
    {
        if (!ownedHostile(actor))
        {
            return std::nullopt;
        }
        std::optional<std::uint8_t> result;
        for (std::uint8_t aim = 0; aim < 4; ++aim)
        {
            if (targets[aim] == 0)
            {
                continue;
            }
            std::span<const std::uint32_t> classes;
            if (placement.targetActorClassesByAim)
            {
                classes = std::span<const std::uint32_t>((*placement.targetActorClassesByAim)[aim]);
            }
            else if (placement.targetActorClasses && std::count_if(targets.begin(), targets.end(), [](auto value)
                                                                   {
                                                                       return value != 0;
                                                                   }) == 1)
            {
                classes = std::span<const std::uint32_t>(*placement.targetActorClasses);
            }
            if (std::find(classes.begin(), classes.end(), actor.actorClassId) == classes.end())
            {
                continue;
            }
            if (placement.targetBattleNpcIdsByAim)
            {
                const auto& ids = (*placement.targetBattleNpcIdsByAim)[aim];
                if (std::find(ids.begin(), ids.end(), actor.battleNpcId) == ids.end())
                {
                    continue;
                }
            }
            if (result)
            {
                return std::nullopt;
            }
            result = aim;
        }
        return result;
    };
    if (isDecoy(member))
    {
        return ownedHostile(member);
    }
    if (!aimFor(member))
    {
        return false;
    }
    const auto  deadline = static_cast<std::uint64_t>(journal->startTime) + static_cast<std::uint64_t>(definition->catalog.timeLimit) * 60;
    const auto* mob      = mobs_.Get(member.actorId);
    if (journal->startTime == 0 || deadline > std::numeric_limits<std::uint32_t>::max())
    {
        return false;
    }
    if (!member.guildleveItemPending)
    {
        if (!mob || mob->owningSessionId != session.sessionId || mob->owningContentAreaId != area.contentAreaId ||
            mob->registrationGeneration == 0 || mob->Hp() != 0)
        {
            return false;
        }
        const auto observed = CurrentSecondsUtc();
        if (observed < journal->startTime || observed > deadline)
        {
            return false;
        }
        member.guildleveClearObservedTimeUtc = observed;
        member.guildleveItemMobGeneration    = mob->registrationGeneration;
        member.guildleveItemPending          = true;
    }
    else if (mob && (mob->registrationGeneration != member.guildleveItemMobGeneration || mob->owningSessionId != session.sessionId ||
                     mob->owningContentAreaId != area.contentAreaId || mob->Hp() != 0))
    {
        return false;
    }
    // A nested owned death can retain its event boundary while another journal save is in flight.
    if (session.guildleveTerminalSaving)
    {
        return false;
    }
    std::vector<data::guildleves::RosterMember> rosterMembers;
    std::uint32_t                               lastObserved = 0;
    for (const auto& actor : area.spawnedActors)
    {
        if (!actor.isHostile || isDecoy(actor))
        {
            continue;
        }
        const auto aim = aimFor(actor);
        if (!aim)
        {
            return false;
        }
        rosterMembers.push_back({ *aim, actor.guildleveClearObservedTimeUtc != 0 });
        if (actor.guildleveClearObservedTimeUtc == 0)
        {
            continue;
        }
        if (actor.guildleveClearObservedTimeUtc < journal->startTime || actor.guildleveClearObservedTimeUtc > deadline ||
            (!actor.isDefeated && !actor.guildleveItemPending) || actor.guildleveItemMobGeneration == 0)
        {
            return false;
        }
        const auto* dead = mobs_.Get(actor.actorId);
        if (dead && (dead->registrationGeneration != actor.guildleveItemMobGeneration || dead->owningSessionId != session.sessionId ||
                     dead->owningContentAreaId != area.contentAreaId || dead->Hp() != 0))
        {
            return false;
        }
        lastObserved = std::max(lastObserved, actor.guildleveClearObservedTimeUtc);
    }
    // Staged or revealed rosters spawn in pieces, so only a plain roster must be fully present.
    const auto evaluation = data::guildleves::EvaluateRoster(placement, targets, journal->aimCurrent, rosterMembers);
    if (!evaluation.valid)
    {
        return false;
    }
    auto progress                                                               = *journal;
    progress.aimCurrent                                                         = evaluation.progress;
    const auto                                           ownerId                = session.sessionId;
    const auto                                           ownerGeneration        = session.registrationGeneration;
    const auto                                           areaId                 = area.contentAreaId;
    const auto                                           areaGeneration         = area.registrationGeneration;
    const auto                                           masterId               = director->actorId;
    const auto                                           masterGeneration       = director->registrationGeneration;
    const auto                                           areaDirectorId         = areaDirector->actorId;
    const auto                                           areaDirectorGeneration = areaDirector->registrationGeneration;
    const auto                                           actorId                = member.actorId;
    const auto                                           actorGeneration        = member.registrationGeneration;
    std::vector<std::pair<std::uint32_t, std::uint64_t>> rosterRegistrations;
    std::vector<std::uint32_t>                           observedDeathActorIds;
    for (const auto& actor : area.spawnedActors)
    {
        if (actor.isHostile && !isDecoy(actor))
        {
            rosterRegistrations.emplace_back(actor.actorId, actor.registrationGeneration);
            if (actor.guildleveClearObservedTimeUtc != 0)
            {
                observedDeathActorIds.push_back(actor.actorId);
            }
        }
    }
    CharacterSaveResult saved;
    {
        // The existing synchronous journal-save guard fences Begin/End reentry only during SQL.
        session.guildleveTerminalSaving = true;
        GenericVarScopeExit saveScope{ [this, ownerId, ownerGeneration]
                                       {
                                           if (auto* current = sessions_.GetSession(ownerId); current && current->registrationGeneration == ownerGeneration)
                                           {
                                               current->guildleveTerminalSaving = false;
                                           }
                                       } };
        saved = SaveRegionalGuildleve(session.character->id, progress);
    }
    auto* currentSession = sessions_.GetSession(ownerId);
    auto* currentArea    = currentSession == nullptr ? nullptr : FindContentArea(*currentSession, areaId);
    if (currentSession != &session || !currentSession || currentSession->registrationGeneration != ownerGeneration ||
        currentArea != &area || !currentArea || currentArea->registrationGeneration != areaGeneration)
    {
        return false;
    }
    director     = FindGuildleveDirector(session, masterId);
    areaDirector = FindDirector(session, areaDirectorId);
    journal      = FindRegionalGuildleve(session, area.guildleveId);
    if (!director || director->registrationGeneration != masterGeneration || !areaDirector ||
        areaDirector->registrationGeneration != areaDirectorGeneration || !journal || journal->attemptCount != progress.attemptCount ||
        (!area.guildleveOwnerRemoved && FindOwnedGuildleveContentArea(session, area.parentZoneId) != &area))
    {
        return false;
    }
    const auto currentMember = std::find_if(area.spawnedActors.begin(), area.spawnedActors.end(), [&](const auto& actor)
                                            {
                                                return actor.actorId == actorId && actor.registrationGeneration == actorGeneration;
                                            });
    if (currentMember == area.spawnedActors.end() || &*currentMember != &member)
    {
        return false;
    }
    for (const auto& [id, generation] : rosterRegistrations)
    {
        if (std::none_of(area.spawnedActors.begin(), area.spawnedActors.end(), [&](const auto& actor)
                         {
                             return actor.actorId == id && actor.registrationGeneration == generation && aimFor(actor).has_value();
                         }))
        {
            return false;
        }
    }
    if (!saved.Succeeded())
    {
        member.guildleveItemRetryAtMillis = CurrentMillisecondsUtc() + 5000U;
        return false;
    }
    const auto update = BuildRegionalGuildleveUpdatePacket(session.ActorId(), progress);
    if (!update)
    {
        return false;
    }
    *journal          = progress;
    const auto counts = AdvanceGuildleveRows(*director->guildleve, progress.aimCurrent);
    clientSends.push_back(*update);
    if (!counts.empty())
    {
        auto properties = SetActorPropertyValues(session.sessionId, director->actorId, protocol::map::kGuildleveInfoTarget, counts);
        if (!properties.Succeeded())
        {
            return false;
        }
        clientSends.insert(clientSends.end(), std::make_move_iterator(properties.clientSends.begin()), std::make_move_iterator(properties.clientSends.end()));
    }
    for (const auto& [target, value] : BuildGuildleveSignalGroups(*director->guildleve))
    {
        auto properties = SetActorPropertyValues(session.sessionId, director->actorId, target, std::span(&value, 1));
        if (!properties.Succeeded())
        {
            return false;
        }
        clientSends.insert(clientSends.end(), std::make_move_iterator(properties.clientSends.begin()), std::make_move_iterator(properties.clientSends.end()));
    }
    for (auto& actor : area.spawnedActors)
    {
        if (std::find(observedDeathActorIds.begin(), observedDeathActorIds.end(), actor.actorId) != observedDeathActorIds.end())
        {
            actor.isDefeated                 = true;
            actor.guildleveItemPending       = false;
            actor.guildleveItemRetryAtMillis = 0;
        }
    }
    if (progress.aimCurrent == progress.aimTargets && !data::guildleves::HoldsCompletion(placement))
    {
        auto terminal = progress;
        terminal.SetAttemptState(CharacterRegionalGuildleve::AttemptState::Completed);
        terminal.startTime                          = 0;
        terminal.completionTime                     = lastObserved;
        director->guildleve->pendingTerminalJournal = terminal;
        MapLuaRuntimeStatus status;
        status.sessionId   = session.sessionId;
        status.characterId = session.character->id;
        status.zoneId      = area.parentZoneId;
        MapRuntimeResult savedResult;
        static_cast<void>(SaveGuildleveTerminal(savedResult, status, session, *director));
        clientSends.insert(clientSends.end(), std::make_move_iterator(savedResult.clientSends.begin()), std::make_move_iterator(savedResult.clientSends.end()));
    }
    return true;
}

namespace
{

constexpr std::int64_t kGuildleveReceiptWarnMillis = 1000;

// Logs when a roster item receipt, transaction included, outlasts a second of map thread time.
struct SlowReceiptWarning
{
    std::uint32_t                         guildleveId;
    mutable std::int64_t                  transactionMillis = 0;
    std::chrono::steady_clock::time_point started           = std::chrono::steady_clock::now();

    ~SlowReceiptWarning()
    {
        const auto totalMillis = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
        if (totalMillis > kGuildleveReceiptWarnMillis)
        {
            ShowWarningFmt("Guildleve {} item receipt took {}ms (transaction {}ms)", guildleveId, totalMillis, transactionMillis);
        }
    }
};

} // namespace

bool MapRuntime::TryAcquireGuildleveRosterItem(
    MapSession& session, MapContentAreaState& area, MapContentActorState& member, std::vector<protocol::SubPacket>& clientSends)
{
    using Mode            = data::guildleves::ObjectiveMode;
    const auto definition = luaRuntime_ == nullptr ? std::nullopt : luaRuntime_->FindGuildleveDefinition(area.guildleveId);
    if (!definition || !definition->catalog.placement)
    {
        return false;
    }
    const auto& placement = *definition->catalog.placement;
    const bool  mixed     = placement.objectiveMode == Mode::KillAndCollect;
    if (placement.objectiveMode != Mode::KillForItems && !mixed)
    {
        return true;
    }
    auto*       director   = FindGuildleveDirector(session, area.guildleveDirectorActorId);
    auto*       journal    = FindRegionalGuildleve(session, area.guildleveId);
    const auto* spawnPoint = mobSpawnPoints_.Find(area.parentZoneId, area.areaName, member.battleNpcId);
    if (!session.character || area.ownerSessionId != session.sessionId || area.starterActorId != session.ActorId() ||
        session.registrationGeneration == 0 || area.registrationGeneration == 0 || member.registrationGeneration == 0 || area.isFinished ||
        definition->contentScript != area.contentScript || placement.contentAreaName != area.areaName || !director || !journal ||
        !director->isOwned || !director->isStarted || director->guildleve->pendingTerminalJournal ||
        director->guildleve->phase != MapDirectorState::Guildleve::Phase::Started ||
        journal->state != CharacterRegionalGuildleve::AttemptState::Active || journal->attemptCount != area.guildleveAttemptCount ||
        director->guildleve->attemptCount != journal->attemptCount || !spawnPoint || !member.isBattleNpc || !member.isHostile ||
        member.contentAreaId != area.contentAreaId || spawnPoint->actorClassId != member.actorClassId ||
        spawnPoint->battleNpcPoolId != member.battleNpcPoolId || spawnPoint->uniqueId != member.uniqueId ||
        member.actorId != MakeContentBattleNpcActorId(area.parentZoneId, area.instanceSlot, member.battleNpcId) ||
        !placement.targetBattleNpcIdsByAim)
    {
        return false;
    }
    const auto* areaDirector = FindDirector(session, area.directorActorId);
    if (!areaDirector || std::find(areaDirector->memberActorIds.begin(), areaDirector->memberActorIds.end(), member.actorId) == areaDirector->memberActorIds.end())
    {
        return false;
    }
    // A reveal decoy or an ambient add dies without touching the journal.
    if (data::guildleves::IsAmbientHostile(placement, member.battleNpcId))
    {
        return true;
    }
    const auto* mob = mobs_.Get(member.actorId);
    if (!member.guildleveItemPending)
    {
        if (!mob || mob->owningSessionId != session.sessionId || mob->owningContentAreaId != area.contentAreaId || mob->Hp() != 0)
        {
            return false;
        }
        member.guildleveItemMobGeneration = mob->registrationGeneration;
        member.guildleveItemPending       = true;
    }
    else if (mob && (mob->registrationGeneration != member.guildleveItemMobGeneration || mob->owningSessionId != session.sessionId ||
                     mob->owningContentAreaId != area.contentAreaId || mob->Hp() != 0))
    {
        return false;
    }
    const std::array<std::int8_t, 4> catalogAims{ definition->catalog.aim1, definition->catalog.aim2, definition->catalog.aim3, definition->catalog.aim4 };
    std::optional<std::uint8_t>      aimSlot;
    for (std::uint8_t aim = 0; aim < 4; ++aim)
    {
        if (catalogAims[aim] <= 0)
        {
            continue;
        }
        const auto&                    ids = (*placement.targetBattleNpcIdsByAim)[aim];
        std::span<const std::uint32_t> classes;
        if (placement.targetActorClassesByAim)
        {
            classes = std::span<const std::uint32_t>((*placement.targetActorClassesByAim)[aim]);
        }
        else if (placement.targetActorClasses && std::count_if(catalogAims.begin(), catalogAims.end(), [](auto value)
                                                               {
                                                                   return value > 0;
                                                               }) == 1)
        {
            classes = std::span<const std::uint32_t>(*placement.targetActorClasses);
        }
        if (std::find(ids.begin(), ids.end(), member.battleNpcId) != ids.end() &&
            std::find(classes.begin(), classes.end(), member.actorClassId) != classes.end())
        {
            if (aimSlot)
            {
                return false;
            }
            aimSlot = aim;
        }
    }
    if (!aimSlot)
    {
        return false;
    }
    const std::array<std::uint32_t, 4>     itemIds{ definition->catalog.item1, definition->catalog.item2, definition->catalog.item3, definition->catalog.item4 };
    const data::guildleves::MixedItemDrop* requiredDrop = nullptr;
    bool                                   clearOnly    = false;
    std::uint32_t                          outputItemId = itemIds[*aimSlot];
    if (mixed)
    {
        // The catalog count, not the ID list: unrevealed candidates are never spawned.
        if (!placement.mixedItemDrops || placement.mixedItemDrops->size() != 1 || *aimSlot != 0 ||
            definition->catalog.aim1 < 2 ||
            journal->aimTargets != std::array<std::uint8_t, 4>{ static_cast<std::uint8_t>(definition->catalog.aim1), 0, 0, 0 })
        {
            return false;
        }
        requiredDrop    = &placement.mixedItemDrops->front();
        const auto& ids = (*placement.targetBattleNpcIdsByAim)[0];
        if (requiredDrop->stageIndex != 0 || requiredDrop->aimSlot != 0 || requiredDrop->quantity != 1 ||
            requiredDrop->itemId != definition->catalog.item4 ||
            std::find(ids.begin(), ids.end(), requiredDrop->battleNpcId) == ids.end())
        {
            return false;
        }
        clearOnly    = member.battleNpcId != requiredDrop->battleNpcId;
        outputItemId = requiredDrop->itemId;
    }
    const auto    item     = luaRuntime_->FindItemData(outputItemId);
    const auto    deadline = static_cast<std::uint64_t>(journal->startTime) + static_cast<std::uint64_t>(definition->catalog.timeLimit) * 60;
    std::uint32_t quantity = 1;
    if (!mixed && placement.drops)
    {
        const auto rule = std::find_if(placement.drops->begin(), placement.drops->end(), [&](const data::guildleves::HuntDrop& drop)
                                       {
                                           return drop.aimSlot == *aimSlot;
                                       });
        if (rule != placement.drops->end())
        {
            const std::uint32_t need = journal->aimTargets[*aimSlot] > journal->aimCurrent[*aimSlot]
                                           ? journal->aimTargets[*aimSlot] - journal->aimCurrent[*aimSlot]
                                           : 0U;
            // Mobs of the aim still to die. Unspawned IDs count as alive.
            std::uint64_t remaining = 0;
            for (const auto id : (*placement.targetBattleNpcIdsByAim)[*aimSlot])
            {
                const auto other = std::find_if(area.spawnedActors.begin(), area.spawnedActors.end(), [id](const auto& actor)
                                                {
                                                    return actor.battleNpcId == id;
                                                });
                if (id != member.battleNpcId && (other == area.spawnedActors.end() || !other->isDefeated))
                {
                    ++remaining;
                }
            }
            // One instance holds at most one stack, so the guarantee runs on the capped maximum.
            data::guildleves::HuntDrop capped = *rule;
            if (item && item->maxStack != 0)
            {
                capped.maximum = static_cast<std::uint16_t>(std::min<std::uint32_t>(capped.maximum, item->maxStack));
                capped.minimum = std::min(capped.minimum, capped.maximum);
            }
            quantity = data::guildleves::RollHuntDrop(
                capped, data::guildleves::HuntDropSeed(journal->startTime, area.guildleveId, journal->attemptCount, member.battleNpcId), need, remaining);
            if (quantity == 0)
            {
                // A roll of nothing is a finished kill with no receipt.
                member.guildleveItemPending          = false;
                member.guildleveItemUnknown          = false;
                member.guildleveItemRetryAtMillis    = 0;
                member.guildleveClearObservedTimeUtc = 0;
                return true;
            }
        }
    }
    if (clearOnly && item && item->itemId != 0 && deadline <= std::numeric_limits<std::uint32_t>::max())
    {
        if (member.guildleveClearObservedTimeUtc == 0)
        {
            if (!mob || mob->registrationGeneration != member.guildleveItemMobGeneration ||
                mob->owningSessionId != session.sessionId || mob->owningContentAreaId != area.contentAreaId || mob->Hp() != 0)
            {
                return false;
            }
            member.guildleveClearObservedTimeUtc = CurrentSecondsUtc();
        }
        if (member.guildleveClearObservedTimeUtc < journal->startTime || member.guildleveClearObservedTimeUtc > deadline)
        {
            return false;
        }
    }
    if (!item || item->itemId == 0 || deadline > std::numeric_limits<std::uint32_t>::max() || outerGenericVars_ ||
        session.airshipInventoryStatus != AirshipInventoryStatus::Current || session.normalLootInventoryUnknown || session.materiaConversionInventoryUnknown ||
        session.synthesisReloadPending || session.guildleveRewardReloadPending || session.craftingFacilityReloadPending ||
        (session.guildleveItemReloadPending && !member.guildleveItemUnknown))
    {
        return false;
    }
    GuildleveRosterItemRequest request;
    request.journal            = *journal;
    request.battleNpcId        = member.battleNpcId;
    request.aimSlot            = *aimSlot;
    request.deadlineUtc        = static_cast<std::uint32_t>(deadline);
    request.output.packageId   = kCharacterItemPackageNormal;
    request.output.itemId      = item->itemId;
    request.output.quantity    = quantity;
    request.output.maxStack    = item->maxStack;
    request.output.isRare      = item->isRare;
    request.output.isExclusive = item->isExclusive;
    const SlowReceiptWarning slowReceipt{ area.guildleveId };
    // Hold other inventory operations while this outcome can still be uncertain.
    const auto ownerId                 = session.sessionId;
    const auto ownerGeneration         = session.registrationGeneration;
    const auto areaId                  = area.contentAreaId;
    const auto areaGeneration          = area.registrationGeneration;
    const auto actorId                 = member.actorId;
    const auto actorGeneration         = member.registrationGeneration;
    const auto masterId                = director->actorId;
    session.guildleveItemReloadPending = true;
    GuildleveItemRepositoryResult saved;
    const auto                    transactionStarted = std::chrono::steady_clock::now();
    if (clearOnly)
    {
        GuildleveRosterClearRequest clear;
        clear.journal                 = request.journal;
        clear.battleNpcId             = request.battleNpcId;
        clear.requiredItemBattleNpcId = requiredDrop->battleNpcId;
        clear.requiredItemId          = requiredDrop->itemId;
        clear.aimSlot                 = request.aimSlot;
        clear.deadlineUtc             = request.deadlineUtc;
        clear.observedTimeUtc         = member.guildleveClearObservedTimeUtc;
        saved                         = AdvanceGuildleveRosterClear(session.character->id, clear);
    }
    else
    {
        saved = AcquireGuildleveRosterItem(session.character->id, request);
    }
    slowReceipt.transactionMillis = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - transactionStarted).count();
    auto* currentSession          = sessions_.GetSession(ownerId);
    auto* currentArea             = currentSession == nullptr ? nullptr : FindContentArea(*currentSession, areaId);
    if (currentSession != &session || !currentSession || currentSession->registrationGeneration != ownerGeneration ||
        currentArea != &area || !currentArea || currentArea->registrationGeneration != areaGeneration)
    {
        return false;
    }
    const auto currentMember = std::find_if(currentArea->spawnedActors.begin(), currentArea->spawnedActors.end(), [&](const auto& actor)
                                            {
                                                return actor.actorId == actorId && actor.registrationGeneration == actorGeneration;
                                            });
    if (currentMember == currentArea->spawnedActors.end() || &*currentMember != &member)
    {
        return false;
    }
    director = FindGuildleveDirector(session, masterId);
    journal  = FindRegionalGuildleve(session, area.guildleveId);
    if (!director || !journal || !session.character || director->guildleve->attemptCount != area.guildleveAttemptCount ||
        journal->attemptCount != area.guildleveAttemptCount)
    {
        return false;
    }
    member.guildleveItemUnknown = saved.resultCode != InventorySaveResult::NotSaved;
    if (!saved.Succeeded())
    {
        member.guildleveItemRetryAtMillis  = CurrentMillisecondsUtc() + 5000U;
        session.guildleveItemReloadPending = member.guildleveItemUnknown;
        return false;
    }
    const auto savedRow = std::find_if(saved.character->regionalGuildleves.begin(), saved.character->regionalGuildleves.end(), [&](const auto& row)
                                       {
                                           return row.guildleveId == area.guildleveId && row.attemptCount == area.guildleveAttemptCount;
                                       });
    if (savedRow == saved.character->regionalGuildleves.end())
    {
        return false;
    }
    std::vector<protocol::SubPacket> sends;
    if (!BuildInventoryResync(session.ActorId(), *saved.character, *session.character, sends))
    {
        return false;
    }
    auto update = BuildRegionalGuildleveUpdatePacket(session.ActorId(), *savedRow);
    if (!update)
    {
        return false;
    }
    sends.push_back(std::move(*update));
    ApplyAirshipInventory(*session.character, *saved.character, saved.character->nextGeneratedServerItemIdFloor);
    *journal = *savedRow;
    if (const auto rowValues = AdvanceGuildleveRows(*director->guildleve, savedRow->aimCurrent); !rowValues.empty())
    {
        auto properties = SetActorPropertyValues(session.sessionId, director->actorId, protocol::map::kGuildleveInfoTarget, rowValues);
        if (!properties.Succeeded())
        {
            return false;
        }
        sends.insert(sends.end(), std::make_move_iterator(properties.clientSends.begin()), std::make_move_iterator(properties.clientSends.end()));
    }
    for (const auto& [target, value] : BuildGuildleveSignalGroups(*director->guildleve))
    {
        auto properties = SetActorPropertyValues(session.sessionId, director->actorId, target, std::span(&value, 1));
        if (!properties.Succeeded())
        {
            return false;
        }
        sends.insert(sends.end(), std::make_move_iterator(properties.clientSends.begin()), std::make_move_iterator(properties.clientSends.end()));
    }
    // A mixed roster counts kills on this aim, so it has no item count to report.
    if (!mixed)
    {
        const std::array<std::uint32_t, 4>         counts{ request.output.itemId, request.output.quantity, savedRow->aimCurrent[*aimSlot], savedRow->aimTargets[*aimSlot] };
        std::vector<std::uint8_t>                  params;
        std::array<MapLuaRuntimeActionArgument, 8> toast{};
        toast[0].type        = MapLuaRuntimeActionArgumentType::String;
        toast[0].stringValue = "attention";
        toast[1].type        = MapLuaRuntimeActionArgumentType::ActorId;
        toast[1].actorId     = kWorldMasterActorId;
        toast[2].type        = MapLuaRuntimeActionArgumentType::String;
        toast[3].type        = MapLuaRuntimeActionArgumentType::Number;
        toast[3].numberValue = static_cast<double>(kGuildleveItemObtainedTextId);
        for (std::size_t index = 0; index < counts.size(); ++index)
        {
            toast[4 + index].type        = MapLuaRuntimeActionArgumentType::Number;
            toast[4 + index].numberValue = static_cast<double>(counts[index]);
            protocol::game::support::AppendLuaInt32(params, static_cast<std::int32_t>(counts[index]));
        }
        protocol::game::support::AppendLuaEnd(params);
        const auto banner    = runtime_detail::EncodeLuaRuntimeActionParams(toast);
        const auto noticeFor = [&](const std::uint32_t sessionId, const std::uint32_t characterId)
        {
            std::vector<protocol::SubPacket> notice;
            if (auto packet = banner ? protocol::map::BuildUserDataPacket(characterId, *banner) : std::nullopt)
            {
                notice.push_back(std::move(*packet));
            }
            auto line = SendGameMessage(sessionId, characterId, kWorldMasterActorId, kGuildleveItemObtainedTextId, protocol::map::kMessageTypeSystem, params);
            notice.insert(notice.end(), std::make_move_iterator(line.clientSends.begin()), std::make_move_iterator(line.clientSends.end()));
            return notice;
        };
        auto ownerNotice = noticeFor(ownerId, session.character->id);
        sends.insert(sends.end(), std::make_move_iterator(ownerNotice.begin()), std::make_move_iterator(ownerNotice.end()));
        for (const auto& participant : area.participants)
        {
            const auto* other = sessions_.GetSession(participant.sessionId);
            if (other && other->character && !other->isLinkDead && participant.sessionId != ownerId &&
                other->registrationGeneration == participant.registrationGeneration)
            {
                AppendPendingSessionSends(participant.sessionId, noticeFor(participant.sessionId, other->character->id));
            }
        }
    }
    clientSends.insert(clientSends.end(), std::make_move_iterator(sends.begin()), std::make_move_iterator(sends.end()));
    member.guildleveItemPending          = false;
    member.guildleveItemUnknown          = false;
    member.guildleveItemRetryAtMillis    = 0;
    member.guildleveClearObservedTimeUtc = 0;
    session.guildleveItemReloadPending   = false;
    // A held completion is ended by the content script once its summon falls.
    if (journal->aimCurrent == journal->aimTargets && !data::guildleves::HoldsCompletion(placement))
    {
        // Preserve the saved item receipt or owned clear time through terminal retries.
        if (saved.savedProgressTimeUtc == 0 || saved.savedProgressTimeUtc < journal->startTime ||
            saved.savedProgressTimeUtc > deadline)
        {
            return false;
        }
        auto terminal = *journal;
        terminal.SetAttemptState(CharacterRegionalGuildleve::AttemptState::Completed);
        terminal.startTime                          = 0;
        terminal.completionTime                     = saved.savedProgressTimeUtc;
        director->guildleve->pendingTerminalJournal = terminal;
        MapLuaRuntimeStatus status;
        status.sessionId   = session.sessionId;
        status.characterId = session.character->id;
        status.zoneId      = area.parentZoneId;
        MapRuntimeResult savedResult;
        static_cast<void>(SaveGuildleveTerminal(savedResult, status, session, *director));
        clientSends.insert(clientSends.end(), std::make_move_iterator(savedResult.clientSends.begin()), std::make_move_iterator(savedResult.clientSends.end()));
    }
    return true;
}

// Follows Roster.abort: abandon, contentFinished, endDirector. A running area left behind would
// keep its attempt Active while typed interaction reports held for an owner no longer inside.
bool MapRuntime::FinishGuildleveAreaBeforeExit(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    MapSession&                session)
{
    if (!session.character)
    {
        return true;
    }
    if (session.contentParticipation && session.contentParticipation->guildleveId != 0)
    {
        return RemoveGuildleveParticipant(session);
    }
    const auto area = std::find_if(
        session.contentAreas.begin(),
        session.contentAreas.end(),
        [&session](const MapContentAreaState& candidate)
        {
            return !candidate.isFinished && candidate.guildleveId != 0 && IsCharacterInContentArea(session, candidate);
        });
    if (area == session.contentAreas.end())
    {
        return true;
    }
    // The zone change refuses a routed warp out of private content, so it must not save anything here.
    if (status.sessionId != session.sessionId || outerGenericVars_ ||
        session.pendingGuildleveGatherAction || session.guildleveGatherSaving)
    {
        return false;
    }

    const std::uint32_t               contentAreaId = area->contentAreaId;
    const std::uint16_t               guildleveId   = area->guildleveId;
    const std::uint16_t               attemptCount  = area->guildleveAttemptCount;
    const MapDirectorState*           master        = FindGuildleveDirector(session, area->guildleveDirectorActorId);
    const CharacterRegionalGuildleve* journal       = FindRegionalGuildleve(session, guildleveId);
    if (journal == nullptr || journal->attemptCount != attemptCount ||
        (master != nullptr && (master->guildleve->guildleveId != guildleveId ||
                               master->guildleve->attemptCount != attemptCount)))
    {
        return false;
    }

    MapLuaRuntimeAction masterAction;
    masterAction.actorId = area->guildleveDirectorActorId;
    // A frozen pending journal saves as frozen; a saved Completed or Failed attempt is kept.
    if (master != nullptr && (master->guildleve->pendingTerminalJournal ||
                              journal->state == CharacterRegionalGuildleve::AttemptState::Active))
    {
        if (!ApplyLuaGuildleveAbandon(result, status, masterAction))
        {
            return false;
        }
    }

    MapLuaRuntimeAction finishAction;
    finishAction.contentAreaId = contentAreaId;
    if (!ApplyLuaContentAreaContentFinished(result, status, finishAction))
    {
        return false;
    }
    return master == nullptr || ApplyLuaDirectorEnd(result, status, masterAction);
}

bool MapRuntime::ApplyLuaGuildleveContentAreaCreate(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    auto*      session    = sessions_.GetSession(status.sessionId);
    auto*      director   = session == nullptr ? nullptr : FindGuildleveDirector(*session, action.targetActorId);
    const auto definition = luaRuntime_ == nullptr ? std::nullopt : luaRuntime_->FindGuildleveDefinition(action.guildleveId);
    auto*      entry      = session == nullptr ? nullptr : FindRegionalGuildleve(*session, action.guildleveId);
    if (!session || !session->character || !director || !entry || !definition ||
        !definition->catalog.placement || action.memberActorId != session->ActorId() ||
        director->guildleve->guildleveId != action.guildleveId ||
        director->guildleve->attemptCount != entry->attemptCount ||
        (!director->isStarted || director->guildleve->phase != MapDirectorState::Guildleve::Phase::Started) ||
        entry->state != CharacterRegionalGuildleve::AttemptState::Active ||
        director->guildleve->pendingTerminalJournal ||
        // The Director runs in the zone the player stands in.
        session->character->currentPrivateArea.has_value() || session->character->currentContentInstanceId != 0 ||
        ActiveCharacterZoneId(*session) != definition->catalog.placement->markers[0].zoneId ||
        std::any_of(session->contentAreas.begin(), session->contentAreas.end(), [](const auto& area)
                    {
                        return !area.isFinished;
                    }))
    {
        return FailLuaAction(result, status, "ZoneCreateGuildleveContentArea");
    }
    const auto&         placement   = *definition->catalog.placement;
    MapLuaRuntimeAction create      = action;
    create.contentAreaClassPath     = "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
    create.contentAreaContentScript = definition->contentScript;
    create.contentAreaName          = placement.contentAreaName;
    create.directorPath             = "Guildleve/GuildleveContentArea";
    create.destinationZoneId        = placement.markers[0].zoneId;
    create.contentInPlace           = true;
    if (ApplyLuaContentAreaCreate(result, status, create, {}))
    {
        return true;
    }
    // The area owner unwinds its partial actors and slot. End the started
    // master through the saved terminal path, retaining a failed-save retry.
    MapLuaRuntimeAction directorEnd;
    directorEnd.actorId = action.targetActorId;
    static_cast<void>(ApplyLuaDirectorEnd(result, status, directorEnd));
    return false;
}

bool MapRuntime::ApplyLuaGuildleveDirectorCreate(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value() ||
        action.actorId == 0 || action.guildleveId == 0 ||
        action.directorPath.empty() ||
        action.memberActorId != session->character->id)
    {
        return FailLuaAction(result, status, "ZoneCreateGuildleveDirector");
    }
    const auto  definition = luaRuntime_ == nullptr ? std::nullopt : luaRuntime_->FindGuildleveDefinition(action.guildleveId);
    const auto* accepted   = FindRegionalGuildleve(*session, action.guildleveId);
    if (!definition || definition->directorPath != action.directorPath || !accepted ||
        accepted->state != CharacterRegionalGuildleve::AttemptState::Accepted || action.guildleveDifficulty > 4)
    {
        return FailLuaAction(result, status, "ZoneCreateGuildleveDirector");
    }
    if (definition->catalog.placement)
    {
        const auto&         placement    = *definition->catalog.placement;
        const auto*         node         = scriptActorLookup_ == nullptr ? nullptr : scriptActorLookup_->FindByActorId(session->currentEventOwner);
        const std::uint32_t camp         = placement.campOverride.value_or(definition->catalog.aetheryte);
        const bool          nodeAtCamp   = node != nullptr && (node->spawn.actorClassId == camp ||
                                                               std::any_of(AetheryteGatePairs().begin(), AetheryteGatePairs().end(), [node, camp](const auto& pair)
                                                                           {
                                                                    return pair.first == camp && pair.second == node->spawn.actorClassId;
                                                                           }));
        const auto          classId      = session->character->parameters.mainSkill;
        const bool          battlecraft  = classId == ClassId::Pug || classId == ClassId::Gla || classId == ClassId::Mrd || classId == ClassId::Arc ||
                                           classId == ClassId::Lnc || classId == ClassId::Thm || classId == ClassId::Cnj;
        const bool          fieldcraft   = (classId == ClassId::Min || classId == ClassId::Btn ||
                                            classId == ClassId::Fsh) &&
                                           ClassIdValue(classId) == definition->catalog.skill;
        const bool          allowedClass = (definition->catalog.classType == 1 && battlecraft) ||
                                           (definition->catalog.classType == 2 && fieldcraft);
        // A GM command starts at the marker zone with no camp; every other gate stays.
        const bool campRefused = status.hook != MapLuaHookKind::GmCommand &&
                                 (!nodeAtCamp || !node->spawn.privateAreaName.empty() ||
                                  node->spawn.zoneId != ActiveCharacterZoneId(*session) ||
                                  (node->spawn.classPath != "/Chara/Npc/Object/Aetheryte/AetheryteParent" &&
                                   node->spawn.classPath != "/Chara/Npc/Object/Aetheryte/AetheryteChild"));
        // No field opens beside an unfinished area. That area's timer can also hold the
        // wait slot the Director's paced start needs.
        const bool areaOpen = std::any_of(session->contentAreas.begin(), session->contentAreas.end(), [](const auto& area)
                                          {
                                              return !area.isFinished;
                                          });
        if (campRefused || areaOpen ||
            placement.markers[0].zoneId != ActiveCharacterZoneId(*session) ||
            session->character->parameters.mainSkillLevel + 5 < definition->catalog.level ||
            !allowedClass)
        {
            return FailLuaAction(result, status, "ZoneCreateGuildleveDirector");
        }
    }

    // Catalog load rejects an aetheryte without a location row, so this is
    // unreachable in practice; keep the accepted leve playable with location 0.
    std::int32_t aetheryteLocation = 0;
    if (const auto location = GuildleveAetheryteLocation(definition->catalog.aetheryte); location.has_value())
    {
        aetheryteLocation = *location;
    }
    else
    {
        ShowErrorFmt("guildleve {} aetheryte {} has no location row; sending 0", static_cast<unsigned>(action.guildleveId), static_cast<unsigned>(definition->catalog.aetheryte));
    }

    const bool hasActiveGuildleveDirector = std::any_of(
        session->directors.begin(),
        session->directors.end(),
        [](const MapDirectorState& director)
        {
            return director.isOwned && director.guildleve.has_value();
        });
    if (hasActiveGuildleveDirector)
    {
        return FailLuaAction(result, status, "ZoneCreateGuildleveDirector");
    }

    MapLuaRuntimeAction createAction     = action;
    createAction.directorHasContentGroup = true;
    if (!ApplyLuaDirectorCreate(result, status, createAction, {}))
    {
        return false;
    }

    MapDirectorState* director = FindDirector(*session, action.actorId);
    if (director == nullptr)
    {
        return FailLuaAction(result, status, "ZoneCreateGuildleveDirector");
    }

    MapDirectorState::Guildleve guildleve;
    guildleve.guildleveId        = action.guildleveId;
    guildleve.borderId           = definition->catalog.borderId;
    guildleve.aetheryteLocation  = static_cast<std::uint32_t>(aetheryteLocation);
    guildleve.attemptCount       = accepted->attemptCount;
    guildleve.selectedDifficulty = action.guildleveDifficulty;
    director->guildleve          = guildleve;
    director->isOwned            = true;
    AddDirectorMember(*session, *director, action.memberActorId);
    return true;
}

[[nodiscard]] bool PersistRegionalGuildleve(
    MapRuntimeResult&                 result,
    const MapLuaRuntimeStatus&        status,
    std::uint32_t                     characterId,
    const CharacterRegionalGuildleve& guildleve,
    std::string_view                  actionName)
{
    const CharacterSaveResult saved = SaveRegionalGuildleve(characterId, guildleve);
    if (saved.Succeeded())
    {
        return true;
    }

    result.characterRepositoryError = saved.error;
    std::string message             = "failed to apply Lua runtime action ";
    message += actionName;
    SetLuaActionFailure(result, status, std::move(message));
    return false;
}

bool MapRuntime::ApplyLuaGuildleveStart(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession*                 session  = sessions_.GetSession(status.sessionId);
    MapDirectorState*           director = session != nullptr ? FindGuildleveDirector(*session, action.actorId) : nullptr;
    CharacterRegionalGuildleve* entry    = director != nullptr ? FindRegionalGuildleve(*session, director->guildleve->guildleveId) : nullptr;
    if (director == nullptr || !director->isStarted || entry == nullptr ||
        director->guildleve->phase != MapDirectorState::Guildleve::Phase::Created ||
        entry->state != CharacterRegionalGuildleve::AttemptState::Accepted || director->guildleve->selectedDifficulty > 4)
    {
        return FailLuaAction(result, status, "DirectorStartGuildleve");
    }
    CharacterRegionalGuildleve journal = *entry;
    journal.SetAttemptState(CharacterRegionalGuildleve::AttemptState::Active);
    journal.difficulty    = static_cast<std::uint8_t>(director->guildleve->selectedDifficulty);
    journal.startTime     = std::max<std::uint32_t>(CurrentSecondsUtc(), 1);
    const auto definition = luaRuntime_ == nullptr ? std::nullopt : luaRuntime_->FindGuildleveDefinition(journal.guildleveId);
    // A held attempt accepted without an add-credited count takes it at its start.
    if (definition && definition->catalog.placement && definition->catalog.placement->adds)
    {
        const std::array<std::int8_t, 4> catalogAims{ definition->catalog.aim1, definition->catalog.aim2, definition->catalog.aim3, definition->catalog.aim4 };
        for (const auto& add : *definition->catalog.placement->adds)
        {
            if (add.creditAim)
            {
                journal.aimTargets[*add.creditAim] = static_cast<std::uint8_t>(catalogAims[*add.creditAim]);
            }
        }
    }
    if (!PersistRegionalGuildleve(result, status, session->character->id, journal, "DirectorStartGuildleve"))
    {
        return false;
    }
    auto& started        = *director->guildleve;
    started.startTime    = journal.startTime;
    started.attemptCount = journal.attemptCount;
    started.aimNum       = journal.aimTargets;
    if (definition && definition->catalog.placement)
    {
        for (std::size_t slot = 0; slot < started.uiState.size(); ++slot)
        {
            started.uiState[slot] = journal.aimTargets[slot] != 0 && ShowsGuildleveRow(*definition, slot);
        }
    }
    if (definition && definition->directorPath == "Guildleve/PrivateGLBattleSweepEscort")
    {
        started.npcHp = std::uint8_t{ 100 };
    }
    started.SetAimNumNow(journal.aimCurrent);
    started.phase    = MapDirectorState::Guildleve::Phase::Started;
    *entry           = journal;
    const auto value = protocol::map::MakeSetActorPropertyUInt32(protocol::map::kGuildleveStartTimeProperty, started.startTime);
    return AppendLuaActionResult(result, status, SetActorPropertyValues(status.sessionId, director->actorId, protocol::map::kGuildleveStartTarget, std::span(&value, 1)), "DirectorStartGuildleve");
}

bool MapRuntime::ApplyLuaGuildleveSync(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession*       session  = sessions_.GetSession(status.sessionId);
    MapDirectorState* director = session != nullptr
                                     ? FindGuildleveDirector(*session, action.actorId)
                                     : nullptr;
    if (director == nullptr ||
        director->guildleve->phase != MapDirectorState::Guildleve::Phase::Started)
    {
        return FailLuaAction(result, status, "DirectorSyncGuildleve");
    }

    const std::vector<protocol::map::SetActorPropertyValue> infoValues =
        BuildGuildleveInfoValues(*director->guildleve);
    const std::vector<protocol::map::SetActorPropertyValue> markerValues =
        BuildGuildleveMarkerValues(*director->guildleve);
    if (!AppendLuaActionResult(
            result,
            status,
            SetActorPropertyValues(
                status.sessionId,
                director->actorId,
                protocol::map::kGuildleveInfoTarget,
                infoValues),
            "DirectorSyncGuildleve") ||
        !AppendLuaActionResult(
            result,
            status,
            SetActorPropertyValues(
                status.sessionId,
                director->actorId,
                protocol::map::kGuildleveMarkerTarget,
                markerValues),
            "DirectorSyncGuildleve"))
    {
        return false;
    }
    for (const auto& [target, value] : BuildGuildleveSignalGroups(*director->guildleve))
    {
        if (!AppendLuaActionResult(result, status, SetActorPropertyValues(status.sessionId, director->actorId, target, std::span(&value, 1)), "DirectorSyncGuildleve"))
        {
            return false;
        }
    }
    const auto work = BuildGuildleveWorkInfoValues(*director->guildleve);
    return work.empty() || AppendLuaActionResult(result, status, SetActorPropertyValues(status.sessionId, director->actorId, kGuildleveWorkInfoTarget, work), "DirectorSyncGuildleve");
}

bool MapRuntime::ApplyLuaGuildleveUpdateAim(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession*                 session  = sessions_.GetSession(status.sessionId);
    MapDirectorState*           director = session != nullptr ? FindGuildleveDirector(*session, action.actorId) : nullptr;
    CharacterRegionalGuildleve* entry    = director != nullptr ? FindRegionalGuildleve(*session, director->guildleve->guildleveId) : nullptr;
    if (director == nullptr || entry == nullptr || director->guildleve->phase != MapDirectorState::Guildleve::Phase::Started ||
        director->guildleve->pendingTerminalJournal || entry->state != CharacterRegionalGuildleve::AttemptState::Active ||
        entry->attemptCount != director->guildleve->attemptCount || action.guildleveIndex >= entry->aimCurrent.size() ||
        action.guildleveAimValue < entry->aimCurrent[action.guildleveIndex] || action.guildleveAimValue > entry->aimTargets[action.guildleveIndex])
    {
        return FailLuaAction(result, status, "DirectorUpdateGuildleveAim");
    }
    const auto definition = luaRuntime_ == nullptr ? std::nullopt : luaRuntime_->FindGuildleveDefinition(entry->guildleveId);
    // Only an ally or point aim of a clear roster is credited by the content script.
    if (definition && definition->catalog.placement &&
        definition->catalog.placement->objectiveMode == data::guildleves::ObjectiveMode::KillAll &&
        !data::guildleves::IsAllyAim(*definition->catalog.placement, action.guildleveIndex) &&
        !data::guildleves::IsPointAim(*definition->catalog.placement, action.guildleveIndex) &&
        (session->guildleveTerminalSaving || action.guildleveAimValue != entry->aimCurrent[action.guildleveIndex]))
    {
        return FailLuaAction(result, status, "Guildleve clear aims require an owned native death");
    }
    CharacterRegionalGuildleve journal        = *entry;
    journal.aimCurrent[action.guildleveIndex] = action.guildleveAimValue;
    if (!PersistRegionalGuildleve(result, status, session->character->id, journal, "DirectorUpdateGuildleveAim"))
    {
        return false;
    }
    *entry = journal;
    director->guildleve->SetAimNumNow(journal.aimCurrent);
    std::vector<protocol::map::SetActorPropertyValue> values{ protocol::map::MakeSetActorPropertyByte(protocol::map::kGuildleveAimNumNowProperties[action.guildleveIndex], action.guildleveAimValue) };
    if (const auto state = director->guildleve->uiState[action.guildleveIndex]; state != 0)
    {
        values.push_back(protocol::map::MakeSetActorPropertyByte(protocol::map::kGuildleveUiStateProperties[action.guildleveIndex], state));
    }
    return AppendLuaActionResult(result, status, SetActorPropertyValues(status.sessionId, director->actorId, protocol::map::kGuildleveInfoTarget, values), "DirectorUpdateGuildleveAim");
}

bool MapRuntime::ApplyLuaGuildleveUpdateMarkers(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession*       session  = sessions_.GetSession(status.sessionId);
    MapDirectorState* director = session != nullptr
                                     ? FindGuildleveDirector(*session, action.actorId)
                                     : nullptr;
    if (director == nullptr ||
        director->guildleve->phase != MapDirectorState::Guildleve::Phase::Started ||
        director->guildleve->pendingTerminalJournal ||
        action.guildleveIndex >= director->guildleve->markers.size())
    {
        return FailLuaAction(result, status, "DirectorUpdateGuildleveMarkers");
    }

    const std::size_t                                         index  = action.guildleveIndex;
    const std::array<protocol::map::SetActorPropertyValue, 3> values = {
        protocol::map::MakeSetActorPropertyFloat32(
            protocol::map::kGuildleveMarkerProperties[index][0],
            static_cast<float>(action.guildleveMarkerPosition.x)),
        protocol::map::MakeSetActorPropertyFloat32(
            protocol::map::kGuildleveMarkerProperties[index][1],
            static_cast<float>(action.guildleveMarkerPosition.y)),
        protocol::map::MakeSetActorPropertyFloat32(
            protocol::map::kGuildleveMarkerProperties[index][2],
            static_cast<float>(action.guildleveMarkerPosition.z))
    };
    if (!AppendLuaActionResult(
            result,
            status,
            SetActorPropertyValues(
                status.sessionId,
                director->actorId,
                protocol::map::kGuildleveMarkerTarget,
                values),
            "DirectorUpdateGuildleveMarkers"))
    {
        return false;
    }
    director->guildleve->markers[index] = action.guildleveMarkerPosition;
    return true;
}

bool MapRuntime::ApplyLuaGuildleveUpdateWork(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession*       session  = sessions_.GetSession(status.sessionId);
    MapDirectorState* director = session != nullptr ? FindGuildleveDirector(*session, action.actorId) : nullptr;
    const auto [first, second] = action.guildleveWork;
    // Withdrawing the content command stays allowed once the leve has ended, so its cleanup can run.
    const bool withdraw = action.guildleveIndex == 0 && first == 0;
    if (director == nullptr || action.guildleveIndex > 5 ||
        (!withdraw && (director->guildleve->phase != MapDirectorState::Guildleve::Phase::Started || director->guildleve->pendingTerminalJournal)))
    {
        return FailLuaAction(result, status, "DirectorUpdateGuildleveWork");
    }
    std::vector<protocol::map::SetActorPropertyValue> values;
    std::string_view                                  target;
    if (action.guildleveIndex == 0)
    {
        // xivl-client-scripts:docs/content-command-client-route.md: the director's synced command pair.
        target = "directorWork/contentCommand";
        values.push_back(protocol::map::MakeSetActorPropertyUInt32(hash::MurmurHash2("directorWork.contentCommand"), first));
        values.push_back(protocol::map::MakeSetActorPropertyUInt32(hash::MurmurHash2("directorWork.contentCommandSub"), second));
    }
    else if (action.guildleveIndex == 1)
    {
        // No retail capture of the detect counter.
        target                            = kGuildleveWorkInfoTarget;
        director->guildleve->detectNumber = static_cast<std::uint8_t>(std::min<std::uint32_t>(first, 255));
        values.push_back(DetectNumberValue(*director->guildleve->detectNumber));
    }
    else if (action.guildleveIndex == 5)
    {
        // Only a Director that shows the ally row holds the value.
        if (!director->guildleve->npcHp)
        {
            return true;
        }
        target                     = kGuildleveWorkInfoTarget;
        director->guildleve->npcHp = static_cast<std::uint8_t>(std::min<std::uint32_t>(first, 100));
        values.push_back(NpcHpValue(*director->guildleve->npcHp));
    }
    else if (action.guildleveIndex == 4)
    {
        // No retail capture of the search count. The client reads it signed and hides the row below 0.
        target                            = kGuildleveWorkInfoTarget;
        director->guildleve->searchNumber = static_cast<std::uint8_t>(std::min<std::uint32_t>(first, 127));
        values.push_back(SearchNumberValue(*director->guildleve->searchNumber));
    }
    else if (action.guildleveIndex == 3)
    {
        // No retail capture of the round count.
        target                          = kGuildleveWorkInfoTarget;
        director->guildleve->roundCount = MapDirectorState::Guildleve::RoundCount{
            static_cast<std::uint8_t>(std::min<std::uint32_t>(first, 255)),
            static_cast<std::uint8_t>(std::min<std::uint32_t>(second, 255))
        };
        const auto round = RoundCountValues(*director->guildleve->roundCount);
        values.insert(values.end(), round.begin(), round.end());
    }
    else
    {
        // No retail capture of the defense clock.
        target                  = kGuildleveWorkInfoTarget;
        const std::uint32_t now = CurrentSecondsUtc();
        const std::uint32_t age = now > director->guildleve->startTime ? now - director->guildleve->startTime : 0;

        director->guildleve->defenseClock = MapDirectorState::Guildleve::DefenseClock{
            static_cast<std::uint16_t>(std::min<std::uint32_t>(first, 0x7FFF)),
            static_cast<std::uint16_t>(std::min<std::uint32_t>(age, 0x7FFF)),
            second != 0
        };
        const auto clock = DefenseClockValues(*director->guildleve->defenseClock);
        values.insert(values.end(), clock.begin(), clock.end());
    }
    return AppendLuaActionResult(result, status, SetActorPropertyValues(status.sessionId, director->actorId, target, values), "DirectorUpdateGuildleveWork");
}

bool MapRuntime::SaveGuildleveTerminal(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    MapSession&                session,
    MapDirectorState&          director)
{
    if (session.guildleveTerminalSaving)
    {
        return FailLuaAction(result, status, "guildleveTerminalSavePending");
    }
    const auto ownerId              = session.sessionId;
    const auto ownerGeneration      = session.registrationGeneration;
    session.guildleveTerminalSaving = true;
    GenericVarScopeExit terminalSaveScope{ [this, ownerId, ownerGeneration]
                                           {
                                               if (auto* current = sessions_.GetSession(ownerId);
                                                   current && current->registrationGeneration == ownerGeneration)
                                               {
                                                   current->guildleveTerminalSaving = false;
                                               }
                                           } };
    auto&                       live  = *director.guildleve;
    CharacterRegionalGuildleve* entry = FindRegionalGuildleve(session, live.guildleveId);
    if (!session.character || entry == nullptr || !live.pendingTerminalJournal ||
        entry->attemptCount != live.attemptCount)
    {
        return FailLuaAction(result, status, "DirectorEndGuildleve");
    }
    const bool pendingAcquisition = std::any_of(session.contentAreas.begin(), session.contentAreas.end(), [&](const auto& area)
                                                {
                                                    return area.guildleveId == live.guildleveId && area.guildleveAttemptCount == live.attemptCount &&
                                                           std::any_of(area.spawnedActors.begin(), area.spawnedActors.end(), [](const auto& member)
                                                                       {
                                                                           return member.guildleveItemUnknown;
                                                                       });
                                                });
    if (pendingAcquisition)
    {
        live.terminalRetryAtMillis = CurrentMillisecondsUtc() + 5000U;
        return FailLuaAction(result, status, "guildleveItemReloadRequired");
    }
    if (const auto definition = luaRuntime_ ? luaRuntime_->FindGuildleveDefinition(live.guildleveId) : std::nullopt;
        definition && live.pendingTerminalJournal->state == CharacterRegionalGuildleve::AttemptState::Completed && live.pendingTerminalJournal->rewardClaimed == false)
    {
        const auto completion = live.pendingTerminalJournal->completionTime;
        const auto area       = std::find_if(session.contentAreas.begin(), session.contentAreas.end(), [&director](const auto& candidate)
                                             {
                                           return candidate.guildleveDirectorActorId == director.actorId;
                                             });
        ApplyGuildleveCompletionReward(*live.pendingTerminalJournal, definition->catalog, live.selectedDifficulty, completion > live.startTime && live.startTime != 0 ? completion - live.startTime : 0, area != session.contentAreas.end() ? LinkedGuildleveMembers(*area) : 0);
    }
    CharacterRegionalGuildleve       journal = *live.pendingTerminalJournal;
    std::vector<protocol::SubPacket> experienceSends;
    CharacterSaveResult              saved;
    if (journal.state == CharacterRegionalGuildleve::AttemptState::Completed)
    {
        saved = SaveGuildleveCompletion(ownerId, journal, result, experienceSends);
        // A reload or level-up can replace the journal rows.
        auto* current = sessions_.GetSession(ownerId);
        entry         = current && current->registrationGeneration == ownerGeneration ? FindRegionalGuildleve(*current, live.guildleveId) : nullptr;
        if (entry == nullptr)
        {
            return FailLuaAction(result, status, "DirectorEndGuildleve");
        }
    }
    else
    {
        saved = SaveRegionalGuildleve(session.character->id, journal);
    }
    if (!saved.Succeeded())
    {
        live.terminalRetryAtMillis      = saved.error == CharacterRepositoryError::QueryFailed || saved.error == CharacterRepositoryError::TransactionFailed
                                              ? CurrentMillisecondsUtc() + 5000U
                                              : std::numeric_limits<std::uint64_t>::max();
        result.characterRepositoryError = saved.error;
        return FailLuaAction(result, status, "DirectorEndGuildleve");
    }
    if (journal.state == CharacterRegionalGuildleve::AttemptState::Failed)
    {
        session.guildleveItemReloadPending = true;
        const auto cleanup                 = CleanupGuildleveAttemptItems(session.character->id, journal.guildleveId, journal.attemptCount);
        if (!cleanup.Succeeded())
        {
            session.guildleveItemReloadPending = cleanup.resultCode == InventorySaveResult::Unknown;
            live.terminalRetryAtMillis         = CurrentMillisecondsUtc() + 5000U;
            result.characterRepositoryError    = cleanup.error;
            return FailLuaAction(result, status, "DirectorEndGuildleve");
        }
        ApplyAirshipInventory(*session.character, *cleanup.character, cleanup.character->nextGeneratedServerItemIdFloor);
        result.clientSends.insert(result.clientSends.end(), cleanup.clientSends.begin(), cleanup.clientSends.end());
        session.guildleveItemReloadPending = false;
    }
    *entry = journal;
    // The client reward dialog shows the clear time as elapsed seconds, so capture it
    // before the terminal state clears startTime.
    live.elapsedSeconds = journal.completionTime > live.startTime ? journal.completionTime - live.startTime : 0;
    live.startTime      = 0;
    live.completionTime = journal.completionTime;
    live.phase          = journal.state == CharacterRegionalGuildleve::AttemptState::Completed
                              ? MapDirectorState::Guildleve::Phase::Completed
                              : MapDirectorState::Guildleve::Phase::Failed;
    if (journal.state == CharacterRegionalGuildleve::AttemptState::Completed)
    {
        // Retail raises the attention banner and the log line before the finish signal.
        // xivl-captures:docs/guildleve-12487-observed-lifecycle.md#completion-notice.
        std::vector<std::uint8_t> params;
        protocol::game::support::AppendLuaInt32(params, static_cast<std::int32_t>(live.guildleveId));
        protocol::game::support::AppendLuaEnd(params);
        std::array<MapLuaRuntimeActionArgument, 5> attention{};
        attention[0].type        = MapLuaRuntimeActionArgumentType::String;
        attention[0].stringValue = "attention";
        attention[1].type        = MapLuaRuntimeActionArgumentType::ActorId;
        attention[1].actorId     = kWorldMasterActorId;
        attention[2].type        = MapLuaRuntimeActionArgumentType::String;
        attention[3].type        = MapLuaRuntimeActionArgumentType::Number;
        attention[3].numberValue = static_cast<double>(kGuildleveCompletedTextId);
        attention[4].type        = MapLuaRuntimeActionArgumentType::Number;
        attention[4].numberValue = static_cast<double>(live.guildleveId);
        const auto banner        = runtime_detail::EncodeLuaRuntimeActionParams(attention);
        const auto noticeFor     = [&](const std::uint32_t sessionId, const std::uint32_t characterId)
        {
            std::vector<protocol::SubPacket> sends;
            if (auto packet = banner ? protocol::map::BuildUserDataPacket(characterId, *banner) : std::nullopt)
            {
                sends.push_back(std::move(*packet));
            }
            auto line = SendGameMessage(sessionId, characterId, kWorldMasterActorId, kGuildleveCompletedTextId, protocol::map::kMessageTypeSystem, params);
            sends.insert(sends.end(), std::make_move_iterator(line.clientSends.begin()), std::make_move_iterator(line.clientSends.end()));
            return sends;
        };
        // CALIBRATION: the retained capture shows one recipient. Every connected area
        // participant gets the notice, helpers with no accepted leve included.
        auto ownerNotice = noticeFor(ownerId, session.character->id);
        result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(ownerNotice.begin()), std::make_move_iterator(ownerNotice.end()));
        result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(experienceSends.begin()), std::make_move_iterator(experienceSends.end()));
        for (const auto& area : session.contentAreas)
        {
            if (area.isFinished || area.guildleveDirectorActorId != director.actorId)
            {
                continue;
            }
            ForEachConnectedHelper(sessions_, area, ownerId, [&](const std::uint32_t sessionId, const std::uint32_t characterId)
                                   {
                                       AppendPendingSessionSends(sessionId, noticeFor(sessionId, characterId));
                                   });
        }
        live.signal = 0xFF;
        for (const auto& [target, value] : BuildGuildleveSignalGroups(live))
        {
            if (!AppendLuaActionResult(result, status, SetActorPropertyValues(status.sessionId, director.actorId, target, std::span(&value, 1)), "DirectorEndGuildleve"))
            {
                live.terminalRetryAtMillis = CurrentMillisecondsUtc() + 5000U;
                return false;
            }
        }
    }
    live.pendingTerminalJournal.reset();
    live.terminalRetryAtMillis = 0;
    for (auto& area : session.contentAreas)
    {
        if (!area.isFinished && area.guildleveDirectorActorId == director.actorId)
        {
            static_cast<void>(SyncGuildleveParticipants(session, area));
            if (area.inPlace)
            {
                // The run is over for everyone in it, so the duty group, and with it the
                // duty nameplate icon, ends now rather than when the area is torn down.
                const auto release = [&area](MapSession& held, std::vector<protocol::SubPacket>& sends)
                {
                    const std::uint64_t groupId = held.currentContentGroupId;
                    if (groupId == 0)
                    {
                        return;
                    }
                    if (!held.isLinkDead)
                    {
                        static_cast<void>(runtime_detail::AppendDutyGroupRelease(held, area.directorActorId, groupId, sends));
                    }
                    std::erase_if(held.contentGroups, [groupId](const MapContentGroupState& group)
                                  {
                                      return group.groupId == groupId;
                                  });
                    for (MapDirectorState& heldDirector : held.directors)
                    {
                        if (heldDirector.contentGroupId == groupId)
                        {
                            heldDirector.contentGroupId = 0;
                        }
                    }
                    held.activeBattleCommand.ClearPendingPlayerCommand();
                    held.currentContentGroupId = 0;
                };
                release(session, result.clientSends);
                for (const auto& participant : area.participants)
                {
                    auto* member = sessions_.GetSession(participant.sessionId);
                    if (!member || member->registrationGeneration != participant.registrationGeneration)
                    {
                        continue;
                    }
                    std::vector<protocol::SubPacket> sends;
                    release(*member, sends);
                    if (!sends.empty())
                    {
                        AppendPendingSessionSends(member->sessionId, std::move(sends));
                    }
                }
            }
        }
    }
    return true;
}

bool MapRuntime::SpawnGuildleveBonusChest(
    MapRuntimeResult& result, const MapLuaRuntimeStatus& status, MapSession& session, MapContentAreaState& contentArea, const MapDirectorState& director, std::uint64_t nowMillis)
{
    auto* area = &contentArea;
    if (area->guildleveBonusChestRolled)
    {
        return true;
    }
    // A departed starter cannot anchor or claim the chest. Select a continuing
    // participant before the one-shot roll is consumed.
    const MapSession* anchor = &session;
    if (area->guildleveOwnerRemoved && !area->isFinished)
    {
        anchor = nullptr;
        for (const auto& participant : area->participants)
        {
            const auto* member = sessions_.GetSession(participant.sessionId);
            if (member && member->character && !member->isLinkDead && !member->guildleveSessionSuspended &&
                member->registrationGeneration == participant.registrationGeneration && member->registrationGeneration != 0 &&
                member->zoneId == area->parentZoneId && CharacterInContentScope(*member, *area) && ResolveParticipantArea(*member) == area)
            {
                anchor = member;
                break;
            }
        }
        if (!anchor)
        {
            // The field may be momentarily empty; a later tick can still succeed.
            return true;
        }
    }
    area->guildleveBonusChestRolled = true;
    if (area->isFinished || area->ownerSessionId != session.sessionId || area->guildleveDirectorActorId != director.actorId ||
        area->guildleveAttemptCount != director.guildleve->attemptCount)
    {
        return true;
    }
    const auto definition = luaRuntime_ ? luaRuntime_->FindGuildleveDefinition(area->guildleveId) : std::nullopt;
    if (!definition || definition->catalog.level == 0)
    {
        return true;
    }
    const auto& rules = data::guildleves::LoadBonusChestRules();
    if (std::find(rules.classTypes.begin(), rules.classTypes.end(), definition->catalog.classType) == rules.classTypes.end())
    {
        return true;
    }
    const bool ownerAnchor = anchor == &session;
    if (ownerAnchor && (!session.character || session.registrationGeneration == 0 || session.zoneId != area->parentZoneId ||
                        !CharacterInContentScope(session, *area) ||
                        FindCurrentContentArea(session, area->parentZoneId) != area))
    {
        return true;
    }
    MapContentAreaState::BonusChest chest;
    chest.registrationGeneration      = anchor->registrationGeneration;
    chest.worldRegistrationGeneration = anchor->worldRegistrationGeneration;
    chest.transaction                 = std::make_shared<NormalLootTransaction>();
    chest.transaction->characterId    = anchor->character->id;
    const auto draw                   = [&](std::uint64_t count)
    {
        const double value = normalLootDraw_ ? normalLootDraw_() : std::uniform_real_distribution<double>(0.0, 100.0)(normalLootRandom_);
        return static_cast<std::uint64_t>(std::clamp(value, 0.0, std::nextafter(100.0, 0.0)) * static_cast<double>(count) / 100.0);
    };
    const bool faction = std::any_of(rules.factionIdRanges.begin(), rules.factionIdRanges.end(), [&](const auto& range)
                                     {
                                         return area->guildleveId >= range[0] && area->guildleveId <= range[1];
                                     });
    // Every participant still in the run raises the ordinary chance.
    const auto present = std::count_if(area->participants.begin(), area->participants.end(), [&](const auto& participant)
                                       {
                                           const auto* member = sessions_.GetSession(participant.sessionId);
                                           return member && !member->isLinkDead && member->registrationGeneration == participant.registrationGeneration && ResolveParticipantArea(*member) == area;
                                       });
    const auto players = static_cast<std::size_t>(present) + (area->guildleveOwnerRemoved ? 0U : 1U);
    if (!faction && draw(100) >= data::guildleves::BonusChestSpawnChance(rules, players))
    {
        return true;
    }
    auto tier = rules.factionTier;
    if (!faction)
    {
        std::uint64_t total = 0;
        for (const auto& entry : rules.tiers)
        {
            total += entry.weight;
        }
        auto roll = draw(total);
        for (const auto& entry : rules.tiers)
        {
            if (roll < entry.weight)
            {
                tier = entry;
                break;
            }
            roll -= entry.weight;
        }
    }
    const auto roll = data::guildleves::RollBonusChestRewards(rules, area->guildleveId, definition->catalog.level, faction, tier, draw);
    chest.rewards.emplace_back(kGilItemId, roll.gil);
    if (roll.hasItem)
    {
        chest.rewards.emplace_back(roll.item, roll.quantity);
    }
    std::uint32_t ordinal = 1;
    for (const auto& actor : area->spawnedActors)
    {
        const auto member = actor.actorId & kContentActorMemberMask;
        if (member > kContentSpawnActorNumberBase)
        {
            ordinal = std::max(ordinal, member - kContentSpawnActorNumberBase + 1);
        }
    }
    if (ordinal > kContentActorMemberMask - kContentSpawnActorNumberBase)
    {
        return FailLuaAction(result, status, "Guildleve bonus chest actor space exhausted");
    }
    MapLuaRuntimeAction spawn;
    spawn.contentAreaId        = area->contentAreaId;
    spawn.hasContentAreaId     = true;
    spawn.actorId              = MakeContentSpawnActorId(area->parentZoneId, area->instanceSlot, ordinal);
    spawn.contentActorClassId  = rules.actorClassId;
    spawn.contentActorUniqueId = "GuildleveBonusTreasureBox";
    spawn.contentActorPosition = anchor->character->position;
    if (const auto* captured = data::guildleves::FindBonusChestPosition(rules, area->guildleveId))
    {
        spawn.contentActorPosition.x        = captured->x;
        spawn.contentActorPosition.y        = captured->y;
        spawn.contentActorPosition.z        = captured->z;
        spawn.contentActorPosition.rotation = captured->rotation;
    }
    else
    {
        spawn.contentActorPosition.x += std::sin(spawn.contentActorPosition.rotation) * rules.anchorOffset;
        spawn.contentActorPosition.z += std::cos(spawn.contentActorPosition.rotation) * rules.anchorOffset;
    }
    if (!ApplyLuaContentAreaSpawnActor(result, status, spawn))
    {
        return false;
    }
    chest.actorId                 = spawn.actorId;
    chest.expiresAtMillis         = nowMillis + static_cast<std::uint64_t>(rules.lifetimeSeconds) * 1000;
    chest.transaction->markerName = NormalLootReceiptName(anchor->sessionId, ++guildleveChestReceiptGeneration_);
    // Each enrolled participant claims the selected quote through a separate receipt.
    for (const auto& participant : area->participants)
    {
        const auto* member = sessions_.GetSession(participant.sessionId);
        if (!member || member->registrationGeneration != participant.registrationGeneration || ResolveParticipantArea(*member) != area)
        {
            continue;
        }
        auto transaction         = std::make_shared<NormalLootTransaction>();
        transaction->characterId = member->ActorId();
        transaction->markerName  = NormalLootReceiptName(member->sessionId, ++guildleveChestReceiptGeneration_);
        chest.participantTransactions.emplace(member->sessionId, std::move(transaction));
    }
    area->guildleveBonusChest = std::move(chest);
    // Normal content spawn streams the chest together with the completion warp point.
    return true;
}

MapRuntime::GuildleveBonusChestOpenResult MapRuntime::OpenGuildleveBonusChest(MapSession& session, std::uint32_t actorId)
{
    if (!session.character || session.currentEventOwner != actorId ||
        session.currentEventName != "talkDefault")
    {
        return GuildleveBonusChestOpenResult::NotEligible;
    }
    if (!luaRuntime_ || outerGenericVars_)
    {
        return GuildleveBonusChestOpenResult::Busy;
    }
    auto* area = FindOwnedGuildleveContentArea(session, session.zoneId);
    if (const auto* shared = ResolveParticipantArea(session); !area && shared && shared->guildleveId != 0)
    {
        auto* owner = sessions_.GetSession(shared->ownerSessionId);
        area        = owner ? FindContentArea(*owner, shared->contentAreaId) : nullptr;
    }
    if (!area || area->isFinished || !area->guildleveBonusChest || area->guildleveBonusChest->actorId != actorId ||
        !CharacterInContentScope(session, *area) || FindCurrentContentArea(session, area->parentZoneId) != area ||
        CurrentMillisecondsUtc() >= area->guildleveBonusChest->expiresAtMillis)
    {
        return GuildleveBonusChestOpenResult::NotEligible;
    }
    const auto& chest = *area->guildleveBonusChest;
    if (AdmissionBarrierEnabled() && !AuthorizeAdmissionTraffic(session.sessionId, session.admissionStatus))
    {
        return GuildleveBonusChestOpenResult::Busy;
    }
    if (area->ownerSessionId != session.sessionId && std::none_of(area->participants.begin(), area->participants.end(), [&](const auto& member)
                                                                  {
                                                                      return member.sessionId == session.sessionId && member.registrationGeneration == session.registrationGeneration &&
                                                                             member.worldRegistrationGeneration == session.worldRegistrationGeneration;
                                                                  }))
    {
        return GuildleveBonusChestOpenResult::NotEligible;
    }
    const bool owns      = area->ownerSessionId == session.sessionId;
    const auto recipient = chest.participantTransactions.find(session.sessionId);
    if ((owns && (chest.registrationGeneration != session.registrationGeneration || chest.worldRegistrationGeneration != session.worldRegistrationGeneration)) ||
        (!owns && (recipient == chest.participantTransactions.end() || !recipient->second || recipient->second->characterId != session.character->id)))
    {
        return GuildleveBonusChestOpenResult::NotEligible;
    }
    const auto transaction = owns ? chest.transaction : recipient->second;
    if (transaction->sharedStatus->status == NormalLootStatus::Terminal)
    {
        return GuildleveBonusChestOpenResult::AlreadyOpened;
    }
    if (!normalLoot_.contains(transaction->markerName))
    {
        if (!AirshipInventoryReady(session))
        {
            return GuildleveBonusChestOpenResult::Busy;
        }
        auto loot = std::make_shared<data::mobs::LootDefinition>();
        for (const auto& [itemId, quantity] : chest.rewards)
        {
            if (quantity != 0)
            {
                loot->drops.push_back({ itemId, quantity, 100.0 });
            }
        }
        auto record             = std::make_shared<NormalLootRecord>();
        record->sessionId       = session.sessionId;
        record->characterId     = session.character->id;
        record->mapGeneration   = session.registrationGeneration;
        record->worldGeneration = session.worldRegistrationGeneration;
        record->loot            = std::move(loot);
        record->selected        = true;
        record->won             = true;
        record->refusePartial   = true;
        record->transaction     = transaction;
        normalLoot_.emplace(transaction->markerName, std::move(record));
    }
    const auto record  = normalLoot_.at(transaction->markerName);
    const bool granted = RetryNormalLootRecord(record);
    if (!granted && !record->planPending)
    {
        // No saved operation was issued. The next interaction may plan against a freed bag.
        normalLoot_.erase(transaction->markerName);
    }
    return granted ? GuildleveBonusChestOpenResult::Opened : record->capacityRefused ? GuildleveBonusChestOpenResult::Full
                                                                                     : GuildleveBonusChestOpenResult::Busy;
}

void MapRuntime::TickGuildleveBonusChest(MapSession& session, MapContentAreaState& area, std::uint64_t nowMillis)
{
    if (area.guildleveId != 0 && !area.guildleveBonusChestRolled)
    {
        const auto* master  = FindGuildleveDirector(session, area.guildleveDirectorActorId);
        const auto* journal = FindRegionalGuildleve(session, area.guildleveId);
        if (master && journal && master->guildleve->phase == MapDirectorState::Guildleve::Phase::Completed &&
            !master->guildleve->pendingTerminalJournal && journal->state == CharacterRegionalGuildleve::AttemptState::Completed &&
            journal->attemptCount == area.guildleveAttemptCount)
        {
            // Death callbacks hold roster references. This tick runs before roster iteration.
            MapLuaRuntimeStatus status;
            status.sessionId   = session.sessionId;
            status.characterId = session.ActorId();
            status.zoneId      = area.parentZoneId;
            MapRuntimeResult spawned;
            if (!SpawnGuildleveBonusChest(spawned, status, session, area, *master, nowMillis))
            {
                ShowErrorFmt("Guildleve {} bonus chest could not spawn in content area {}", area.guildleveId, area.contentAreaId);
            }
            AppendPendingSessionSends(session.sessionId, std::move(spawned.clientSends));
        }
    }
    if (!area.guildleveBonusChest)
    {
        return;
    }
    auto& chest = *area.guildleveBonusChest;
    // A removed starter has no claim, so its unopened transaction must not hold the chest open.
    const bool opened = (area.guildleveOwnerRemoved || chest.transaction->sharedStatus->status == NormalLootStatus::Terminal) &&
                        std::all_of(chest.participantTransactions.begin(), chest.participantTransactions.end(), [](const auto& recipient)
                                    {
                                        return recipient.second->sharedStatus->status == NormalLootStatus::Terminal;
                                    });
    if (opened && !chest.opened)
    {
        chest.opened          = true;
        chest.expiresAtMillis = nowMillis + data::guildleves::LoadBonusChestRules().openedLifetimeMillis;
    }
    if (nowMillis < chest.expiresAtMillis)
    {
        return;
    }
    MapLuaRuntimeStatus status;
    status.sessionId = session.sessionId;
    MapLuaRuntimeAction despawn;
    despawn.actorId = chest.actorId;
    MapRuntimeResult result;
    if (ApplyLuaWorldManagerDespawnActor(result, status, despawn))
    {
        area.guildleveBonusChest.reset();
        AppendPendingSessionSends(session.sessionId, std::move(result.clientSends));
    }
}

bool MapRuntime::ApplyLuaGuildleveEnd(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (!action.guildleveSucceeded)
    {
        return FailLuaAction(result, status, "DirectorEndGuildleve");
    }
    MapSession*                 session  = sessions_.GetSession(status.sessionId);
    MapDirectorState*           director = session != nullptr ? FindGuildleveDirector(*session, action.actorId) : nullptr;
    CharacterRegionalGuildleve* entry    = director != nullptr ? FindRegionalGuildleve(*session, director->guildleve->guildleveId) : nullptr;
    if (director == nullptr || entry == nullptr || entry->attemptCount != director->guildleve->attemptCount)
    {
        return FailLuaAction(result, status, "DirectorEndGuildleve");
    }
    if (session->guildleveItemReloadPending)
    {
        return FailLuaAction(result, status, "guildleveItemReloadRequired");
    }
    auto& live = *director->guildleve;
    if (!live.pendingTerminalJournal)
    {
        if (live.phase != MapDirectorState::Guildleve::Phase::Started || entry->state != CharacterRegionalGuildleve::AttemptState::Active ||
            entry->aimCurrent != entry->aimTargets)
        {
            return FailLuaAction(result, status, "DirectorEndGuildleve");
        }
        CharacterRegionalGuildleve journal = *entry;
        journal.SetAttemptState(CharacterRegionalGuildleve::AttemptState::Completed);
        journal.startTime           = 0;
        journal.completionTime      = std::max<std::uint32_t>(CurrentSecondsUtc(), 1);
        live.pendingTerminalJournal = journal;
    }
    return SaveGuildleveTerminal(result, status, *session, *director);
}

bool MapRuntime::ApplyLuaGuildleveAbandon(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession*       session  = sessions_.GetSession(status.sessionId);
    MapDirectorState* director = session != nullptr ? FindGuildleveDirector(*session, action.actorId) : nullptr;
    if (director && director->isParticipantMirror)
    {
        return RemoveGuildleveParticipant(*session) || FailLuaAction(result, status, "Guildleve participant abandonment save failed");
    }
    CharacterRegionalGuildleve* entry = director != nullptr ? FindRegionalGuildleve(*session, director->guildleve->guildleveId) : nullptr;
    if (director == nullptr || entry == nullptr || entry->attemptCount != director->guildleve->attemptCount)
    {
        return FailLuaAction(result, status, "DirectorAbandonGuildleve");
    }
    if (session->guildleveItemReloadPending)
    {
        return FailLuaAction(result, status, "guildleveItemReloadRequired");
    }
    const auto  clearDefinition = luaRuntime_ == nullptr ? std::nullopt : luaRuntime_->FindGuildleveDefinition(entry->guildleveId);
    const auto* clearArea       = FindOwnedGuildleveContentArea(*session, session->zoneId);
    if (clearDefinition && clearDefinition->catalog.placement &&
        clearDefinition->catalog.placement->objectiveMode == data::guildleves::ObjectiveMode::KillAll &&
        clearArea && clearArea->guildleveDirectorActorId == director->actorId &&
        std::any_of(clearArea->spawnedActors.begin(), clearArea->spawnedActors.end(), [](const auto& actor)
                    {
                        return actor.guildleveItemPending && actor.guildleveClearObservedTimeUtc != 0;
                    }))
    {
        return FailLuaAction(result, status, "Guildleve clear progress must save before abandonment");
    }
    auto& live = *director->guildleve;
    if (!live.pendingTerminalJournal)
    {
        if (live.phase != MapDirectorState::Guildleve::Phase::Started || entry->state != CharacterRegionalGuildleve::AttemptState::Active)
        {
            return FailLuaAction(result, status, "DirectorAbandonGuildleve");
        }
        CharacterRegionalGuildleve journal = *entry;
        journal.SetAttemptState(CharacterRegionalGuildleve::AttemptState::Failed);
        journal.startTime           = 0;
        journal.completionTime      = std::max<std::uint32_t>(CurrentSecondsUtc(), 1);
        live.pendingTerminalJournal = journal;
    }
    return SaveGuildleveTerminal(result, status, *session, *director);
}

void MapRuntime::RescaleGuildleveEnemies(MapContentAreaState& area, const std::uint16_t levelDrop)
{
    const auto scaling = data::guildleves::PartyScalingPercent(area.guildleveId, static_cast<std::uint32_t>(1 + area.participants.size()));
    for (auto& actor : area.spawnedActors)
    {
        const MobState*     live       = actor.isBattleNpc && actor.isHostile && !actor.isDefeated ? mobs_.Get(actor.actorId) : nullptr;
        const auto*         spawnPoint = live != nullptr ? mobSpawnPoints_.Find(area.parentZoneId, area.areaName, actor.battleNpcId) : nullptr;
        const std::uint16_t level      = live != nullptr ? static_cast<std::uint16_t>(std::max<int>(1, live->level - levelDrop)) : 0;
        auto                parameters = spawnPoint != nullptr && spawnPoint->isHostile
                                             ? runtime_detail::ResolveContentBattleParameters(*spawnPoint, level, runtime_detail::IsHardPrivateContent(area), false)
                                             : std::nullopt;
        if (!parameters.has_value())
        {
            continue;
        }
        runtime_detail::ScaleGuildlevePartyStats(*parameters, scaling.first, scaling.second);
        MobState&           mob   = mobs_.GetOrCreate(actor.actorId);
        const std::uint64_t hp    = mob.hp;
        const std::uint64_t mp    = mob.mp;
        const std::uint64_t hpMax = std::max<std::uint64_t>(mob.hpMax, 1U);
        const std::uint64_t mpMax = std::max<std::uint64_t>(mob.mpMax, 1U);
        ApplyMobParameters(*parameters, level, mob);
        actor.level = level;
        // The current HP and MP keep their share of the new maxima.
        mob.hp = hp == 0 ? 0U : static_cast<std::uint32_t>(std::max<std::uint64_t>(hp * mob.hpMax / hpMax, 1U));
        mob.mp = static_cast<std::uint32_t>(mp * mob.mpMax / mpMax);
        // Every run member who already sees the enemy reads its new level and HP.
        std::vector<protocol::SubPacket> state;
        static_cast<void>(AppendActorStateAtQuicklyForAll(state, actor.actorId));
        const std::array<protocol::map::SetActorPropertyValue, 1> levelValue = {
            protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.parameterSave.state_mainSkillLevel"), level)
        };
        std::vector<std::uint32_t> viewers{ area.ownerSessionId };
        for (const auto& participant : area.participants)
        {
            viewers.push_back(participant.sessionId);
        }
        for (const auto sessionId : viewers)
        {
            const MapSession* viewer = sessions_.GetSession(sessionId);
            if (!viewer || viewer->isLinkDead || std::find(viewer->streamedActorIds.begin(), viewer->streamedActorIds.end(), actor.actorId) == viewer->streamedActorIds.end())
            {
                continue;
            }
            auto sends = SetActorPropertyValues(sessionId, actor.actorId, "charaWork/stateForAll", levelValue);
            sends.clientSends.insert(sends.clientSends.end(), state.begin(), state.end());
            AppendPendingSessionSends(sessionId, std::move(sends.clientSends));
        }
    }
}

bool MapRuntime::ApplyLuaGuildleveLowerDifficulty(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession*       session    = sessions_.GetSession(status.sessionId);
    MapDirectorState* director   = session != nullptr ? FindGuildleveDirector(*session, action.actorId) : nullptr;
    const auto        definition = director != nullptr && luaRuntime_ != nullptr ? luaRuntime_->FindGuildleveDefinition(director->guildleve->guildleveId) : std::nullopt;
    const bool        combat     = definition && definition->catalog.placement && definition->catalog.placement->objectiveMode != data::guildleves::ObjectiveMode::GatherItems && definition->catalog.placement->objectiveMode != data::guildleves::ObjectiveMode::GatherPoints;
    // Only the owner of a running combat run with a star choice may step the difficulty down.
    if (director == nullptr || director->isParticipantMirror || !combat || data::guildleves::HasFixedDifficulty(definition->catalog) ||
        director->guildleve->phase != MapDirectorState::Guildleve::Phase::Started || director->guildleve->pendingTerminalJournal ||
        director->guildleve->selectedDifficulty > 4 || action.guildleveIndex >= director->guildleve->selectedDifficulty)
    {
        return FailLuaAction(result, status, "DirectorLowerGuildleveDifficulty");
    }
    auto area = std::find_if(session->contentAreas.begin(), session->contentAreas.end(), [&](const auto& candidate)
                             {
                                 return !candidate.isFinished && candidate.ownerSessionId == session->sessionId && candidate.guildleveDirectorActorId == director->actorId;
                             });
    if (area == session->contentAreas.end())
    {
        return FailLuaAction(result, status, "DirectorLowerGuildleveDifficulty");
    }
    const std::uint16_t levelDrop           = static_cast<std::uint16_t>(data::guildleves::MobLevelBonus(definition->catalog, director->guildleve->selectedDifficulty) -
                                                                         data::guildleves::MobLevelBonus(definition->catalog, action.guildleveIndex));
    director->guildleve->selectedDifficulty = action.guildleveIndex;
    // Living enemies drop to the new star's level now. Later spawns read the selected difficulty.
    RescaleGuildleveEnemies(*area, levelDrop);
    // The owner's script reports the new star level to the owner. Every other member hears it here.
    std::vector<std::uint8_t> stars;
    protocol::game::support::AppendLuaInt32(stars, static_cast<std::int32_t>(action.guildleveIndex) + 1);
    protocol::game::support::AppendLuaEnd(stars);
    for (const auto& participant : area->participants)
    {
        const MapSession* member = sessions_.GetSession(participant.sessionId);
        if (member == nullptr || !member->character)
        {
            continue;
        }
        auto sent = SendGameMessage(participant.sessionId, member->character->id, kWorldMasterActorId, kGuildleveDifficultyLoweredTextId, protocol::map::kMessageTypeSystem, stars);
        // Each member's message goes out on its own session, not in the owner's reply.
        if (sent.error == EventRuntimeError::None)
        {
            AppendPendingSessionSends(participant.sessionId, std::move(sent.clientSends));
        }
    }
    return true;
}

namespace
{

[[nodiscard]] bool echoGuildleve(MapRuntimeResult& result, std::uint32_t characterId, std::uint32_t messageType, const std::string& text)
{
    if (AppendCommandEcho(characterId, messageType, "[guildleve] ", text, result.clientSends))
    {
        return true;
    }
    result.error = MapRuntimeError::PacketBuildFailed;
    return false;
}

} // namespace

bool MapRuntime::ApplyLuaWorldManagerGmAcceptGuildleve(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (!session || !session->character)
    {
        return FailLuaAction(result, status, "WorldManagerGmAcceptGuildleve");
    }
    // Every outcome is a reply, so a refusal does not stop the caller's batch.
    const auto reply = [&](const std::uint32_t messageType, const std::string& text)
    {
        return echoGuildleve(result, status.characterId, messageType, text);
    };
    const std::string id         = std::to_string(action.guildleveId);
    const auto        definition = luaRuntime_ ? luaRuntime_->FindGuildleveDefinition(action.guildleveId) : std::nullopt;
    if (definition && definition->catalog.placement && definition->catalog.placement->heldBack)
    {
        return reply(protocol::map::kMessageTypeSystemError, "Guildleve " + id + " is held back and cannot be accepted.");
    }
    // The publisher offers only up to five levels above the player.
    if (!definition || definition->catalog.level > std::max<std::uint16_t>(session->character->parameters.mainSkillLevel, 1) + 5)
    {
        return reply(protocol::map::kMessageTypeSystemError, "Guildleve " + id + " is not loaded or is above your level.");
    }
    const auto&                  entry = definition->catalog;
    GuildlevePublisherDefinition publisher;
    publisher.guildleveId = action.guildleveId;
    publisher.level       = entry.level;
    publisher.aims        = { static_cast<std::uint8_t>(entry.aim1), static_cast<std::uint8_t>(entry.aim2), static_cast<std::uint8_t>(entry.aim3), static_cast<std::uint8_t>(entry.aim4) };
    if (entry.placement)
    {
        // The accept freezes the levequest gil and the one-star EXP.
        // Completion writes the final reward.
        const auto* rewardRow = data::guildleves::FindRewardRow(data::guildleves::LoadRewardTable(), entry.guildleveId);
        publisher.freshQuote  = GuildlevePublisherQuote{ data::guildleves::OfferGil(entry, rewardRow), data::guildleves::CompletionReward(entry, rewardRow, 1, 0, data::guildleves::RewardShare::Full, 0).exp };
        if (entry.placement->faction)
        {
            publisher.faction      = entry.placement->faction->id;
            publisher.factionLeve  = true;
            publisher.creditReward = entry.placement->faction->creditReward;
            publisher.creditCost   = data::guildleves::FactionCreditCost(*entry.placement->faction, entry);
        }
    }
    const auto accepted = AcceptGuildleveWithoutOffer(status.characterId, action.guildleveId, std::span(&publisher, 1), static_cast<std::int64_t>(CurrentSecondsUtc()), ActiveMapSettings().guildleveResetUtcOffsetSeconds);
    if (accepted.refusal != GuildlevePublisherRefusal::None)
    {
        const char* text = "The Guildleve journal is full; nothing changed.";
        if (accepted.refusal == GuildlevePublisherRefusal::NoAllowance)
        {
            text = "No Guildleve allowance is left; nothing changed.";
        }
        else if (accepted.refusal == GuildlevePublisherRefusal::NoCredits)
        {
            text = "There are not enough faction credits; nothing changed.";
        }
        return reply(protocol::map::kMessageTypeSystemError, text);
    }
    if (!accepted.saveResult.Succeeded() || !accepted.applied)
    {
        return reply(protocol::map::kMessageTypeSystemError, "Guildleve " + id + " was not accepted: an attempt is running, it has no quote, or the save failed.");
    }
    // The same presentation the publisher's acceptance records.
    MapLuaRuntimeAction presentation;
    presentation.kind           = MapLuaRuntimeActionKind::SavedGuildlevePresentation;
    presentation.guildleveIndex = static_cast<std::uint8_t>(accepted.journal.slot);
    presentation.guildleveId    = action.guildleveId;
    presentation.savedGuildleve = accepted.journal;
    // A reconfirmed accepted leve keeps the history bonus its saved row carries.
    if (const auto* held = FindRegionalGuildleve(*session, action.guildleveId);
        !accepted.charged && held && held->slot == accepted.journal.slot && held->attemptCount == accepted.journal.attemptCount)
    {
        presentation.savedGuildleve->historyBonus = held->historyBonus;
    }
    return ApplyLuaRuntimeAction(result, status, presentation) &&
           reply(protocol::map::kMessageTypeSystem, "Accepted Guildleve " + id + ", attempt " + std::to_string(accepted.journal.attemptCount) + ". Allowance now " + std::to_string(accepted.allowance) + ".");
}

bool MapRuntime::ApplyLuaWorldManagerGmRestoreGuildleveAllowance(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (!session || !session->character)
    {
        return FailLuaAction(result, status, "WorldManagerGmRestoreGuildleveAllowance");
    }
    const auto reply = [&](const std::uint32_t messageType, const std::string& text)
    {
        return echoGuildleve(result, status.characterId, messageType, text);
    };
    const std::string id  = std::to_string(action.guildleveId);
    const auto*       row = FindRegionalGuildleve(*session, action.guildleveId);
    if (row == nullptr || row->state != CharacterRegionalGuildleve::AttemptState::Failed)
    {
        return reply(protocol::map::kMessageTypeSystemError, "Guildleve " + id + " has no abandoned attempt; no allowance was restored.");
    }
    const std::string abandoned = "Abandoned attempt " + std::to_string(row->attemptCount) + " of Guildleve " + id;
    const auto        balance   = RestoreGuildleveAllowance(status.characterId);
    return balance ? reply(protocol::map::kMessageTypeSystem, abandoned + ". Restored 1 allowance; now " + std::to_string(*balance) + ".")
                   : reply(protocol::map::kMessageTypeSystemError, abandoned + ", but its allowance was not restored.");
}

bool MapRuntime::ApplyLuaSavedLocalGuildlevePresentation(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    auto* session = sessions_.GetSession(status.sessionId);
    if (!session || !session->character || session->character->id != status.characterId ||
        status.sessionGeneration != session->registrationGeneration || !action.savedLocalGuildleve)
    {
        return FailLuaAction(result, status, "stale saved local Guildleve presentation");
    }
    const auto& savedGuildleve = *action.savedLocalGuildleve;
    if (savedGuildleve.slot >= 8 || savedGuildleve.questId == 0 || !savedGuildleve.attempt || savedGuildleve.abandoned || savedGuildleve.completed ||
        savedGuildleve.attempt->state != CharacterLocalGuildleveAttempt::State::Accepted)
    {
        return FailLuaAction(result, status, "invalid saved local Guildleve snapshot");
    }
    auto&      rows     = session->character->localGuildleves;
    const auto existing = std::find_if(rows.begin(), rows.end(), [&](const auto& row)
                                       {
                                           return row.slot == savedGuildleve.slot || row.questId == savedGuildleve.questId;
                                       });
    if (existing != rows.end())
    {
        if (existing->slot != savedGuildleve.slot || existing->questId != savedGuildleve.questId || !existing->attempt ||
            existing->attempt->variant != savedGuildleve.attempt->variant || existing->attempt->generation > savedGuildleve.attempt->generation ||
            (existing->attempt->generation == savedGuildleve.attempt->generation &&
             (existing->attempt->state != savedGuildleve.attempt->state || existing->attempt->attemptsRemaining != savedGuildleve.attempt->attemptsRemaining)) ||
            (existing->attempt->generation < savedGuildleve.attempt->generation &&
             (existing->attempt->state != CharacterLocalGuildleveAttempt::State::Failed || savedGuildleve.attempt->generation - existing->attempt->generation != 1)))
        {
            return FailLuaAction(result, status, "stale local Guildleve attempt application");
        }
    }
    const auto packet = BuildLocalGuildleveUpdatePacket(status.characterId, savedGuildleve);
    if (!packet)
    {
        return FailLuaAction(result, status, "invalid saved local Guildleve projection");
    }
    if (existing == rows.end())
    {
        rows.push_back(savedGuildleve);
    }
    else
    {
        *existing = savedGuildleve;
    }
    result.clientSends.push_back(*packet);
    return true;
}

bool MapRuntime::ApplyLuaSavedGuildlevePresentation(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    auto* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character || session->character->id != status.characterId ||
        status.sessionGeneration != session->registrationGeneration || action.guildleveIndex >= 8 || action.guildleveId == 0)
    {
        SetLuaActionFailure(result, status, "stale saved Guildleve presentation");
        return false;
    }
    if (!action.savedGuildleve || action.savedGuildleve->slot != action.guildleveIndex ||
        action.savedGuildleve->guildleveId != action.guildleveId ||
        action.savedGuildleve->state != CharacterRegionalGuildleve::AttemptState::Accepted)
    {
        SetLuaActionFailure(result, status, "invalid saved Guildleve snapshot");
        return false;
    }
    const CharacterRegionalGuildleve savedGuildleve = *action.savedGuildleve;
    auto&                            rows           = session->character->regionalGuildleves;
    const auto                       existing       = std::find_if(rows.begin(), rows.end(), [&](const auto& row)
                                                                   {
                                           return row.slot == savedGuildleve.slot || row.guildleveId == savedGuildleve.guildleveId;
                                                                   });
    if (existing != rows.end())
    {
        *existing = savedGuildleve;
    }
    else
    {
        rows.push_back(savedGuildleve);
    }
    const auto packet = BuildRegionalGuildleveUpdatePacket(status.characterId, savedGuildleve);
    if (!packet)
    {
        SetLuaActionFailure(result, status, "invalid saved Guildleve presentation");
        return false;
    }
    result.clientSends.push_back(*packet);
    return true;
}

bool MapRuntime::ApplyLuaClearedGuildlevePresentation(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    auto* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character || session->character->id != status.characterId ||
        status.sessionGeneration != session->registrationGeneration || action.clearedGuildleveSlots.empty())
    {
        SetLuaActionFailure(result, status, "stale cleared Guildleve presentation");
        return false;
    }
    auto& rows = session->character->regionalGuildleves;
    for (const auto slot : action.clearedGuildleveSlots)
    {
        std::erase_if(rows, [slot](const auto& row)
                      {
                          return row.slot == slot;
                      });
        const auto packet = BuildRegionalGuildleveClearPacket(status.characterId, slot);
        if (!packet)
        {
            SetLuaActionFailure(result, status, "invalid cleared Guildleve presentation");
            return false;
        }
        result.clientSends.push_back(*packet);
    }
    return true;
}

} // namespace bahamut::map
