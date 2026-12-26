#include "map_runtime.h"

#include "battle/battle_entity.h"
#include "crafting/recipe_support.h"
#include "inventory/retainer_storage.h"
#include "log/log.h"
#include "map_runtime_internal.h"
#include "map_runtime_movement.h"
#include "map_settings.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/sub_packet.h"
#include "utils/charutils.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{

using runtime_detail::EncodeActorAndThreeNumberLuaParams;
using runtime_detail::EncodeThreeNumberLuaParams;
using runtime_detail::EncodeTwoNumberLuaParams;
using runtime_detail::KillRewardRecipients;
using runtime_detail::LootDestinationPackage;

namespace
{

// A starter removed from the run keeps the owner's in-place scope but no longer shares its drops.
[[nodiscard]] bool InGuildleveLootScope(const MapSession& member, const MapContentAreaState& leve)
{
    return !(leve.guildleveOwnerRemoved && member.sessionId == leve.ownerSessionId) && CharacterInContentScope(member, leve);
}

// A party of one human plus trusts loots as a solo player: trusts take no shared drops.
[[nodiscard]] bool HasMultipleHumanMembers(const MapSessionContainer& sessions, const MapPartyState& party)
{
    return std::count_if(party.memberActorIds.begin(), party.memberActorIds.end(), [&sessions](const std::uint32_t id)
                         {
                             const MapSession* member = sessions.FindSessionByCharacterId(id);
                             return member == nullptr || !member->isClientless;
                         }) > 1;
}

} // namespace

namespace runtime_detail
{

[[nodiscard]] std::optional<std::vector<std::uint8_t>> EncodeThreeNumberLuaParams(
    std::uint32_t first,
    std::uint32_t second,
    std::uint32_t third)
{
    std::array<MapLuaRuntimeActionArgument, 3> arguments{};
    for (auto& argument : arguments)
    {
        argument.type = MapLuaRuntimeActionArgumentType::Number;
    }
    arguments[0].numberValue = static_cast<double>(first);
    arguments[1].numberValue = static_cast<double>(second);
    arguments[2].numberValue = static_cast<double>(third);
    return EncodeLuaRuntimeActionParams(arguments);
}

[[nodiscard]] std::optional<std::vector<std::uint8_t>> EncodeActorAndThreeNumberLuaParams(
    std::uint32_t actorId,
    std::uint32_t first,
    std::uint32_t second,
    std::uint32_t third)
{
    std::array<MapLuaRuntimeActionArgument, 4> arguments{};
    arguments[0].type    = MapLuaRuntimeActionArgumentType::ActorId;
    arguments[0].actorId = actorId;
    for (std::size_t i = 1; i < arguments.size(); ++i)
    {
        arguments[i].type = MapLuaRuntimeActionArgumentType::Number;
    }
    arguments[1].numberValue = static_cast<double>(first);
    arguments[2].numberValue = static_cast<double>(second);
    arguments[3].numberValue = static_cast<double>(third);
    return EncodeLuaRuntimeActionParams(arguments);
}

[[nodiscard]] std::optional<std::vector<std::uint8_t>> EncodeThreeNumberAndActorLuaParams(
    std::uint32_t first,
    std::uint32_t second,
    std::uint32_t third,
    std::uint32_t actorId)
{
    std::array<MapLuaRuntimeActionArgument, 4> arguments{};
    for (std::size_t i = 0; i < 3; ++i)
    {
        arguments[i].type = MapLuaRuntimeActionArgumentType::Number;
    }
    arguments[0].numberValue = static_cast<double>(first);
    arguments[1].numberValue = static_cast<double>(second);
    arguments[2].numberValue = static_cast<double>(third);
    arguments[3].type        = MapLuaRuntimeActionArgumentType::ActorId;
    arguments[3].actorId     = actorId;
    return EncodeLuaRuntimeActionParams(arguments);
}

} // namespace runtime_detail

std::array<std::uint32_t, 4> MapRuntime::NewNormalLootNonce()
{
    std::random_device source;
    // This source is independent of the battle and Lua random controls.
    return { source(), source(), source(), source() };
}

