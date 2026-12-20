#include "map_runtime.h"

#include "log/log.h"

#include "actor/static_actors.h"
#include "crafting/recipe_support.h"
#include "data/enums/command.h"
#include "inventory/item_package.h"
#include "map_runtime_internal.h"
#include "map_settings.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/c2s/0x0131_item_package_request.h"
#include "protocol/game/s2c/0x0146_inventory_set_begin.h"
#include "protocol/game/s2c/0x0147_inventory_set_end.h"
#include "protocol/game/s2c/0x016d_inventory_begin_change.h"
#include "protocol/game/s2c/0x016e_inventory_end_change.h"

#include <algorithm>
#include <limits>
#include <random>
#include <set>
#include <string>
#include <utility>

namespace bahamut::map
{

namespace
{

// Scoped loot-window projection, not an alias for backend inventory package 5.
// xivl-client-scripts:docs/loot-item-ui-contract.md
constexpr std::uint16_t kPartyLootClientPackage = 5U;
// The client's scripts number packages one above the wire: its loot list (5) is
// wire package 4, so the projection goes out there.
constexpr std::uint16_t kPartyLootWirePackage = kPartyLootClientPackage - 1U;

[[nodiscard]] bool isPartyLootPackage(std::uint32_t packageId)
{
    return packageId == kPartyLootClientPackage || packageId == kPartyLootWirePackage;
}

} // namespace

void MapRuntime::SetPartyLootLotDraw(std::function<std::uint16_t()> draw)
{
    partyLootLotDraw_ = std::move(draw);
}

std::size_t MapRuntime::PendingPartyLootCount() const noexcept
{
    return partyLoot_.size();
}

bool MapRuntime::HoldsPartyLootSlot(const PartyLootRecord& record, const PartyLootParticipant& member)
{
    return member.response != PartyLootResponse::Forfeited &&
           (!record.responses.Closed() || (record.award && record.award->characterId == member.characterId));
}

bool MapRuntime::HasPartyLootView(std::uint32_t characterId) const
{
    return std::any_of(partyLoot_.begin(), partyLoot_.end(), [&](const auto& entry)
                       {
                           const auto& record = *entry.second;
                           return std::any_of(record.responses.Participants().begin(), record.responses.Participants().end(), [&](const auto& member)
                                              {
                                                  return member.characterId == characterId && HoldsPartyLootSlot(record, member);
                                              });
                       });
}

std::size_t MapRuntime::PartyLootListedCount(const MapSession& session) const
{
    const auto* listed = session.character ? FindCharacterItemPackage(*session.character, kCharacterItemPackageLoot) : nullptr;
    return listed ? listed->items.size() : 0U;
}

std::vector<std::pair<std::uint64_t, std::shared_ptr<MapRuntime::PartyLootRecord>>> MapRuntime::HeldPartyLootOffers(std::uint32_t characterId) const
{
    std::vector<std::pair<std::uint64_t, std::shared_ptr<PartyLootRecord>>> held;
    for (const auto& [key, record] : partyLoot_)
    {
        const auto& members = record->responses.Participants();
        if (std::any_of(members.begin(), members.end(), [&](const auto& member)
                        {
                            return member.characterId == characterId && HoldsPartyLootSlot(*record, member);
                        }))
        {
            held.emplace_back(key, record);
        }
    }
    std::sort(held.begin(), held.end(), [](const auto& left, const auto& right)
              {
                  return left.first < right.first;
              });
    return held;
}

std::optional<std::uint16_t> MapRuntime::PartyLootOfferSlot(const MapSession& session, std::uint64_t recordKey) const
{
    const auto offers = HeldPartyLootOffers(session.ActorId());
    for (std::size_t i = 0U; i < offers.size(); ++i)
    {
        if (offers[i].first == recordKey)
        {
            return static_cast<std::uint16_t>(PartyLootListedCount(session) + i);
        }
    }
    return std::nullopt;
}

bool MapRuntime::PartyLootListExceedsCapacity(const CharacterCore& character, std::uint32_t characterId) const
{
    const auto* listed = FindCharacterItemPackage(character, kCharacterItemPackageLoot);
    return (listed ? listed->items.size() : 0U) + HeldPartyLootOffers(characterId).size() > GetCharacterItemPackageCapacity(kCharacterItemPackageLoot).value();
}

bool MapRuntime::PartyLootExclusiveBlocked(std::uint32_t characterId, std::uint32_t itemId) const
{
    const auto* session = sessions_.FindSessionByCharacterId(characterId);
    if (!session || !session->character)
    {
        return true;
    }
    for (const auto& pack : session->character->itemPackages)
    {
        if (std::any_of(pack.items.begin(), pack.items.end(), [itemId](const auto& item)
                        {
                            return item.itemId == itemId && item.quantity != 0U;
                        }))
        {
            return true;
        }
    }
    for (const auto& [id, record] : partyLoot_)
    {
        static_cast<void>(id);
        if (record->drop.itemId != itemId)
        {
            continue;
        }
        for (const auto& member : record->responses.Participants())
        {
            if (member.characterId == characterId && HoldsPartyLootSlot(*record, member))
            {
                return true;
            }
        }
    }
    return false;
}

void MapRuntime::CreatePartyLoot(const NormalLootRecord& source)
{
    if (!luaRuntime_)
    {
        return;
    }
    for (const auto& drop : source.loot->drops)
    {
        const auto catalog = luaRuntime_->FindItemData(drop.itemId);
        if (!catalog || partyLootSequence_ == std::numeric_limits<std::uint64_t>::max())
        {
            continue;
        }
        std::vector<PartyLootParticipant> participants;
        // Exclusive means untradable in 1.x; stackable items allow more than one copy.
        const bool oneCopy = catalog->isRare || (catalog->isExclusive && catalog->maxStack <= 1U);
        for (const auto id : source.partyCandidates)
        {
            if (crafting::IsCrystalIngredient(drop.itemId) && !source.crystalCandidates.contains(id))
            {
                continue;
            }
            const auto* session = sessions_.FindSessionByCharacterId(id);
            if (!session || !session->character || session->isClientless || !session->currentParty ||
                session->currentParty->groupId != source.partyGroupId ||
                (oneCopy && PartyLootExclusiveBlocked(id, drop.itemId)))
            {
                continue;
            }
            // Listed items and held offers share the loot package's slots.
            if (PartyLootListedCount(*session) + HeldPartyLootOffers(id).size() < GetCharacterItemPackageCapacity(kCharacterItemPackageLoot).value())
            {
                participants.push_back({ id });
            }
        }
        if (participants.empty())
        {
            ShowInfoFmt("Party loot {} skipped: no eligible member of group {:#x}", drop.itemId, source.partyGroupId);
            continue;
        }
        std::shuffle(participants.begin(), participants.end(), normalLootRandom_);
        auto record       = std::make_shared<PartyLootRecord>();
        record->groupId   = source.partyGroupId;
        record->drop      = drop;
        record->itemName  = catalog->name;
        record->responses = PartyLootResponses(std::move(participants), CurrentMillisecondsUtc() + static_cast<std::uint64_t>(ActiveMapSettings().partyLootResponseSeconds) * 1000U);
        partyLoot_.emplace(++partyLootSequence_, record);
        for (const auto& member : record->responses.Participants())
        {
            PublishPartyLoot(member.characterId);
        }
        // The loot window does not open by itself; say what entered it.
        AnnouncePartyLoot(*record, record->itemName + " has been added to the loot list.");
    }
}

// Mode 2 replaces the whole package, so a resolved offer leaves no row behind and the list stays
// contiguous from slot 0. xivl-decomp:docs/net/retainer-item-storage.md (Refresh and packet ordering),
// xivl-client-scripts:docs/loot-item-ui-contract.md (Main Menu Booty and the initial list).
// Mode 2 on the player's loot package, partial replacements, and an open list widget are unobserved.
std::vector<protocol::SubPacket> MapRuntime::PartyLootPackets(const MapSession& session)
{
    CharacterItemPackage view;
    view.packageId = kCharacterItemPackageLoot;
    if (const auto* listed = FindCharacterItemPackage(*session.character, kCharacterItemPackageLoot))
    {
        view.items = listed->items;
    }
    std::vector<std::uint64_t> published;
    for (const auto& item : view.items)
    {
        published.push_back(item.serverItemId);
    }
    const auto offers = HeldPartyLootOffers(session.ActorId());
    for (const auto& [key, record] : offers)
    {
        static_cast<void>(key);
        auto& binding = record->presentations[session.ActorId()];
        if (binding.sessionId != session.sessionId || binding.mapGeneration != session.registrationGeneration ||
            binding.worldGeneration != session.worldRegistrationGeneration)
        {
            if (partyLootPresentationSequence_ == std::numeric_limits<std::uint64_t>::max())
            {
                continue;
            }
            binding = { session.sessionId, session.registrationGeneration, session.worldRegistrationGeneration, ++partyLootPresentationSequence_ };
        }
        // Stock item records retain normal presentation. No custom lot-state tags.
        // xivl-decomp:docs/net/loot-item-presentation.md
        view.items.push_back({ binding.identity, record->drop.itemId, record->drop.quantity, 1U });
        published.push_back(binding.identity);
    }
    const auto plan  = BuildFullItemPackagePlan(session.ActorId(), view);
    auto       begin = protocol::map::BuildInventoryBeginChangePacket(session.ActorId(), true);
    auto       end   = protocol::map::BuildInventoryEndChangePacket(session.ActorId());
    if (!plan.Succeeded() || !begin || !end)
    {
        return {};
    }
    std::vector<protocol::SubPacket> packets;
    packets.push_back(std::move(*begin));
    for (auto entry : plan.entries)
    {
        if (entry.HasPacket())
        {
            packets.push_back(std::move(*entry.packet));
        }
    }
    packets.push_back(std::move(*end));
    if (offers.empty())
    {
        partyLootPublished_.erase(session.ActorId());
    }
    else
    {
        partyLootPublished_[session.ActorId()] = std::move(published);
    }
    return packets;
}

void MapRuntime::ReconcilePartyLootViews()
{
    std::set<std::uint32_t> ids;
    for (const auto& [id, rows] : partyLootPublished_)
    {
        static_cast<void>(rows);
        ids.insert(id);
    }
    for (const auto& [key, record] : partyLoot_)
    {
        static_cast<void>(key);
        for (const auto& member : record->responses.Participants())
        {
            ids.insert(member.characterId);
        }
    }
    for (const auto id : ids)
    {
        const auto* session = sessions_.FindSessionByCharacterId(id);
        if (!session || !session->character || !HasPartyLootView(id))
        {
            partyLootPublished_.erase(id);
            continue;
        }
        if (!session->zoneInComplete)
        {
            continue;
        }
        std::vector<std::uint64_t> rows;
        if (const auto* listed = FindCharacterItemPackage(*session->character, kCharacterItemPackageLoot))
        {
            for (const auto& item : listed->items)
            {
                rows.push_back(item.serverItemId);
            }
        }
        for (const auto& [key, record] : HeldPartyLootOffers(id))
        {
            static_cast<void>(key);
            const auto binding = record->presentations.find(id);
            const bool current = binding != record->presentations.end() && binding->second.sessionId == session->sessionId &&
                                 binding->second.mapGeneration == session->registrationGeneration && binding->second.worldGeneration == session->worldRegistrationGeneration;
            rows.push_back(current ? binding->second.identity : 0U);
        }
        const auto published = partyLootPublished_.find(id);
        if (published == partyLootPublished_.end() || published->second != rows)
        {
            PublishPartyLoot(id);
        }
    }
}

void MapRuntime::PublishPartyLoot(std::uint32_t characterId, bool replayResponse)
{
    if (const auto* session = sessions_.FindSessionByCharacterId(characterId); session && session->character)
    {
        AppendPendingSessionSends(session->sessionId, PartyLootPackets(*session));
        if (replayResponse)
        {
            for (const auto& [id, record] : partyLoot_)
            {
                static_cast<void>(id);
                for (const auto& member : record->responses.Participants())
                {
                    if (member.characterId == characterId && HoldsPartyLootSlot(*record, member) &&
                        (member.response == PartyLootResponse::Lot || member.response == PartyLootResponse::Pass))
                    {
                        const auto message = member.response == PartyLootResponse::Lot
                                                 ? "Your lot for " + record->itemName + " is " + std::to_string(member.lot) + "."
                                                 : "You passed on " + record->itemName + ".";
                        auto       sent    = SendMessage(session->sessionId, characterId, protocol::map::kMessageTypeSystem, "", message);
                        AppendPendingSessionSends(session->sessionId, std::move(sent.clientSends));
                    }
                }
            }
        }
    }
}

std::optional<MapRuntimeResult> MapRuntime::ProcessPartyLootPackageRequest(const protocol::SubPacket& packet)
{
    if (packet.GameOpcode() != 0x0131U)
    {
        return std::nullopt;
    }
    const auto  parsed  = protocol::map::ParseItemPackageRequestPacket(packet);
    const auto* session = sessions_.GetSession(packet.header.sourceId);
    if (!parsed.Succeeded() || !session || !session->character || parsed.packet->actorId != session->ActorId() ||
        !isPartyLootPackage(parsed.packet->packageId) || !HasPartyLootView(session->ActorId()))
    {
        return std::nullopt;
    }
    MapSessionPlan plan;
    plan.action      = MapSessionAction::SendItemPackage;
    plan.zoneId      = session->zoneId;
    plan.clientSends = PartyLootPackets(*session);
    if (plan.clientSends.empty())
    {
        plan.error = MapSessionError::PacketBuildFailed;
    }
    return RunPacketResult(WrapSessionPlan(session->sessionId, std::move(plan)), session->sessionId);
}

void MapRuntime::AnnouncePartyLoot(const PartyLootRecord& record, const std::string& message)
{
    for (const auto& member : record.responses.Participants())
    {
        if (const auto* session = sessions_.FindSessionByCharacterId(member.characterId); session && session->character)
        {
            auto result = SendMessage(session->sessionId, session->ActorId(), protocol::map::kMessageTypeSystem, "", message);
            AppendPendingSessionSends(session->sessionId, std::move(result.clientSends));
        }
    }
}

bool MapRuntime::ApplyPartyLootCommand(MapRuntimeResult& result, MapSession& session, const MapLuaRuntimeParamDecodeResult& input)
{
    const auto sessionId = session.sessionId;
    const bool pass      = session.currentEventOwner == (kStaticActorIdBase | static_cast<std::uint32_t>(bahamut::Command::ItemWaste));
    const auto number    = [&](std::size_t index, std::uint32_t value)
    {
        return index < input.arguments.size() && input.arguments[index].type == MapLuaRuntimeActionArgumentType::Number &&
               input.arguments[index].numberValue == static_cast<double>(value);
    };
    const auto nil = [&](std::size_t index)
    {
        return index < input.arguments.size() && input.arguments[index].type == MapLuaRuntimeActionArgumentType::Nil;
    };
    const auto now = CurrentMillisecondsUtc();
    // The command owner is the sheet identity; it is not an extra scalar operand.
    // xivl-client-scripts:docs/loot-item-ui-contract.md#conditional-request-representation
    // The finalizer echoes the projected record's first eight bytes. Require
    // that identity so an old reply cannot address a new drop in the same slot.
    // xivl-client-structs:manifests/player_command_wire_contract.json (finalizer)
    bool valid = input.Succeeded() && input.arguments.size() == 10U &&
                 (pass || session.currentEventOwner == (kStaticActorIdBase | static_cast<std::uint32_t>(bahamut::Command::ItemMovePackage))) &&
                 session.currentEventTriggerActor == session.ActorId() && session.currentEventName == "commandRequest" &&
                 input.arguments[0].type == MapLuaRuntimeActionArgumentType::ItemRef &&
                 input.arguments[0].actorId == session.ActorId() && input.arguments[0].itemRefUnknown == 0U &&
                 isPartyLootPackage(input.arguments[0].itemRefPackageId) &&
                 input.arguments[9].type == MapLuaRuntimeActionArgumentType::Type9 && input.arguments[9].type9Item2 == 0U;
    if (valid && pass)
    {
        valid = number(1U, kPartyLootClientPackage) || number(1U, kPartyLootWirePackage);
        for (std::size_t i = 2U; i < 9U; ++i)
        {
            valid = valid && nil(i);
        }
    }
    else if (valid)
    {
        valid = (number(2U, kPartyLootClientPackage) || number(2U, kPartyLootWirePackage)) && nil(3U) && nil(4U) && nil(6U) && nil(7U) && nil(8U);
    }
    if (valid)
    {
        for (const auto& [id, record] : partyLoot_)
        {
            const auto offerSlot = PartyLootOfferSlot(session, id);
            const auto binding   = record->presentations.find(session.ActorId());
            if (binding == record->presentations.end() || input.arguments[9].type9Item1 != binding->second.identity ||
                binding->second.sessionId != session.sessionId || binding->second.mapGeneration != session.registrationGeneration ||
                binding->second.worldGeneration != session.worldRegistrationGeneration)
            {
                continue;
            }
            const auto members = record->responses.Participants();
            const auto member  = std::find_if(members.begin(), members.end(), [&](const auto& entry)
                                              {
                                                 return entry.characterId == session.ActorId() && offerSlot && *offerSlot == input.arguments[0].itemRefSlot &&
                                                        entry.response == PartyLootResponse::None;
                                              });
            if (member == members.end() || record->responses.Closed() || now >= record->responses.Deadline())
            {
                continue;
            }
            const auto destination = record->drop.itemId >= 1000000U && record->drop.itemId <= 1999999U   ? kCharacterItemPackageCurrencyCrystals
                                     : record->drop.itemId >= 2000001U && record->drop.itemId <= 2002048U ? kCharacterItemPackageKeyItems
                                                                                                          : kCharacterItemPackageNormal;
            // The client names the destination in its own numbering, one above the wire.
            if (!pass && (!(number(1U, destination) || number(1U, destination + 1U)) || !number(5U, record->drop.quantity)))
            {
                continue;
            }
            const auto lot = pass ? 0U : partyLootLotDraw_ ? partyLootLotDraw_()
                                                           : std::uniform_int_distribution<std::uint16_t>(kPartyLootMinimumLot, kPartyLootMaximumLot)(normalLootRandom_);
            if (record->responses.Respond(session.ActorId(), pass, static_cast<std::uint16_t>(lot), now))
            {
                AnnouncePartyLoot(*record, session.character->name + (pass ? " passes on " : " lots " + std::to_string(lot) + " on ") + record->itemName + ".");
            }
            break;
        }
    }
    TickPartyLoot(now);
    const auto ended = EndCurrentEvent(sessionId);
    result.clientSends.insert(result.clientSends.end(), ended.clientSends.begin(), ended.clientSends.end());
    return ended.Succeeded();
}

void MapRuntime::ReconcilePartyLootMembership(const bahamut::ipc::PartySync& message)
{
    for (const auto& [id, record] : partyLoot_)
    {
        static_cast<void>(id);
        if (record->responses.Closed())
        {
            continue;
        }
        for (const auto& member : record->responses.Participants())
        {
            const bool listed = std::find(message.memberActorIds.begin(), message.memberActorIds.end(), member.characterId) != message.memberActorIds.end();
            if (((record->groupId == message.partyGroupId && !listed) || (record->groupId != message.partyGroupId && listed)) &&
                record->responses.Forfeit(member.characterId))
            {
                PublishPartyLoot(member.characterId);
            }
        }
    }
    TickPartyLoot(CurrentMillisecondsUtc());
}

void MapRuntime::TickPartyLoot(std::uint64_t nowMillis)
{
    if (outerGenericVars_)
    {
        return;
    }
    std::vector<std::pair<std::uint64_t, std::shared_ptr<PartyLootRecord>>> pending(partyLoot_.begin(), partyLoot_.end());
    for (const auto& [id, record] : pending)
    {
        if (record->settling)
        {
            continue;
        }
        if (!record->responses.Closed())
        {
            static_cast<void>(record->responses.BeginSettlement(nowMillis, [&](std::uint32_t characterId)
                                                                {
                                                                    const auto* session = sessions_.FindSessionByCharacterId(characterId);
                                                                    return session && session->character;
                                                                }));
        }
        if (!record->responses.Closed())
        {
            continue;
        }
        record->settling = true;
        while (record->nextCandidate < record->responses.Ranking().size())
        {
            if (!record->award)
            {
                const auto  characterId = record->responses.Ranking()[record->nextCandidate];
                const auto* session     = sessions_.FindSessionByCharacterId(characterId);
                auto        award       = std::make_shared<NormalLootRecord>();
                award->characterId      = characterId;
                award->sessionId        = session ? session->sessionId : 0U;
                award->mapGeneration    = session ? session->registrationGeneration : 0U;
                award->worldGeneration  = session ? session->worldRegistrationGeneration : 0U;
                award->loot             = std::make_shared<const data::mobs::LootDefinition>(data::mobs::LootDefinition{ { record->drop } });
                award->selected = award->won    = true;
                award->partyAward               = true;
                award->transaction->characterId = characterId;
                // Actor zero cannot be a normal corpse receipt identity.
                award->transaction->markerName = NormalLootReceiptName(0U, id);
                normalLoot_.emplace(award->transaction->markerName, award);
                record->award = std::move(award);
                for (const auto& member : record->responses.Participants())
                {
                    PublishPartyLoot(member.characterId);
                }
            }
            if (record->award->transaction->sharedStatus->status != NormalLootStatus::Terminal)
            {
                static_cast<void>(RetryNormalLootRecord(record->award));
            }
            if (record->award->transaction->sharedStatus->status != NormalLootStatus::Terminal)
            {
                break;
            }
            if (!record->award->capacityRefused)
            {
                AnnouncePartyLoot(*record, record->award->transaction->before.name + " receives " + record->itemName + ".");
                break;
            }
            // Only a pre-issue, confirmed capacity/exclusivity refusal falls back.
            record->award.reset();
            ++record->nextCandidate;
        }
        record->settling = false;
        if ((record->award && record->award->transaction->sharedStatus->status == NormalLootStatus::Terminal) ||
            record->nextCandidate == record->responses.Ranking().size())
        {
            if (!record->award)
            {
                AnnouncePartyLoot(*record, record->itemName + " was lost.");
            }
            partyLoot_.erase(id);
            for (const auto& member : record->responses.Participants())
            {
                PublishPartyLoot(member.characterId);
            }
        }
    }
    ReconcilePartyLootViews();
}

} // namespace bahamut::map
