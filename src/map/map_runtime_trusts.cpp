#include "map_runtime.h"

#include "actor/character_persistence.h"
#include "actor/player_init.h"
#include "log/log.h"
#include "map_runtime_internal.h"
#include "map_runtime_movement.h"
#include "map_runtime_social.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/s2c/0x0003_send_message.h"
#include "protocol/game/s2c/0x00d6_set_actor_appearance.h"
#include "protocol/sub_packet.h"
#include "utils/charutils.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{
namespace
{

inline constexpr std::size_t kPartySizeLimit = 8;
// A trust appears for a viewer this long after the viewer's ZoneInComplete, and each later
// trust of the same leader one stagger after the one before it.
inline constexpr std::uint64_t kTrustAppearDelayMillis   = 5000;
inline constexpr std::uint64_t kTrustAppearStaggerMillis = 1000;
// A trust World never added to a party is dropped after this long.
inline constexpr std::uint64_t kTrustWorldConfirmMillis = 15000;
// A removed trust's id stays reserved this long for World's removal to be observed.
inline constexpr std::uint64_t kTrustRetiredIdMillis = 30000;
// npcWork.hateType the client reads for an engaged, unclaimed mob (kHateTypeEngaged in
// map_runtime_claim.cpp); used when a departing trust's claim has no leader to pass to.
inline constexpr std::uint8_t kClaimHateTypeEngaged = 2U;
// Trusts spawn on a ring around the leader, one slot per eighth of the circle.
inline constexpr double kTrustPlacementRadiusYalms = 2.0;
inline constexpr double kTrustPlacementSlotCount   = 8.0;

// Equipment slots a catalog equip point can name, in the order a loose item is placed:
// main hand, off hand, ammunition, then armor and accessories.
inline constexpr std::array<std::uint16_t, 19> kTrustGearSlots = {
    0, 1, 4, 5, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22
};
// Server item ids of a trust's gear sit in a reserved high band so they never meet a database id.
inline constexpr std::uint64_t kTrustItemIdBand = std::uint64_t{ 1 } << 62;

[[nodiscard]] bool IsValidTrustLoadout(const TrustLoadout& loadout) noexcept
{
    return loadout.classId >= 1U && loadout.level >= 1U &&
           loadout.level <= kTrustMaxLevel && loadout.gearItemIds.size() <= kTrustMaxGearItems;
}

template <typename Message>
void QueueLeaderBackendSend(MapRuntime& runtime, const MapSession& leader, Message message)
{
    MapRuntimeResult queued;
    queued.scope = leader.ipcScope;
    AppendMapBackendSend(queued, leader.ipcScope, std::move(message));
    runtime.QueuePendingBackendSends(leader.sessionId, queued);
}

template <typename RetiredMap>
void PruneExpiredRetiredIds(RetiredMap& retired, const std::uint64_t nowMillis)
{
    for (auto it = retired.begin(); it != retired.end();)
    {
        std::erase_if(it->second, [nowMillis](const auto& entry)
                      {
                          return nowMillis >= entry.expiresAtMillis;
                      });
        it = it->second.empty() ? retired.erase(it) : std::next(it);
    }
}

[[nodiscard]] bool SameArea(const CharacterCore& first, const CharacterCore& second)
{
    return first.currentZoneId == second.currentZoneId &&
           first.currentPrivateArea == second.currentPrivateArea &&
           first.currentPrivateAreaType == second.currentPrivateAreaType &&
           first.currentContentInstanceId == second.currentContentInstanceId;
}

} // namespace

std::optional<std::uint32_t> MapRuntime::FindTrustTemplate(
    const std::string_view accountName,
    const std::string_view characterName)
{
    if (accountName.empty() || characterName.empty())
    {
        return std::nullopt;
    }
    return FindCharacterIdByAccountAndName(accountName, characterName);
}