std::string MapRuntime::NormalLootReceiptName(std::uint32_t actor, std::uint64_t generation) const
{
    constexpr char hex[]  = "0123456789abcdef";
    std::string    result = "ol:";
    const auto     append = [&](std::uint64_t value, unsigned digits)
    {
        for (unsigned i = digits; i != 0; --i)
        {
            result.push_back(hex[(value >> ((i - 1U) * 4U)) & 15U]);
        }
    };
    for (auto part : normalLootNonce_)
    {
        append(part, 8U);
    }
    result.push_back(':');
    append(actor, 8U);
    result.push_back(':');
    append(generation, 16U);
    return result;
}

void MapRuntime::SetNormalLootDraw(std::function<double()> draw)
{
    normalLootDraw_ = std::move(draw);
}

std::size_t MapRuntime::PendingNormalLootCount() const noexcept
{
    return normalLoot_.size();
}

void MapRuntime::CapturePartyCrystalEligibility(const MobState& mob, std::uint32_t attacker)
{
    std::erase_if(partyCrystalEligibility_, [this](const auto& entry)
                  {
                      const auto* current = mobs_.Get(entry.first);
                      return !current || current->registrationGeneration != entry.second.mobGeneration;
                  });
    const MapContentAreaState* leve = GuildleveLootArea(mob);
    if (((mob.owningSessionId != 0U || mob.owningContentAreaId != 0U) && !leve) || !mob.loot)
    {
        return;
    }
    const auto [entry, inserted] = partyCrystalEligibility_.try_emplace(mob.actorId);
    if (!inserted)
    {
        return;
    }
    auto& captured         = entry->second;
    captured.mobGeneration = mob.registrationGeneration;
    const auto* session    = sessions_.FindSessionByCharacterId(attacker);
    if (!session || !session->character || mob.noExperience)
    {
        return;
    }
    const auto snapshot = worldPartySnapshots_.find(session->sessionId);
    if (snapshot == worldPartySnapshots_.end())
    {
        return;
    }
    const double expRate     = ActiveMapSettings().expRate < 0.0 ? 1.0 : ActiveMapSettings().expRate;
    const auto   memberLevel = [](const MapSession& member)
    {
        const auto& character = *member.character;
        return std::max<std::uint16_t>(character.classLevels.GetLevelForClassId(character.parameters.mainSkill).value_or(1U), 1U);
    };
    // Crystals follow the EXP roster: KO'd members and those over 10 levels below the highest get none.
    std::vector<MapSession*> recipients = KillRewardRecipients(sessions_, mob, *session);
    std::erase_if(recipients, [](const MapSession* member)
                  {
                      return member->IsKO();
                  });
    // A party member outside the leve run sets no level threshold for it.
    if (leve)
    {
        std::erase_if(recipients, [leve](const MapSession* member)
                      {
                          return !InGuildleveLootScope(*member, *leve);
                      });
    }
    std::uint16_t highestLevel = 1U;
    for (const MapSession* member : recipients)
    {
        highestLevel = std::max(highestLevel, memberLevel(*member));
    }
    for (const MapSession* member : recipients)
    {
        const auto level = memberLevel(*member);
        // Scaled base EXP before any kill award; the level cap does not remove crystals.
        if (!member->isClientless && level + 10U >= highestLevel && static_cast<double>(BaseExperienceBeforeLevelCap(level, mob.level)) * expRate >= 1.0)
        {
            captured.eligibleMembers.insert(member->ActorId());
        }
    }
}