std::optional<std::uint32_t> MapRuntime::SpawnTrust(
    const std::uint32_t leaderSessionId,
    const std::uint32_t templateCharacterId,
    const std::uint64_t nowMillis,
    const TrustLoadout* loadout)
{
    trustClockMillis_ = std::max(trustClockMillis_, nowMillis);
    PruneExpiredRetiredIds(retiredTrustIds_, nowMillis);

    const MapSession* leader = sessions_.GetSession(leaderSessionId);
    if (leader == nullptr || leader->isClientless || !IsReadyPlayerVisibilitySession(*leader))
    {
        ShowWarningFmt("trust: spawn refused, leader not ready leaderSessionId={}", leaderSessionId);
        return std::nullopt;
    }
    if (SessionInNoTrustContent(*leader))
    {
        ShowWarningFmt("trust: spawn refused, leader is in no-trust content leaderSessionId={}", leaderSessionId);
        return std::nullopt;
    }

    const auto  found     = trustsByLeader_.find(leaderSessionId);
    const auto& trustIds  = found == trustsByLeader_.end() ? std::vector<std::uint32_t>{} : found->second;
    const auto* party     = leader->currentParty ? &*leader->currentParty : nullptr;
    const bool  ownsParty = party == nullptr || (!party->isLocalContentBoundary &&
                                                 (party->memberActorIds.size() <= 1 || party->ownerActorId == leaderSessionId));
    // A trust World has not yet added still takes a party slot.
    std::size_t unconfirmed = 0;
    for (const std::uint32_t trustId : trustIds)
    {
        if (party == nullptr || std::find(party->memberActorIds.begin(), party->memberActorIds.end(), trustId) == party->memberActorIds.end())
        {
            ++unconfirmed;
        }
    }
    const std::size_t partySize = (party != nullptr ? std::max<std::size_t>(party->memberActorIds.size(), 1U) : 1U) + unconfirmed;
    if (!ownsParty || trustIds.size() >= kTrustSlotsPerLeader || partySize + 1U > kPartySizeLimit)
    {
        ShowWarningFmt(
            "trust: spawn refused leaderSessionId={} ownsParty={} trusts={} partySize={}",
            leaderSessionId,
            ownsParty,
            trustIds.size(),
            partySize);
        return std::nullopt;
    }

    const std::vector<std::uint32_t>   retiredIds = RetiredTrustIdsOf(leaderSessionId);
    const std::optional<std::uint32_t> trustId    = sessions_.AllocateClientlessSessionId(leaderSessionId, retiredIds);
    if (!trustId.has_value())
    {
        ShowWarningFmt("trust: spawn refused, no free synthetic id for leaderSessionId={} (leader id above {}, id block full or removals unconfirmed)",
                       leaderSessionId,
                       kTrustLeaderSessionIdMax);
        return std::nullopt;
    }

    CharacterLoadResult loaded = LoadCharacterCoreReadOnly(templateCharacterId);
    if (!loaded.Succeeded() || !loaded.character.has_value())
    {
        ShowWarningFmt("trust: template did not load templateCharacterId={}", templateCharacterId);
        return std::nullopt;
    }

    MapSession* trust = sessions_.AddClientlessSession(*trustId, std::move(*loaded.character), leaderSessionId);
    if (trust == nullptr)
    {
        return std::nullopt;
    }
    trust->clientlessSpawnedAtMillis = nowMillis;
    trustsByLeader_[leaderSessionId].push_back(*trustId);

    // The loadout lands before the visibility refresh below, which is when viewers first read
    // the trust's class, level and appearance.
    if (!PlaceTrust(*trust, *leader) || (loadout != nullptr && !ApplyTrustLoadout(*trust, *loadout, true)) ||
        !RecalculatePlayerStats(*trust))
    {
        ShowWarningFmt("trust: spawn failed leaderSessionId={} templateCharacterId={}", leaderSessionId, templateCharacterId);
        RemoveTrustSession(*trustId);
        return std::nullopt;
    }
    CharacterParameters& parameters = trust->character->parameters;
    parameters.hp                   = parameters.hpMax;
    parameters.mp                   = parameters.mpMax;
    CopyPlayerParametersToBattleEntity(parameters, *trust);

    QueueLeaderBackendSend(*this, *leader, bahamut::ipc::TrustAdd{ leaderSessionId, *trustId, trust->character->name });
    RefreshTrustVisibility(*trust);
    return *trustId;
}

bool MapRuntime::ApplyTrustLoadout(MapSession& trust, const TrustLoadout& loadout, const bool refill)
{
    if (!trust.character.has_value() || !IsValidTrustLoadout(loadout))
    {
        ShowWarningFmt("trust: loadout refused trustSessionId={} (not a trust or out of range)", trust.sessionId);
        return false;
    }
    if (luaRuntime_ == nullptr && !loadout.gearItemIds.empty())
    {
        ShowWarningFmt("trust: loadout refused trustSessionId={}, no item catalog", trust.sessionId);
        return false;
    }
    const ClassId classId = ClassIdFromValue(loadout.classId);
    const ClassId jobId   = loadout.jobId == 0U ? kNoClassId : ClassIdFromValue(loadout.jobId);
    if (jobId != kNoClassId && !CharacterJobMatchesClass(classId, jobId))
    {
        ShowWarningFmt(
            "trust: loadout refused trustSessionId={}, job {} does not belong to class {}",
            trust.sessionId,
            loadout.jobId,
            loadout.classId);
        return false;
    }

    CharacterCore next = *trust.character;
    next.classLevels   = {};
    if (!next.classLevels.SetLevelForClassId(classId, loadout.level))
    {
        ShowWarningFmt("trust: loadout refused trustSessionId={}, class {} has no level", trust.sessionId, loadout.classId);
        return false;
    }
    next.parameters.mainSkill      = classId;
    next.parameters.mainSkillLevel = loadout.level;
    next.currentJob                = jobId;
    next.attributeAllocation       = {};

    // The template's own inventory and worn set belong to another class.
    next.activeEquipment         = {};
    next.activeEquipment.classId = classId;
    CharacterItemPackage* normal = FindCharacterItemPackage(next, kCharacterItemPackageNormal);
    if (normal == nullptr)
    {
        next.itemPackages.push_back(CharacterItemPackage{ kCharacterItemPackageNormal, {}, {} });
        normal = &next.itemPackages.back();
    }
    normal->items.clear();

    std::uint64_t occupied = 0U;
    for (std::size_t index = 0; index < loadout.gearItemIds.size(); ++index)
    {
        const std::uint32_t                  itemId  = loadout.gearItemIds[index];
        const std::optional<MapLuaItemEntry> catalog = luaRuntime_->FindItemData(itemId);
        if (!catalog.has_value() || !IsItemCompatibleWithClassJob(next, classId, jobId, *catalog))
        {
            ShowWarningFmt("trust: gear item {} skipped, unknown or not wearable by class {} trustSessionId={}", itemId, loadout.classId, trust.sessionId);
            continue;
        }
        const std::uint64_t          covered = CoveredEquipmentSlotMask(*catalog);
        std::optional<std::uint16_t> slot;
        for (const std::uint16_t candidate : kTrustGearSlots)
        {
            const std::uint64_t mask = covered | (std::uint64_t{ 1 } << candidate);
            if ((occupied & mask) == 0U && IsItemCompatibleWithEquipmentSlot(candidate, *catalog))
            {
                slot = candidate;
                break;
            }
        }
        if (!slot.has_value())
        {
            ShowWarningFmt("trust: gear item {} skipped, no free slot trustSessionId={}", itemId, trust.sessionId);
            continue;
        }
        occupied |= covered | (std::uint64_t{ 1 } << *slot);

        CharacterInventoryItem row;
        row.serverItemId = kTrustItemIdBand | (static_cast<std::uint64_t>(trust.sessionId) << 8) | (index + 1U);
        row.itemId       = itemId;
        row.quantity     = 1U;
        row.quality      = 1U;
        row.modifiers.emplace();
        row.modifiers->durability = catalog->durability;
        normal->items.push_back(row);
        runtime_detail::SetEquipmentEntry(next.activeEquipment, classId, *slot, row.serverItemId, itemId, normal->items.size() - 1U);
    }
    if (luaRuntime_ != nullptr)
    {
        static_cast<void>(runtime_detail::RemoveShieldBlockedByMainHand(next.activeEquipment, *luaRuntime_));
    }

    // Job actions pass only from this list; class actions come from the level index.
    next.acquiredCommands.clear();
    const auto learn = [&next](const std::uint32_t commandId)
    {
        if (std::ranges::find(next.acquiredCommands, commandId) == next.acquiredCommands.end())
        {
            next.acquiredCommands.push_back(commandId);
        }
    };
    for (const ClassId source : { classId, jobId })
    {
        if (source == kNoClassId)
        {
            continue;
        }
        for (const std::uint32_t commandId : commandAcquisition_.levelIndex.CommandsUnlockedThrough(source, loadout.level))
        {
            if (commandAcquisition_.IsRegistered(commandId) &&
                commandAcquisition_.availabilityIndex.IsAvailable(source, loadout.level, commandId))
            {
                learn(commandId);
            }
        }
    }
    if (jobId != kNoClassId)
    {
        for (const JobAction& action : JobActions())
        {
            const auto requirement = commandAcquisition_.availabilityIndex.RequirementFor(action.commandId);
            if (action.jobId == jobId && (!requirement.has_value() || requirement->level <= loadout.level))
            {
                learn(action.commandId);
            }
        }
    }

    next.hotbar         = {};
    next.hotbar.classId = classId;
    std::vector<CharacterHotbarChange> discarded;
    if (!runtime_detail::PrepareClassHotbar(next, classId, jobId, commandAcquisition_, next.hotbar, discarded))
    {
        ShowWarningFmt("trust: loadout refused trustSessionId={}, hotbar did not build", trust.sessionId);
        return false;
    }
    for (CharacterHotbarEntry& entry : next.hotbar.entries)
    {
        entry.recastTime = 0U;
    }

    if (!RecalculateCharacterStats(next))
    {
        ShowWarningFmt("trust: loadout refused trustSessionId={}, stats did not recalculate", trust.sessionId);
        return false;
    }
    if (luaRuntime_ != nullptr)
    {
        std::optional<CharacterAppearance> appearance =
            runtime_detail::BuildEquipmentAppearance(next.appearance, classId, next.activeEquipment, *luaRuntime_);
        if (!appearance.has_value())
        {
            ShowWarningFmt("trust: loadout refused trustSessionId={}, appearance did not build", trust.sessionId);
            return false;
        }
        next.appearance = std::move(*appearance);
    }
    if (refill)
    {
        next.parameters.hp = next.parameters.hpMax;
        next.parameters.mp = next.parameters.mpMax;
    }

    *trust.character = std::move(next);
    CopyPlayerParametersToBattleEntity(trust.character->parameters, trust);
    RefreshLuaPlayersInWorld();
    return true;
}

void MapRuntime::BroadcastTrustAppearance(const MapSession& trust)
{
    if (!trust.character.has_value())
    {
        return;
    }
    const CharacterCore&               character = *trust.character;
    std::optional<protocol::SubPacket> packet    = protocol::map::BuildSetActorAppearancePacket(
        character.id, character.appearance.modelId, character.appearance.appearanceIds);
    if (!packet.has_value())
    {
        return;
    }
    // Unlike the player equip path, only viewers that already hold the actor get the packet.
    for (const std::uint32_t peerSessionId : CollectPlayerVisibilityPeers(trust))
    {
        const MapSession* peer = sessions_.GetSession(peerSessionId);
        if (peer == nullptr ||
            std::find(peer->knownPlayerActorIds.begin(), peer->knownPlayerActorIds.end(), character.id) ==
                peer->knownPlayerActorIds.end())
        {
            continue;
        }
        AppendPendingSessionSends(peerSessionId, { *packet });
    }
}