std::shared_ptr<MapRuntime::NormalLootRecord> MapRuntime::CaptureNormalLoot(
    MobState& mob, std::uint32_t attacker, bool crystalEligible, std::uint32_t killer, bool killerCrystalEligible)
{
    if (mob.normalLootOpportunityGeneration == mob.registrationGeneration)
    {
        return {};
    }
    mob.normalLootOpportunityGeneration = mob.registrationGeneration;
    const MapContentAreaState* leve     = GuildleveLootArea(mob);
    // A Behest target's loot stays with its roster, a leve mob's with the run it counts for.
    const auto onRoster = [this, &mob, leve](const std::uint32_t actorId)
    {
        const auto* member = sessions_.FindSessionByCharacterId(actorId);
        if (leve)
        {
            return member && InGuildleveLootScope(*member, *leve);
        }
        return mob.engageContentGroupId == 0U || (member && member->currentContentGroupId == mob.engageContentGroupId);
    };
    // An ally's blow, or a claimant who left the roster, passes the drop to the credited killer.
    if ((leve || mob.engageContentGroupId != 0U) && killer != 0U && !onRoster(attacker))
    {
        attacker        = killer;
        crystalEligible = killerCrystalEligible;
    }
    CapturePartyCrystalEligibility(mob, attacker);
    auto crystalEligibility = partyCrystalEligibility_.extract(mob.actorId);
    // Other content objectives and their existing EXP/quest hooks retain ownership.
    if (!IsMobEnemyToPlayer(mob) || ((mob.owningSessionId != 0U || mob.owningContentAreaId != 0U) && !leve) || !mob.loot)
    {
        return {};
    }
    const auto* session = sessions_.FindSessionByCharacterId(attacker);
    if (!session || !session->character || session->zoneId != mob.zoneId || !onRoster(attacker))
    {
        return {};
    }
    const MapPartyState* party = ConfirmedLootParty(*session);
    if (!party)
    {
        return {};
    }
    const auto& consumed    = *party;
    auto        record      = std::make_shared<NormalLootRecord>();
    record->sessionId       = session->sessionId;
    record->characterId     = session->character->id;
    record->mapGeneration   = session->registrationGeneration;
    record->worldGeneration = session->worldRegistrationGeneration;
    record->brokenParts     = mob.parts.brokenMask;
    if (HasMultipleHumanMembers(sessions_, consumed))
    {
        record->partyGroupId = consumed.groupId;
        if (!crystalEligibility.empty())
        {
            record->crystalCandidates = std::move(crystalEligibility.mapped().eligibleMembers);
        }
        record->partyCandidates = PartyLootCandidates(*session, consumed, mob.position, [&mob, &onRoster](std::uint32_t id)
                                                      {
                                                          return (!mob.claim || MobClaimIncludes(*mob.claim, id)) && onRoster(id);
                                                      });
        crystalEligible         = std::any_of(record->partyCandidates.begin(), record->partyCandidates.end(), [&](const auto id)
                                              {
                                          return record->crystalCandidates.contains(id);
                                              });
    }
    record->transaction->characterId = record->characterId;
    record->transaction->markerName  = NormalLootReceiptName(mob.actorId, mob.registrationGeneration);
    const auto [position, inserted]  = normalLoot_.emplace(record->transaction->markerName, record);
    if (!inserted)
    {
        return {};
    }
    data::mobs::LootDefinition selected;
    for (const auto& drop : mob.loot->drops)
    {
        if (drop.requiredPart != 0U && (record->brokenParts & (1U << (drop.requiredPart - 1U))) == 0U)
        {
            continue;
        }
        if (crafting::IsCrystalIngredient(drop.itemId) && !crystalEligible)
        {
            continue;
        }
        const double draw = normalLootDraw_ ? normalLootDraw_() : std::uniform_real_distribution<double>(0.0, 100.0)(normalLootRandom_);
        if (std::isfinite(draw) && draw >= 0.0 && draw < drop.chancePercent)
        {
            selected.drops.push_back(drop);
        }
    }
    record->loot = std::make_shared<const data::mobs::LootDefinition>(std::move(selected));
    return record;
}

const MapContentAreaState* MapRuntime::GuildleveLootArea(const MobState& mob) const
{
    // Area ids start at 0, so the owning session alone marks a content mob.
    const MapSession*          owner = mob.owningSessionId == 0U ? nullptr : sessions_.GetSession(mob.owningSessionId);
    const MapContentAreaState* area  = owner ? FindContentArea(*owner, mob.owningContentAreaId) : nullptr;
    return area && area->guildleveId != 0 && !area->isFinished ? area : nullptr;
}

bool MapRuntime::IsGuildleveEnemy(const MobState& mob) const
{
    return mob.isHostile && IsMobEnemyToPlayer(mob) && GuildleveLootArea(mob) != nullptr;
}