bool MapRuntime::SetTrustLoadout(
    const std::uint32_t trustSessionId,
    const TrustLoadout& loadout,
    const std::uint64_t nowMillis)
{
    MapSession* trust = sessions_.GetSession(trustSessionId);
    if (trust == nullptr || !trust->isClientless || !trust->character.has_value())
    {
        return false;
    }
    trustClockMillis_ = std::max(trustClockMillis_, nowMillis);

    const ClassId classId      = ClassIdFromValue(loadout.classId);
    const ClassId jobId        = loadout.jobId == 0U ? kNoClassId : ClassIdFromValue(loadout.jobId);
    const bool    classChanged = trust->character->parameters.mainSkill != classId;
    const bool    changed      = classChanged || trust->character->currentJob != jobId;
    // A level change that only makes the job appear or vanish keeps the HP/MP fractions.
    const bool refill = classChanged || (changed && trust->character->parameters.mainSkillLevel == loadout.level);
    if (!ApplyTrustLoadout(*trust, loadout, refill && !trust->IsKO()))
    {
        return false;
    }
    trust->activeBattleCommand.ClearPendingPlayerCommand();
    trust->battleCommandReadyAt.clear();

    std::vector<protocol::SubPacket> ownerSends;
    if (changed)
    {
        RemoveClassChangeStatuses(*trust, ownerSends);
    }
    BroadcastClassJobToPeers(*trust);
    BroadcastTrustAppearance(*trust);
    std::vector<protocol::SubPacket> bars;
    if (AppendActorStateAtQuicklyForAll(bars, trustSessionId))
    {
        MirrorPeerVisibleSends(trustSessionId, bars);
    }
    return true;
}

bool MapRuntime::DespawnTrust(const std::uint32_t trustSessionId, const std::uint64_t nowMillis)
{
    const MapSession* trust = sessions_.GetSession(trustSessionId);
    if (trust == nullptr || !trust->isClientless)
    {
        return false;
    }
    const std::uint32_t leaderSessionId = trust->clientlessLeaderSessionId;
    trustClockMillis_                   = std::max(trustClockMillis_, nowMillis);
    RemoveTrustSession(trustSessionId);
    if (MapSession* leader = sessions_.GetSession(leaderSessionId))
    {
        QueueLeaderBackendSend(*this, *leader, bahamut::ipc::TrustRemove{ leaderSessionId, trustSessionId });
        ReconcilePartyBonus(*leader, true);
    }
    return true;
}

std::size_t MapRuntime::DismissTrustsForContent(const MapSession& leader, MapRuntimeResult& result)
{
    const std::vector<std::uint32_t> trustIds = TrustsOf(leader.sessionId);
    for (const std::uint32_t trustId : trustIds)
    {
        static_cast<void>(DespawnTrust(trustId, SeamlessPeerRetentionNowMillis()));
    }
    if (!trustIds.empty() && leader.character.has_value())
    {
        if (std::optional<protocol::SubPacket> notice = protocol::map::BuildSendMessagePacket(
                leader.character->id,
                protocol::map::kMessageTypeSystemError,
                "",
                "Trusts cannot accompany you here and have been dismissed."))
        {
            result.clientSends.push_back(std::move(*notice));
        }
    }
    return trustIds.size();
}

std::vector<std::uint32_t> MapRuntime::RetiredTrustIdsOf(const std::uint32_t leaderSessionId) const
{
    std::vector<std::uint32_t> ids;
    if (const auto found = retiredTrustIds_.find(leaderSessionId); found != retiredTrustIds_.end())
    {
        for (const RetiredTrustId& entry : found->second)
        {
            ids.push_back(entry.trustId);
        }
    }
    return ids;
}

std::vector<std::uint32_t> MapRuntime::TrustsOf(const std::uint32_t leaderSessionId) const
{
    const auto found = trustsByLeader_.find(leaderSessionId);
    return found == trustsByLeader_.end() ? std::vector<std::uint32_t>{} : found->second;
}

bool MapRuntime::MoveTrust(
    const std::uint32_t      trustSessionId,
    const CharacterPosition& position,
    const float              rotation,
    const std::uint16_t      moveState)
{
    MapSession* trust = sessions_.GetSession(trustSessionId);
    if (trust == nullptr || !trust->isClientless || !trust->character.has_value() || !players_.Contains(trustSessionId))
    {
        return false;
    }

    trust->character->position          = position;
    trust->character->position.rotation = rotation;
    trust->moveState                    = moveState;
    if (!players_.UpdatePlayerPosition(*trust).Succeeded())
    {
        return false;
    }
    Movement().BroadcastPlayerMove(*trust);
    RefreshTrustVisibility(*trust);
    return true;
}

void MapRuntime::PollClassLevelChanges()
{
    if (luaRuntime_ == nullptr)
    {
        return;
    }
    for (const std::uint32_t sessionId : sessions_.SessionIds())
    {
        MapSession* session = sessions_.GetSession(sessionId);
        if (session == nullptr || session->isClientless || !session->character.has_value() ||
            !IsReadyPlayerVisibilitySession(*session))
        {
            continue;
        }
        const CharacterCore&               character = *session->character;
        const std::array<std::uint16_t, 3> seen      = {
            ClassIdValue<std::uint16_t>(character.parameters.mainSkill),
            character.parameters.mainSkillLevel,
            ClassIdValue<std::uint16_t>(character.currentJob),
        };
        const bool changed          = session->observedClassLevel.has_value() && *session->observedClassLevel != seen;
        session->observedClassLevel = seen;
        if (!changed)
        {
            continue;
        }

        MapRuntimeResult result;
        result.scope = CaptureMapSessionScope(sessions_, sessionId);
        if (!ApplyLuaHook(result, MapLuaHookKind::OnClassLevelChanged, sessionId, session->zoneId))
        {
            ShowWarningFmt("lua: onClassLevelChanged failed session={} msg=\"{}\"", sessionId, result.luaRuntimeStatus.message);
            continue;
        }
        if (!result.clientSends.empty())
        {
            MirrorPeerVisibleSends(sessionId, result.clientSends);
            AppendPendingSessionSends(sessionId, std::move(result.clientSends), result.scope);
        }
        QueuePendingBackendSends(sessionId, result);
        QueueZoneInSendsForSession(result, sessionId);
    }
}

void MapRuntime::TickTrusts(const std::uint64_t nowMillis)
{
    PollClassLevelChanges();
    trustClockMillis_ = std::max(trustClockMillis_, nowMillis);
    PruneExpiredRetiredIds(retiredTrustIds_, nowMillis);
    std::erase_if(retiredTrustIds_, [this](const auto& entry)
                  {
                      return sessions_.GetSession(entry.first) == nullptr;
                  });

    std::vector<std::uint32_t> leaderIds;
    leaderIds.reserve(trustsByLeader_.size());
    for (const auto& entry : trustsByLeader_)
    {
        leaderIds.push_back(entry.first);
    }

    for (const std::uint32_t leaderId : leaderIds)
    {
        const MapSession* leader = sessions_.GetSession(leaderId);
        if (leader == nullptr || !leader->character.has_value())
        {
            for (const std::uint32_t trustId : TrustsOf(leaderId))
            {
                RemoveTrustSession(trustId);
            }
            trustsByLeader_.erase(leaderId);
            retiredTrustIds_.erase(leaderId);
            continue;
        }

        bool carried = false;
        for (const std::uint32_t trustId : TrustsOf(leaderId))
        {
            MapSession* trust = sessions_.GetSession(trustId);
            if (trust == nullptr || !trust->character.has_value())
            {
                RemoveTrustSession(trustId);
                continue;
            }
            if (!trust->currentParty.has_value() &&
                nowMillis > trust->clientlessSpawnedAtMillis + kTrustWorldConfirmMillis)
            {
                ShowWarningFmt("trust: World never added the trust, despawning trustSessionId={}", trustId);
                static_cast<void>(DespawnTrust(trustId, nowMillis));
                continue;
            }
            if (!carried && !SameArea(*trust->character, *leader->character))
            {
                CarryTrusts(*leader);
                carried = true;
            }
            if (MapSession* current = sessions_.GetSession(trustId))
            {
                RefreshTrustVisibility(*current);
            }
        }
    }
}

bool MapRuntime::IsTrustPairVisible(const MapSession& first, const MapSession& second) const
{
    if (first.isClientless == second.isClientless)
    {
        // Two real players always pass; trusts never need to see each other.
        return !first.isClientless;
    }
    const MapSession& trust  = first.isClientless ? first : second;
    const MapSession& viewer = first.isClientless ? second : first;
    if (viewer.zoneInCompleteAtMillis == 0U)
    {
        return false;
    }

    std::size_t order = 0;
    if (const auto found = trustsByLeader_.find(trust.clientlessLeaderSessionId); found != trustsByLeader_.end())
    {
        const auto position = std::find(found->second.begin(), found->second.end(), trust.sessionId);
        order               = static_cast<std::size_t>(std::distance(found->second.begin(), position));
    }
    return SeamlessPeerRetentionNowMillis() >=
           std::max(
               viewer.zoneInCompleteAtMillis + kTrustAppearDelayMillis + order * kTrustAppearStaggerMillis,
               trust.clientlessVisibleNotBeforeMillis);
}

bool MapRuntime::PlaceTrust(MapSession& trust, const MapSession& leader)
{
    if (!trust.character.has_value() || !leader.character.has_value())
    {
        return false;
    }

    const CharacterCore& anchor = *leader.character;
    CharacterCore&       self   = *trust.character;

    const auto&       trustIds = trustsByLeader_[leader.sessionId];
    const auto        slot     = static_cast<double>(std::distance(trustIds.begin(), std::find(trustIds.begin(), trustIds.end(), trust.sessionId)));
    const double      angle    = 2.0 * std::numbers::pi * slot / kTrustPlacementSlotCount;
    CharacterPosition placed   = anchor.position;
    placed.x += kTrustPlacementRadiusYalms * std::cos(angle);
    placed.z += kTrustPlacementRadiusYalms * std::sin(angle);

    self.currentZoneId            = anchor.currentZoneId;
    self.destinationZoneId        = 0;
    self.destinationSpawnType     = 0;
    self.currentPrivateArea       = anchor.currentPrivateArea;
    self.currentPrivateAreaType   = anchor.currentPrivateAreaType;
    self.currentContentInstanceId = anchor.currentContentInstanceId;
    self.position                 = placed;
    trust.currentContentGroupId   = leader.currentContentGroupId;
    trust.knownPlayerActorIds.clear();
    trust.streamedActorIds.clear();
    trust.clientlessRosterAnnouncedTo.clear();

    // Each trust of the leader appears one stagger after the one before it, however long ago the
    // viewers zoned in.
    trust.clientlessVisibleNotBeforeMillis = SeamlessPeerRetentionNowMillis();
    if (const auto position = std::find(trustIds.begin(), trustIds.end(), trust.sessionId);
        position != trustIds.begin() && position != trustIds.end())
    {
        if (const MapSession* previous = sessions_.GetSession(*std::prev(position)))
        {
            trust.clientlessVisibleNotBeforeMillis = std::max(
                trust.clientlessVisibleNotBeforeMillis,
                previous->clientlessVisibleNotBeforeMillis + kTrustAppearStaggerMillis);
        }
    }

    const ZoneInPlan plan = PlanLoginZoneIn(trust, zoneRegistry_);
    if (!plan.Succeeded() || !ApplyZoneInPlan(trust, plan).Succeeded() || !players_.AddOrMovePlayer(trust, plan).Succeeded())
    {
        return false;
    }
    trust.zoneInComplete = true;
    trust.pendingZoneIn.reset();
    return true;
}