const MapPartyState* MapRuntime::ConfirmedLootParty(const MapSession& session) const
{
    const auto snapshot = worldPartySnapshots_.find(session.sessionId);
    if (snapshot == worldPartySnapshots_.end() ||
        snapshot->second.mapGeneration != session.registrationGeneration ||
        snapshot->second.worldGeneration != session.worldRegistrationGeneration)
    {
        return nullptr;
    }
    if (!session.currentParty.has_value())
    {
        return nullptr;
    }
    const auto& current  = *session.currentParty;
    const auto& consumed = snapshot->second.party;
    if (current.isLocalContentBoundary || current.groupId != consumed.groupId ||
        current.ownerActorId != consumed.ownerActorId || current.memberActorIds != consumed.memberActorIds ||
        consumed.memberActorIds.empty() ||
        (consumed.memberActorIds.size() == 1U && consumed.ownerActorId != session.ActorId()) ||
        std::find(consumed.memberActorIds.begin(), consumed.memberActorIds.end(), session.ActorId()) == consumed.memberActorIds.end())
    {
        return nullptr;
    }
    return &consumed;
}

std::vector<std::uint32_t> MapRuntime::PartyLootCandidates(
    const MapSession& source, const MapPartyState& party, const CharacterPosition& origin, const std::function<bool(std::uint32_t)>& admits) const
{
    std::vector<std::uint32_t> candidates;
    for (const auto id : party.memberActorIds)
    {
        const auto* member = sessions_.FindSessionByCharacterId(id);
        // A trust never takes a shared drop.
        if (!member || !member->character || member->isClientless || member->zoneId != source.zoneId ||
            member->character->currentPrivateArea != source.character->currentPrivateArea ||
            member->character->currentPrivateAreaType != source.character->currentPrivateAreaType ||
            member->character->currentContentInstanceId != source.character->currentContentInstanceId ||
            (admits && !admits(id)))
        {
            continue;
        }
        const auto& position = member->character->position;
        const auto  dx       = position.x - origin.x;
        const auto  dy       = position.y - origin.y;
        const auto  dz       = position.z - origin.z;
        if (id == source.ActorId() || dx * dx + dy * dy + dz * dz <= kPartyLootAdmissionRange * kPartyLootAdmissionRange)
        {
            candidates.push_back(id);
        }
    }
    return candidates;
}