void MapRuntime::CarryTrusts(const MapSession& leader)
{
    for (const std::uint32_t trustId : TrustsOf(leader.sessionId))
    {
        MapSession* trust = sessions_.GetSession(trustId);
        if (trust == nullptr)
        {
            continue;
        }
        RemovePlayerFromAllKnowers(trustId);
        if (PlaceTrust(*trust, leader))
        {
            continue;
        }
        ShowWarningFmt("trust: could not follow the leader, despawning trustSessionId={}", trustId);
        RemoveTrustSession(trustId);
        QueueLeaderBackendSend(*this, leader, bahamut::ipc::TrustRemove{ leader.sessionId, trustId });
    }
}

void MapRuntime::RemoveTrustSession(const std::uint32_t trustSessionId, const bool worldRemovalObserved)
{
    const MapSession* trust = sessions_.GetSession(trustSessionId);
    if (trust == nullptr || !trust->isClientless)
    {
        return;
    }
    const std::uint32_t leaderSessionId = trust->clientlessLeaderSessionId;
    // World may still hold the trust, so its id stays out of the allocator until the removal shows.
    if (!worldRemovalObserved && trust->currentParty.has_value())
    {
        retiredTrustIds_[leaderSessionId].push_back(
            { trustSessionId, trust->currentParty->groupId, trustClockMillis_ + kTrustRetiredIdMillis });
    }
    const MapSession* killerLeader = sessions_.GetSession(leaderSessionId);

    RemovePlayerFromAllKnowers(trustSessionId);
    players_.RemovePlayer(trustSessionId);

    for (const std::uint32_t mobId : mobs_.MobIds())
    {
        MobState& mob = mobs_.GetOrCreate(mobId);
        mob.enmity.RemoveEntity(trustSessionId);
        mob.enmityIndicators.erase(trustSessionId);
        // A later death packet or DoT credit must not name the removed trust or its reused id.
        if (mob.pendingDeathKillerId == trustSessionId)
        {
            mob.pendingDeathKillerId = killerLeader != nullptr ? leaderSessionId : 0U;
        }
        if (mob.lastNormalAttacker.has_value() && mob.lastNormalAttacker->kind == TargetKind::Player &&
            mob.lastNormalAttacker->actorId == trustSessionId)
        {
            mob.lastNormalAttacker.reset();
            mob.lastNormalAttackerWorldGeneration = 0U;
        }
        if (mob.claim.has_value() && mob.claim->holderActorId == trustSessionId)
        {
            // The id is reused by the leader's next trust, so it must not stay the holder.
            const MapSession* leader = sessions_.GetSession(leaderSessionId);
            const auto        listed = [](const std::vector<std::uint32_t>& ids, const std::uint32_t actorId)
            {
                return std::find(ids.begin(), ids.end(), actorId) != ids.end();
            };
            const bool leaderTakesClaim =
                leader != nullptr && leader->character.has_value() && leader->zoneId == mob.zoneId &&
                (listed(mob.claim->memberActorIds, leader->character->id) ||
                 (leader->currentParty.has_value() && listed(leader->currentParty->memberActorIds, trustSessionId)));
            if (leaderTakesClaim)
            {
                mob.claim->holderActorId = leader->character->id;
            }
            else
            {
                std::vector<protocol::SubPacket> releaseSends;
                ReleaseMobClaim(mob, kClaimHateTypeEngaged, releaseSends);
                for (protocol::SubPacket& packet : releaseSends)
                {
                    const std::uint32_t viewerId = packet.header.targetId;
                    AppendPendingSessionSends(viewerId, { std::move(packet) });
                }
            }
        }
        if (mob.claim.has_value())
        {
            std::erase(mob.claim->memberActorIds, trustSessionId);
        }
    }
    for (auto& entry : partyCrystalEligibility_)
    {
        entry.second.eligibleMembers.erase(trustSessionId);
    }

    pendingSessionSendScopes_.erase(trustSessionId);
    pendingSessionSends_.erase(trustSessionId);
    pendingSessionBackendScopes_.erase(trustSessionId);
    pendingSessionScopedBackendSends_.erase(trustSessionId);
    worldPartySnapshots_.erase(trustSessionId);
    partyBonusRetry_.erase(trustSessionId);
    attributeMedicineExpiries_.erase(trustSessionId);
    pendingParticipantReturns_.erase(trustSessionId);
    trustBrains_.erase(trustSessionId);
    trustWalk_.erase(trustSessionId);
    Movement().dirtyPositionSlots_.erase(trustSessionId);
    Movement().positionPersistenceRegistrationGenerations_.erase(trustSessionId);

    static_cast<void>(sessions_.RemoveClientlessSession(trustSessionId));
    if (const auto found = trustsByLeader_.find(leaderSessionId); found != trustsByLeader_.end())
    {
        std::erase(found->second, trustSessionId);
        if (found->second.empty())
        {
            trustsByLeader_.erase(found);
        }
    }
    RefreshLuaPlayersInWorld();
}

std::vector<bahamut::ipc::TrustRemove> MapRuntime::DespawnTrustsOfEndingLeader(const std::uint32_t leaderSessionId)
{
    std::vector<bahamut::ipc::TrustRemove> removals;
    for (const std::uint32_t trustId : TrustsOf(leaderSessionId))
    {
        RemoveTrustSession(trustId);
        removals.push_back({ leaderSessionId, trustId });
    }
    retiredTrustIds_.erase(leaderSessionId);
    return removals;
}

std::vector<std::uint32_t> MapRuntime::TrustsInParty() const
{
    std::vector<std::uint32_t> trustIds;
    for (const auto& entry : trustsByLeader_)
    {
        for (const std::uint32_t trustId : entry.second)
        {
            const MapSession* trust = sessions_.GetSession(trustId);
            if (trust != nullptr && trust->currentParty.has_value())
            {
                trustIds.push_back(trustId);
            }
        }
    }
    return trustIds;
}

void MapRuntime::DespawnDetachedTrusts(const std::vector<std::uint32_t>& trustsInParty)
{
    for (const std::uint32_t trustId : trustsInParty)
    {
        const MapSession* trust = sessions_.GetSession(trustId);
        if (trust == nullptr)
        {
            continue;
        }
        // The owner's confirmed World snapshot is the truth: the trust's own party snapshot goes
        // stale on a disband, and a quest may leave the owner's currentParty as a local content
        // boundary that outlives World's group.
        const auto snapshot = worldPartySnapshots_.find(trust->clientlessLeaderSessionId);
        const bool listed =
            snapshot != worldPartySnapshots_.end() &&
            std::find(snapshot->second.party.memberActorIds.begin(), snapshot->second.party.memberActorIds.end(), trustId) !=
                snapshot->second.party.memberActorIds.end();
        // World already dropped the trust, so no TrustRemove is owed and its id is free.
        if (!listed)
        {
            RemoveTrustSession(trustId, true);
        }
    }
}

void MapRuntime::ReleaseRetiredTrustIds(const bahamut::ipc::PartySync& applied)
{
    for (auto it = retiredTrustIds_.begin(); it != retiredTrustIds_.end();)
    {
        const std::uint32_t leaderId = it->first;
        const auto          snapshot = worldPartySnapshots_.find(leaderId);
        const bool          leaderInSync =
            std::find(applied.memberActorIds.begin(), applied.memberActorIds.end(), leaderId) != applied.memberActorIds.end();
        std::erase_if(
            it->second,
            [&](const RetiredTrustId& entry)
            {
                if (!leaderInSync && applied.partyGroupId != entry.groupId)
                {
                    return false;
                }
                return snapshot == worldPartySnapshots_.end() ||
                       std::find(snapshot->second.party.memberActorIds.begin(), snapshot->second.party.memberActorIds.end(), entry.trustId) ==
                           snapshot->second.party.memberActorIds.end();
            });
        it = it->second.empty() ? retiredTrustIds_.erase(it) : std::next(it);
    }
}

namespace
{

[[nodiscard]] TrustLoadout LoadoutFromAction(const MapLuaRuntimeAction& action)
{
    TrustLoadout loadout;
    loadout.classId     = action.trustClassId;
    loadout.jobId       = action.trustJobId;
    loadout.level       = action.trustLevel;
    loadout.gearItemIds = action.trustGearItemIds;
    return loadout;
}

} // namespace

bool MapRuntime::ApplyLuaPlayerSpawnTrust(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    const MapSession*  leader  = sessions_.GetSession(status.sessionId);
    const TrustLoadout loadout = LoadoutFromAction(action);
    if (leader == nullptr || leader->isClientless || leader->ActorId() != action.actorId || !IsValidTrustLoadout(loadout))
    {
        ShowWarningFmt("trust: lua spawn refused leaderSessionId={}", status.sessionId);
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerSpawnTrust");
        return false;
    }
    const std::optional<std::uint32_t> templateId = FindTrustTemplate(action.trustTemplateAccount, action.trustTemplateName);
    if (!templateId.has_value())
    {
        ShowWarningFmt(
            "trust: lua spawn refused, no template account={} name={}",
            action.trustTemplateAccount,
            action.trustTemplateName);
        return true;
    }
    // A refusal here reflects runtime state the script could not see (party filled, trusts disabled), so it
    // must not fail the hook that asked, such as the zone-in completion of the leader.
    if (!SpawnTrust(leader->sessionId, *templateId, SeamlessPeerRetentionNowMillis(), &loadout).has_value())
    {
        ShowWarningFmt("trust: lua spawn refused by runtime leaderSessionId={}", leader->sessionId);
    }
    return true;
}