bool MapRuntime::ApplyLuaReleaseCofferLoot(MapRuntimeResult& result, const MapLuaRuntimeStatus& status, const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (!session || !session->character || !HasCurrentEvent(*session) || action.batchItemIds.empty())
    {
        return FailLuaAction(result, status, "Coffer loot ownership");
    }
    const MapContentAreaState* current = FindCurrentContentArea(*session, session->zoneId);
    MapSession*                owner   = current ? sessions_.GetSession(current->ownerSessionId) : nullptr;
    MapContentAreaState*       area    = owner ? FindContentArea(*owner, current->contentAreaId) : nullptr;

    const MapContentActorState* coffer = nullptr;
    if (area && !area->isFinished)
    {
        const auto found = std::find_if(area->spawnedActors.begin(), area->spawnedActors.end(), [&](const MapContentActorState& actor)
                                        {
                                            return actor.actorId == session->currentEventOwner && !actor.isBattleNpc;
                                        });

        coffer = found != area->spawnedActors.end() ? &*found : nullptr;
    }
    // A coffer that is gone has nothing to release; the rest of its talk still runs.
    if (!coffer)
    {
        ShowWarningFmt("Coffer loot: event owner {} of character {} is no live content coffer", session->currentEventOwner, session->character->id);
        return true;
    }
    if (std::find(area->lootReleasedActorIds.begin(), area->lootReleasedActorIds.end(), coffer->actorId) != area->lootReleasedActorIds.end())
    {
        return true;
    }
    // Solo, the coffer's items go to the opener's loot list.
    const LootListArea             lootArea{ session->zoneId, session->character->currentPrivateArea, session->character->currentPrivateAreaType, session->character->currentContentInstanceId };
    std::vector<const MapSession*> recipients{ session };
    if (session->currentParty)
    {
        for (const auto id : session->currentParty->memberActorIds)
        {
            const auto* member = sessions_.FindSessionByCharacterId(id);
            if (id != session->character->id && member && member->character && !member->isClientless && InLootListArea(*member, lootArea))
            {
                recipients.push_back(member);
            }
        }
    }
    data::mobs::LootDefinition loot;
    for (const auto itemId : action.batchItemIds)
    {
        loot.drops.push_back({ itemId, 1U, 100.0 });
    }
    const auto sharedLoot = std::make_shared<const data::mobs::LootDefinition>(std::move(loot));
    area->lootReleasedActorIds.push_back(coffer->actorId);
    // In a confirmed party each item goes to a random member's loot list, as on a shared kill.
    if (const MapPartyState* party = ConfirmedLootParty(*session); party && HasMultipleHumanMembers(sessions_, *party))
    {
        auto record                      = std::make_shared<NormalLootRecord>();
        record->sessionId                = session->sessionId;
        record->characterId              = session->character->id;
        record->mapGeneration            = session->registrationGeneration;
        record->worldGeneration          = session->worldRegistrationGeneration;
        record->partyGroupId             = party->groupId;
        record->partyCandidates          = PartyLootCandidates(*session, *party, coffer->position, {});
        record->toLootList               = true;
        record->loot                     = sharedLoot;
        record->transaction->characterId = record->characterId;
        record->transaction->markerName  = NormalLootReceiptName(coffer->actorId, area->registrationGeneration);
        if (normalLoot_.emplace(record->transaction->markerName, record).second)
        {
            ShowInfoFmt("Coffer {} releases {} item(s) to the party loot of group {:#x}", coffer->actorId, action.batchItemIds.size(), party->groupId);
            SelectNormalLoot(record);
        }
        return true;
    }
    // Without a confirmed party each drawn item goes to one member's loot list,
    // dealt in turn from the opener, so the coffer gives out each item once.
    std::vector<data::mobs::LootDefinition> shares(std::min(recipients.size(), sharedLoot->drops.size()));
    for (std::size_t index = 0U; index < sharedLoot->drops.size(); ++index)
    {
        shares[index % shares.size()].drops.push_back(sharedLoot->drops[index]);
    }
    for (std::size_t index = 0U; index < shares.size(); ++index)
    {
        const MapSession* recipient      = recipients[index];
        auto              record         = std::make_shared<NormalLootRecord>();
        record->sessionId                = recipient->sessionId;
        record->characterId              = recipient->character->id;
        record->mapGeneration            = recipient->registrationGeneration;
        record->worldGeneration          = recipient->worldRegistrationGeneration;
        record->toLootList               = true;
        record->lootListArea             = lootArea;
        record->lootListCandidates       = { recipient->character->id };
        record->loot                     = std::make_shared<const data::mobs::LootDefinition>(std::move(shares[index]));
        record->transaction->characterId = record->characterId;
        record->transaction->markerName  = NormalLootReceiptName(
            coffer->actorId, (area->registrationGeneration << 32U) | recipient->character->id);
        if (!normalLoot_.emplace(record->transaction->markerName, record).second)
        {
            continue;
        }
        ShowInfoFmt("Coffer {} releases {} item(s) to the loot list of character {}", coffer->actorId, record->loot->drops.size(), record->characterId);
        SelectNormalLoot(record);
    }
    return true;
}

void MapRuntime::SelectNormalLoot(const std::shared_ptr<NormalLootRecord>& record)
{
    if (!record || record->selected)
    {
        return;
    }
    record->selected = true;
    record->won      = !record->loot->drops.empty();
    if (record->partyGroupId != 0U)
    {
        // Shared drops retain their captured rolls but have no recipient yet.
        record->transaction->sharedStatus->status = NormalLootStatus::Terminal;
        normalLoot_.erase(record->transaction->markerName);
        CreatePartyLoot(*record);
        return;
    }
    if (!record->won)
    {
        record->transaction->sharedStatus->status = NormalLootStatus::Terminal;
        normalLoot_.erase(record->transaction->markerName);
        return;
    }
    static_cast<void>(RetryNormalLootRecord(record));
}

void MapRuntime::RefreshNormalLootHold(std::uint32_t characterId)
{
    bool held = false;
    for (const auto& [name, record] : normalLoot_)
    {
        static_cast<void>(name);
        if (record->characterId == characterId && record->won)
        {
            held = true;
        }
    }
    if (auto* session = sessions_.FindSessionByCharacterId(characterId); session && session->character)
    {
        session->normalLootInventoryUnknown = held;
    }
}