bool MapRuntime::ApplyLuaPlayerDespawnTrust(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    static_cast<void>(result);
    const MapSession* trust = sessions_.GetSession(action.trustActorId);
    if (trust == nullptr || !trust->isClientless || trust->clientlessLeaderSessionId != status.sessionId ||
        !DespawnTrust(action.trustActorId, SeamlessPeerRetentionNowMillis()))
    {
        // The trust may already be gone, for example dropped by a party sync earlier in the same tick.
        ShowWarningFmt("trust: lua despawn refused leaderSessionId={} trustActorId={}", status.sessionId, action.trustActorId);
    }
    return true;
}

bool MapRuntime::OrderTrust(
    const std::uint32_t  trustSessionId,
    const TrustOrderKind kind,
    const std::uint32_t  targetActorId,
    const float          radius)
{
    const MapSession* trust = sessions_.GetSession(trustSessionId);
    if (trust == nullptr || !trust->isClientless || !trust->character.has_value() || (kind == TrustOrderKind::Attack && targetActorId == 0U) ||
        !(radius >= 0.0F))
    {
        return false;
    }
    // The brain latches the stay and guard points at its next think.
    trust::Memory& memory = trustBrains_[trustSessionId];
    switch (kind)
    {
        case TrustOrderKind::Release:
            memory.order = trust::Order{};
            memory.guard = trust::Guard{};
            break;
        case TrustOrderKind::Attack:
            memory.order = trust::Order{ trust::OrderKind::Attack, targetActorId, false, {} };
            break;
        case TrustOrderKind::Heel:
            memory.order = trust::Order{ trust::OrderKind::Heel, 0U, false, {} };
            break;
        case TrustOrderKind::Stay:
            memory.order = trust::Order{ trust::OrderKind::Stay, 0U, false, {} };
            break;
        case TrustOrderKind::Guard:
            // A standing order would suspend the post, so a guard request replaces it.
            memory.order        = trust::Order{};
            memory.guard        = trust::Guard{};
            memory.guard.active = true;
            memory.guard.radius = radius > 0.0F ? static_cast<double>(radius) : trust::kGuardRadiusDefault;
            break;
    }
    // Think at once so the order does not wait out the 500 ms cadence.
    memory.nextThinkMillis = 0U;
    return true;
}

bool MapRuntime::ApplyLuaPlayerOrderTrust(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    static_cast<void>(result);
    const MapSession* trust = sessions_.GetSession(action.trustActorId);
    if (trust == nullptr || !trust->isClientless || trust->clientlessLeaderSessionId != status.sessionId ||
        !OrderTrust(action.trustActorId, action.trustOrderKind, action.trustOrderTargetActorId, action.trustOrderRadius))
    {
        ShowWarningFmt("trust: lua order refused leaderSessionId={} trustActorId={}", status.sessionId, action.trustActorId);
    }
    return true;
}

bool MapRuntime::ApplyLuaPlayerSetTrustLoadout(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    static_cast<void>(result);
    const MapSession* trust = sessions_.GetSession(action.trustActorId);
    if (trust == nullptr || !trust->isClientless || trust->clientlessLeaderSessionId != status.sessionId ||
        !SetTrustLoadout(action.trustActorId, LoadoutFromAction(action), SeamlessPeerRetentionNowMillis()))
    {
        ShowWarningFmt("trust: lua loadout refused leaderSessionId={} trustActorId={}", status.sessionId, action.trustActorId);
    }
    return true;
}

void MapRuntime::RefreshTrustVisibility(MapSession& trust)
{
    static_cast<void>(SyncPlayerVisibility(trust));

    if (!trust.character.has_value())
    {
        return;
    }
    const auto knows = [&trust](const MapSession& viewer)
    {
        return std::find(viewer.knownPlayerActorIds.begin(), viewer.knownPlayerActorIds.end(), trust.character->id) !=
               viewer.knownPlayerActorIds.end();
    };

    // A viewer that no longer knows the trust, or is gone, forgets its mark so the roster is re-sent
    // when the trust appears again.
    std::erase_if(
        trust.clientlessRosterAnnouncedTo,
        [this, &knows](const std::uint32_t viewerId)
        {
            const MapSession* viewer = sessions_.GetSession(viewerId);
            return viewer == nullptr || !knows(*viewer);
        });

    // The roster rows bind to the trust's actor only once the viewer's client holds it, and the
    // viewer's party must already list the trust.
    for (const std::uint32_t viewerId : sessions_.SessionIds())
    {
        const MapSession* viewer = sessions_.GetSession(viewerId);
        if (viewer == nullptr || viewer->isClientless || !viewer->currentParty.has_value() || !knows(*viewer) ||
            std::find(trust.clientlessRosterAnnouncedTo.begin(), trust.clientlessRosterAnnouncedTo.end(), viewerId) !=
                trust.clientlessRosterAnnouncedTo.end())
        {
            continue;
        }
        const auto& members = viewer->currentParty->memberActorIds;
        if (std::find(members.begin(), members.end(), trust.sessionId) == members.end())
        {
            continue;
        }

        EventRuntimeResult roster = Social().SendCurrentParty(viewerId, viewer->zoneId);
        // An empty projection (a remote member the viewer cannot see yet) retries next tick.
        if (!roster.Succeeded() || roster.clientSends.empty())
        {
            continue;
        }
        trust.clientlessRosterAnnouncedTo.push_back(viewerId);
        StampClientPacketTargets(roster.clientSends, viewerId);
        AppendPendingSessionSends(viewerId, std::move(roster.clientSends));
    }
}

} // namespace bahamut::map