bool MapRuntime::RetryNormalLootRecord(const std::shared_ptr<NormalLootRecord>& record)
{
    const OperationScope operation(*this);
    if (record)
    {
        record->capacityRefused = false;
    }
    if (!record || !record->selected || !record->won || outerGenericVars_)
    {
        return false;
    }
    auto&      transaction = *record->transaction;
    const auto status      = transaction.sharedStatus->status;
    if (status == NormalLootStatus::Saving || status == NormalLootStatus::Conflict || status == NormalLootStatus::Terminal)
    {
        return false;
    }
    for (const auto& [name, other] : normalLoot_)
    {
        static_cast<void>(name);
        if (other != record && other->characterId == record->characterId && other->planPending &&
            other->transaction->sharedStatus->status != NormalLootStatus::Terminal)
        {
            return false;
        }
    }
    auto*      session = sessions_.GetSession(record->sessionId);
    const bool current = session && session->character && session->character->id == record->characterId &&
                         session->registrationGeneration == record->mapGeneration && session->worldRegistrationGeneration == record->worldGeneration;
    if (!record->planPending)
    {
        if (!luaRuntime_)
        {
            return false;
        }
        CharacterCore source;
        if (current)
        {
            // The recovered inventory goes out even when the drop is refused later.
            AirshipRepositoryResult recovered = Movement().EnsureAirshipRecovered(record->sessionId);
            AppendPendingSessionSends(record->sessionId, std::move(recovered.clientSends));
            if (!recovered.Succeeded())
            {
                return false;
            }
            // Reload can invoke a callback; rebind both authorities afterwards.
            session = sessions_.GetSession(record->sessionId);
            if (!session || !session->character || session->registrationGeneration != record->mapGeneration ||
                session->worldRegistrationGeneration != record->worldGeneration)
            {
                return false;
            }
            source = *session->character;
        }
        else
        {
            const auto read = ReadAirshipOutcomeFenced(record->characterId, nullptr);
            if (!read.Succeeded() || !read.character)
            {
                return false;
            }
            source = *read.character;
        }
        CharacterCore           copy = source;
        std::vector<ItemChange> changes;
        const auto              holdsItem = [&source](std::uint32_t itemId)
        {
            return std::any_of(source.itemPackages.begin(), source.itemPackages.end(), [&](const auto& pack)
                               {
                                   return std::any_of(pack.items.begin(), pack.items.end(), [&](const auto& item)
                                                      {
                                                          return item.itemId == itemId && item.quantity != 0U;
                                                      });
                               });
        };
        // Unsaved list grants hold their slots too; a listed add past the free ones is Full.
        const auto applyOperation = [&](const InventoryOperation& operation)
        {
            if (operation.packageId != kCharacterItemPackageLoot)
            {
                return ApplyInventoryOperations(copy, record->characterId, std::span(&operation, 1U));
            }
            CharacterCore trial = copy;
            auto          added = ApplyInventoryOperations(trial, record->characterId, std::span(&operation, 1U));
            if (added.Succeeded() && LootListExceedsCapacity(trial, record->characterId, record.get()))
            {
                added       = {};
                added.error = InventoryOperationError::Full;
            }
            else if (added.Succeeded())
            {
                copy = std::move(trial);
            }
            return added;
        };
        // A solo kill that overflows its bag waits in the loot list; shared and fixed grants keep their own refusals.
        const bool soloOverflow = !record->partyAward && !record->refusePartial;
        for (const auto& drop : record->loot->drops)
        {
            const auto catalog = luaRuntime_->FindItemData(drop.itemId);
            if (!catalog)
            {
                return false;
            }
            // Exclusive means untradable in 1.x; stackable items allow more than one copy.
            const bool limitedCopy = catalog->isRare || (catalog->isExclusive && catalog->maxStack <= 1U);
            if (record->partyAward && limitedCopy && holdsItem(drop.itemId))
            {
                continue;
            }
            const bool         partyList = record->announcement == NormalLootRecord::Announcement::PartyList;
            const bool         listed    = record->toLootList || partyList;
            InventoryOperation itemOperation;
            itemOperation.kind      = InventoryOperationKind::AddItem;
            itemOperation.packageId = listed ? kCharacterItemPackageLoot : LootDestinationPackage(drop.itemId);
            itemOperation.itemId    = drop.itemId;
            itemOperation.quantity  = drop.quantity;
            itemOperation.quality   = record->quality;
            itemOperation.maxStack  = catalog->maxStack;
            // Uniqueness is checked when the item leaves the loot list.
            itemOperation.isRare      = catalog->isRare && !listed;
            itemOperation.isExclusive = catalog->isExclusive && !listed;
            // A party drop takes its own list row. A quantity past the stack limit has to split.
            itemOperation.isolateInstance = partyList && (catalog->maxStack == 0U || drop.quantity <= catalog->maxStack);
            if (catalog->durability > 0)
            {
                CharacterItemModifiers modifiers;
                modifiers.durability    = catalog->durability;
                itemOperation.modifiers = modifiers;
            }
            auto plan = applyOperation(itemOperation);
            // Only normal-bag items overflow: the claim command takes loot into the Normal package.
            if (soloOverflow && plan.error == InventoryOperationError::Full && itemOperation.packageId == kCharacterItemPackageNormal &&
                !(limitedCopy && holdsItem(drop.itemId)))
            {
                InventoryOperation overflow = itemOperation;
                overflow.packageId          = kCharacterItemPackageLoot;
                // Uniqueness is checked when the item leaves the loot list.
                overflow.isRare      = false;
                overflow.isExclusive = false;
                plan                 = applyOperation(overflow);
            }
            if (record->refusePartial && plan.error == InventoryOperationError::Full)
            {
                // This flag retains the entire fixed grant on a capacity refusal.
                record->capacityRefused = true;
                return false;
            }
            // A coffer omits an already-held unique item and grants the rest.
            if (record->refusePartial && plan.error == InventoryOperationError::AlreadyHasUnique)
            {
                continue;
            }
            if (!plan.Succeeded() && plan.error != InventoryOperationError::Full && plan.error != InventoryOperationError::AlreadyHasUnique)
            {
                return false;
            }
            changes.insert(changes.end(), plan.stateChanges.begin(), plan.stateChanges.end());
        }
        if (changes.empty())
        {
            // Capacity/exclusivity consumes this fixed outcome, without a new draw.
            record->capacityRefused = true;
            if (record->announcement != NormalLootRecord::Announcement::None)
            {
                ShowInfoFmt("Party loot {} of character {} was lost: no room or already held", record->loot->drops.front().itemId, record->characterId);
            }
            transaction.sharedStatus->status = NormalLootStatus::Terminal;
            normalLoot_.erase(transaction.markerName);
            RefreshNormalLootHold(record->characterId);
            return true;
        }
        if (current && session->synthesisTransaction && !session->synthesisTransaction->transaction.PreservesClaims(copy))
        {
            return false;
        }
        FreezeNormalLootPlan(transaction, std::move(source), std::move(changes), copy.nextGeneratedServerItemIdFloor);
        record->planPending = true;
    }
    if (current)
    {
        session->normalLootInventoryUnknown                = true;
        session->character->nextGeneratedServerItemIdFloor = std::max(
            session->character->nextGeneratedServerItemIdFloor, transaction.reservedItemIdFloor);
    }
    NormalLootRepositoryResult saved;
    if (transaction.sharedStatus->status == NormalLootStatus::Unknown || transaction.sharedStatus->status == NormalLootStatus::Saved)
    {
        saved = ReadNormalLootOutcomeFenced(transaction);
    }
    else
    {
        saved = SaveNormalLootInventory(transaction);
    }
    if (saved.resultCode == NormalLootResultCode::NotSaved)
    {
        // A definite rollback reuses the frozen plan on a later tick.
        return false;
    }
    if (!saved.Succeeded())
    {
        return false;
    }
    session = sessions_.GetSession(record->sessionId);
    if (session && session->character && session->character->id == record->characterId &&
        session->registrationGeneration == record->mapGeneration && session->worldRegistrationGeneration == record->worldGeneration)
    {
        std::vector<protocol::SubPacket> sends;
        if (!BuildInventoryResync(session->ActorId(), *saved.character, *session->character, sends))
        {
            return false;
        }
        ApplyAirshipInventory(*session->character, *saved.character, transaction.reservedItemIdFloor);
        // These packets are recipient-only; DamageMob/TickMob output broadcasts.
        AppendPendingSessionSends(session->sessionId, std::move(sends));
        // Only a mob drop has a loot table. Coffer and fixed grants keep their own line.
        const bool soloDrop = record->loot && !record->partyAward && !record->refusePartial;
        for (const auto& change : transaction.changes)
        {
            const auto before = change.expectedQuantity.value_or(0);
            // A party grant is announced once, to its own audience, after it settles.
            if (record->announcement != NormalLootRecord::Announcement::None ||
                (change.kind != ItemChangeKind::AddItem && change.kind != ItemChangeKind::UpdateItemQuantity) ||
                change.item.quantity <= before)
            {
                continue;
            }
            if (change.packageId == kCharacterItemPackageLoot)
            {
                // 25033 "Your loot list now contains <item>.": the recipient, then quantity, item and quality.
                constexpr std::uint16_t kLootListContains = 25033;
                if (const auto params = EncodeActorAndThreeNumberLuaParams(session->ActorId(), change.item.quantity - before, change.item.itemId, change.item.quality))
                {
                    auto message = SendGameMessage(session->sessionId, kWorldMasterActorId, kWorldMasterActorId, kLootListContains, protocol::map::kMessageTypeSystem, *params);
                    AppendPendingSessionSends(session->sessionId, std::move(message.clientSends));
                }
            }
            else if (record->lootListAward || (soloDrop && crafting::IsCrystalIngredient(change.item.itemId)))
            {
                // 25047 "You obtain <qty> <item>.": quantity, item and quality.
                constexpr std::uint16_t kObtainLootItem = 25047;
                if (const auto params = EncodeThreeNumberLuaParams(change.item.quantity - before, change.item.itemId, change.item.quality))
                {
                    auto message = SendGameMessage(session->sessionId, kWorldMasterActorId, kWorldMasterActorId, kObtainLootItem, protocol::map::kMessageTypeSystem, *params);
                    AppendPendingSessionSends(session->sessionId, std::move(message.clientSends));
                }
            }
            else if (soloDrop)
            {
                // xivl-captures:derived/payload_samples.json, 0x015A 33927: item, quality, quantity.
                constexpr std::uint16_t kObtainDropItem = 33927;
                if (const auto params = EncodeThreeNumberLuaParams(change.item.itemId, change.item.quality, change.item.quantity - before))
                {
                    auto message = SendGameMessage(session->sessionId, kWorldMasterActorId, kWorldMasterActorId, kObtainDropItem, protocol::map::kMessageTypeSystem, *params);
                    AppendPendingSessionSends(session->sessionId, std::move(message.clientSends));
                }
            }
            else if (const auto params = EncodeTwoNumberLuaParams(change.item.itemId, change.item.quantity - before))
            {
                // OBTAIN_ITEM in scripts/enum/game_message.lua, as open-world coffers send it.
                constexpr std::uint16_t kObtainItem = 25246;
                auto                    message     = SendGameMessage(session->sessionId, kWorldMasterActorId, kWorldMasterActorId, kObtainItem, protocol::map::kMessageTypeSystem, *params);
                AppendPendingSessionSends(session->sessionId, std::move(message.clientSends));
            }
        }
        if (record->toLootList)
        {
            TrackLootListGrant(*record, *session);
        }
    }
    transaction.sharedStatus->status = NormalLootStatus::Terminal;
    normalLoot_.erase(transaction.markerName);
    RefreshNormalLootHold(record->characterId);
    static_cast<void>(CleanupNormalLootReceipt(transaction));
    AnnouncePartyGrant(*record);
    return true;
}

void MapRuntime::RetryNormalLoot()
{
    std::vector<std::shared_ptr<NormalLootRecord>> pending;
    for (const auto& [name, record] : normalLoot_)
    {
        static_cast<void>(name);
        pending.push_back(record);
    }
    // Settle frozen inventory before states before planning later wins.
    std::stable_partition(pending.begin(), pending.end(), [](const auto& record)
                          {
                              return record->planPending;
                          });
    for (const auto& record : pending)
    {
        static_cast<void>(RetryNormalLootRecord(record));
    }
}

bool MapRuntime::SettleNormalLootForAdmission(std::uint32_t characterId)
{
    const OperationScope                           operation(*this);
    std::vector<std::shared_ptr<NormalLootRecord>> pending;
    for (const auto& [name, record] : normalLoot_)
    {
        static_cast<void>(name);
        if (record->characterId == characterId)
        {
            pending.push_back(record);
        }
    }
    std::stable_partition(pending.begin(), pending.end(), [](const auto& record)
                          {
                              return record->planPending;
                          });
    for (const auto& record : pending)
    {
        if (!RetryNormalLootRecord(record))
        {
            return false;
        }
    }
    return true;
}

} // namespace bahamut::map
