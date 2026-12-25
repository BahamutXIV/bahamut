#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "actor/character_state.h"
#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "hash/murmur2.h"
#include "map_settings.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/0x0005_set_map.h"
#include "protocol/game/s2c/0x000c_set_music.h"
#include "protocol/game/s2c/0x000d_set_weather.h"
#include "protocol/game/s2c/0x0010_set_dalamud.h"
#include "protocol/game/s2c/0x00ce_set_actor_position.h"
#include "protocol/game/s2c/0x00d0_set_actor_speed.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/0x0193_set_control_state.h"
#include "protocol/game/s2c/game_message_variants.h"
#include "protocol/opcodes.h"
#include "session_lifecycle.h"
#include "zone/zone_in.h"
#include "zone/zone_in_dispatch.h"
#include "zone/zone_private_area.h"
#include "zone/zone_registry.h"

namespace
{

bahamut::map::CharacterCore MakeCharacter(std::uint32_t currentZoneId = 23001)
{
    bahamut::map::CharacterCore character;
    character.id            = 0x100;
    character.name          = "Aldric";
    character.currentZoneId = currentZoneId;

    for (std::uint16_t packageId : bahamut::map::kCharacterLoadedItemPackages)
    {
        bahamut::map::CharacterItemPackage itemPackage;
        itemPackage.packageId = packageId;
        character.itemPackages.push_back(std::move(itemPackage));
    }

    return character;
}

bahamut::map::CharacterInventoryItem MakeInventoryItem(std::uint64_t serverItemId = 5001)
{
    bahamut::map::CharacterInventoryItem item;
    item.serverItemId = serverItemId;
    item.itemId       = 6001;
    item.quantity     = 3;
    item.quality      = 4;
    return item;
}

bahamut::map::CharacterEquipmentEntry MakeEquipmentEntry(
    std::uint16_t equipSlot,
    std::size_t   normalItemIndex)
{
    bahamut::map::CharacterEquipmentEntry entry;
    entry.equipSlot       = equipSlot;
    entry.serverItemId    = 5001 + equipSlot;
    entry.normalItemIndex = normalItemIndex;
    return entry;
}

bahamut::map::MapSession MakeSession(bahamut::map::CharacterCore character = MakeCharacter())
{
    bahamut::map::MapSession session;
    session.sessionId = character.id;
    session.zoneId    = character.EffectiveZoneId();
    session.character = std::move(character);
    return session;
}

bahamut::map::ZoneDefinition MakeZone(std::uint32_t id)
{
    bahamut::map::ZoneDefinition zone;
    zone.id        = id;
    zone.zoneName  = "sea0Field01";
    zone.regionId  = 101;
    zone.classPath = "/Area/Zone/ZoneMasterSeaS0";
    zone.dayMusic  = 77;
    return zone;
}

bahamut::map::ZoneRegistry MakeZoneRegistry(std::vector<std::uint32_t> zoneIds = { 23001 })
{
    bahamut::map::ZoneRegistry registry;
    for (std::uint32_t zoneId : zoneIds)
    {
        (void)registry.AddZone(MakeZone(zoneId));
    }

    return registry;
}

bahamut::map::ZoneRegistry MakeInnZoneRegistry()
{
    bahamut::map::ZoneRegistry   registry;
    bahamut::map::ZoneDefinition zone = MakeZone(23001);
    zone.isInn                        = true;
    (void)registry.AddZone(std::move(zone));
    return registry;
}

bahamut::map::ZonePrivateArea MakePastPrivateArea()
{
    bahamut::map::ZonePrivateArea privateArea;
    privateArea.id              = 1;
    privateArea.parentZoneId    = 230;
    privateArea.classPath       = "/Area/PrivateArea/PrivateAreaMasterPast";
    privateArea.privateAreaName = "PrivateAreaMasterPast";
    privateArea.privateAreaType = 1;
    privateArea.dayMusic        = 40;
    return privateArea;
}

bahamut::map::ZonePrivateAreaRegistry MakePastPrivateAreaRegistry()
{
    bahamut::map::ZonePrivateAreaRegistryBuildResult result =
        bahamut::map::BuildZonePrivateAreaRegistry(std::array{ MakePastPrivateArea() });
    return std::move(*result.registry);
}

bahamut::map::ZoneRegistry MakePastTownZoneRegistry()
{
    bahamut::map::ZoneRegistry   registry;
    bahamut::map::ZoneDefinition zone = MakeZone(230);
    zone.zoneName                     = "sea0Town01a";
    zone.dayMusic                     = 59;
    zone.canRideChocobo               = true;
    zone.canStealth                   = true;
    (void)registry.AddZone(std::move(zone));
    return registry;
}

std::vector<std::uint8_t> EncodeLuaString(std::string_view value)
{
    std::vector<std::uint8_t> bytes;
    bytes.push_back(0x02);
    bytes.insert(bytes.end(), value.begin(), value.end());
    bytes.push_back(0x00);
    return bytes;
}

std::vector<std::uint8_t> EncodeLuaBool(bool value)
{
    return { value ? std::uint8_t{ 0x03 } : std::uint8_t{ 0x04 } };
}

std::vector<std::uint8_t> EncodeLuaInt32(std::int32_t value)
{
    const std::uint32_t unsignedValue = static_cast<std::uint32_t>(value);
    return {
        0x00,
        static_cast<std::uint8_t>((unsignedValue >> 24) & 0xFF),
        static_cast<std::uint8_t>((unsignedValue >> 16) & 0xFF),
        static_cast<std::uint8_t>((unsignedValue >> 8) & 0xFF),
        static_cast<std::uint8_t>(unsignedValue & 0xFF)
    };
}

std::vector<std::uint8_t> EncodeLuaByte(std::uint8_t value)
{
    return { 0x0C, value };
}

void AppendBytes(std::vector<std::uint8_t>& dest, const std::vector<std::uint8_t>& src)
{
    dest.insert(dest.end(), src.begin(), src.end());
}

bool HasIntentPrefix(
    const bahamut::map::ZoneInDispatchPlan&                    plan,
    const std::vector<bahamut::map::ZoneInDispatchIntentKind>& kinds)
{
    if (plan.intents.size() < kinds.size())
    {
        return false;
    }

    for (std::size_t index = 0; index < kinds.size(); ++index)
    {
        if (plan.intents[index].kind != kinds[index])
        {
            return false;
        }
    }

    return true;
}

std::size_t CountIntentKind(
    const bahamut::map::ZoneInDispatchPlan& plan,
    bahamut::map::ZoneInDispatchIntentKind  kind)
{
    std::size_t count = 0;
    for (const bahamut::map::ZoneInDispatchIntent& intent : plan.intents)
    {
        if (intent.kind == kind)
        {
            ++count;
        }
    }
    return count;
}

struct ExpectedRuntimeAction
{
    bahamut::map::ZoneInDispatchRuntimeActionKind kind;
    bool                                          force = false;
};

const bahamut::map::ZoneInDispatchIntent* FindIntent(
    const bahamut::map::ZoneInDispatchPlan& plan,
    bahamut::map::ZoneInDispatchIntentKind  kind)
{
    for (const bahamut::map::ZoneInDispatchIntent& intent : plan.intents)
    {
        if (intent.kind == kind)
        {
            return &intent;
        }
    }

    return nullptr;
}

bool MatchesRuntimeActionOrder(
    const std::vector<bahamut::map::ZoneInDispatchRuntimeAction>& actions,
    const std::vector<ExpectedRuntimeAction>&                     expected)
{
    if (actions.size() != expected.size())
    {
        return false;
    }

    for (std::size_t index = 0; index < actions.size(); ++index)
    {
        if (actions[index].kind != expected[index].kind || actions[index].force != expected[index].force)
        {
            return false;
        }
    }

    return true;
}

std::vector<std::uint16_t> ItemPackageOrder(const bahamut::map::ZoneInDispatchPlan& plan)
{
    std::vector<std::uint16_t> packageIds;
    for (const bahamut::map::ZoneInDispatchIntent& intent : plan.intents)
    {
        if (intent.kind == bahamut::map::ZoneInDispatchIntentKind::ItemPackagePackets)
        {
            packageIds.push_back(intent.itemPackageId);
        }
    }

    return packageIds;
}

std::optional<std::uint8_t> ReadUInt8Payload(const bahamut::protocol::SubPacket& packet)
{
    bahamut::protocol::ByteReader reader(packet.payload);
    return reader.ReadUInt8();
}

std::optional<std::uint32_t> ReadUInt32Payload(const bahamut::protocol::SubPacket& packet)
{
    bahamut::protocol::ByteReader reader(packet.payload);
    return reader.ReadUInt32();
}

std::optional<std::uint32_t> ReadUInt32At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset > packet.payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(
        std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadUInt32();
}

std::optional<std::uint16_t> ReadUInt16At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset > packet.payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(
        std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadUInt16();
}

std::optional<float> ReadFloat32At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset > packet.payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(
        std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadFloat32();
}

std::optional<std::uint64_t> ReadUInt64Payload(const bahamut::protocol::SubPacket& packet)
{
    bahamut::protocol::ByteReader reader(packet.payload);
    return reader.ReadUInt64();
}

std::string ReadAsciiAt(
    const std::vector<std::uint8_t>& bytes,
    std::size_t                      offset,
    std::size_t                      limit)
{
    std::string result;
    for (std::size_t index = 0; index < limit && offset + index < bytes.size(); ++index)
    {
        if (bytes[offset + index] == 0)
        {
            break;
        }

        result.push_back(static_cast<char>(bytes[offset + index]));
    }

    return result;
}

bool PayloadContainsString(
    const bahamut::protocol::SubPacket& packet,
    std::string_view                    value)
{
    if (value.empty() || value.size() > packet.payload.size())
    {
        return false;
    }

    for (std::size_t offset = 0; offset <= packet.payload.size() - value.size(); ++offset)
    {
        if (ReadAsciiAt(packet.payload, offset, value.size()) == value)
        {
            return true;
        }
    }

    return false;
}

// The player init stream runs from InventoryEndChange to the area master AddActor.
std::vector<const bahamut::protocol::SubPacket*> PlayerInitPackets(
    const bahamut::map::ZoneInDispatchPacketPlan& packetPlan)
{
    std::vector<const bahamut::protocol::SubPacket*> packets;
    bool                                             inPlayerInit = false;
    for (const bahamut::protocol::SubPacket& packet : packetPlan.clientSends)
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::InventoryEndChange))
        {
            inPlayerInit = true;
            continue;
        }

        if (!inPlayerInit)
        {
            continue;
        }

        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::AddActor))
        {
            break;
        }

        packets.push_back(&packet);
    }

    return packets;
}

bool HasPlayerInitKind(
    const std::vector<bahamut::map::PlayerInitEntry>& entries,
    bahamut::map::PlayerInitEntryKind                 kind)
{
    for (const bahamut::map::PlayerInitEntry& entry : entries)
    {
        if (entry.kind == kind)
        {
            return true;
        }
    }

    return false;
}

bool HasPlayerInitUInt32Property(
    const std::vector<const bahamut::protocol::SubPacket*>& packets,
    std::string_view                                        name,
    std::uint32_t                                           value)
{
    const auto propertyId = bahamut::hash::MurmurHash2(name);
    for (const auto* entry : packets)
    {
        if (entry == nullptr)
        {
            continue;
        }
        const auto& packet = *entry;
        std::size_t offset = 1;
        while (offset < packet.payload.size() && offset <= packet.payload[0])
        {
            const auto size = packet.payload[offset];
            if (size >= 0x60 || offset + 1 + sizeof(std::uint32_t) + size > packet.payload.size())
            {
                break;
            }
            if (size == sizeof(std::uint32_t) &&
                ReadUInt32At(packet, offset + 1) == propertyId &&
                ReadUInt32At(packet, offset + 1 + sizeof(std::uint32_t)) == value)
            {
                return true;
            }
            offset += 1 + sizeof(std::uint32_t) + size;
        }
    }
    return false;
}

std::string_view ExpectedPlayerInitTarget(bahamut::map::PlayerInitEntryKind kind)
{
    switch (kind)
    {
        case bahamut::map::PlayerInitEntryKind::CorePropertyPacket:
        case bahamut::map::PlayerInitEntryKind::DefaultCommandPropertyPackets:
        case bahamut::map::PlayerInitEntryKind::HotbarPropertyPackets:
        case bahamut::map::PlayerInitEntryKind::DefaultCommandCategoryPropertyPackets:
        case bahamut::map::PlayerInitEntryKind::DefaultCommandAcquiredPropertyPackets:
        case bahamut::map::PlayerInitEntryKind::DefaultCommandCompatibilityPropertyPackets:
        case bahamut::map::PlayerInitEntryKind::RecastTimerPropertyPackets:
        case bahamut::map::PlayerInitEntryKind::SystemPropertyPacket:
        case bahamut::map::PlayerInitEntryKind::QuestProgressPropertyPackets:
        case bahamut::map::PlayerInitEntryKind::BazaarPropertyPacket:
        case bahamut::map::PlayerInitEntryKind::NpcLinkshellPropertyPackets:
        case bahamut::map::PlayerInitEntryKind::ExpBonusPropertyPacket:
        case bahamut::map::PlayerInitEntryKind::IdentityPropertyPacket:
            return "/_init";
        case bahamut::map::PlayerInitEntryKind::QuestJournalPropertyPackets:
            return "playerWork/journal";
        case bahamut::map::PlayerInitEntryKind::CharaStateAtQuicklyForAllPacket:
        case bahamut::map::PlayerInitEntryKind::PlayerStateAtQuicklyForAllPacket:
            return "charaWork/stateAtQuicklyForAll";
        case bahamut::map::PlayerInitEntryKind::BattleParameterPacket:
            return "charaWork/battleParameter";
    }

    return "/_init";
}

inline constexpr std::size_t kInventorySetBeginPackageIdOffset = 0x06;

// The self player-spawn burst ends at InventoryBeginChange.
const bahamut::protocol::SubPacket* FindPlayerSpawnPacket(
    const bahamut::map::ZoneInDispatchPacketPlan& packetPlan,
    bahamut::protocol::MapServerOpcode            opcode)
{
    for (const bahamut::protocol::SubPacket& packet : packetPlan.clientSends)
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::InventoryBeginChange))
        {
            break;
        }

        if (HasOpcode(packet, opcode))
        {
            return &packet;
        }
    }

    return nullptr;
}

std::uint64_t ExpectedMusicValue(std::uint16_t musicId)
{
    return static_cast<std::uint64_t>(musicId) | (static_cast<std::uint64_t>(bahamut::protocol::map::kSetMusicEffectImmediate) << 16);
}

std::optional<std::uint64_t> LoginMusicValue(bahamut::map::CharacterCore character)
{
    bahamut::map::MapSession         session      = MakeSession(std::move(character));
    bahamut::map::ZoneRegistry       zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneInPlan         zoneInPlan   = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(zoneInPlan);
    bahamut::map::ZoneInDispatchPacketPlan packetPlan =
        bahamut::map::BuildZoneInDispatchPackets(
            dispatchPlan.intents,
            zoneRegistry,
            &*session.character,
            nullptr,
            0,
            nullptr);

    if (!packetPlan.Succeeded() || packetPlan.clientSends.size() <= 2 || !HasOpcode(packetPlan.clientSends[2], bahamut::protocol::MapServerOpcode::SetMusic))
    {
        return std::nullopt;
    }

    return ReadUInt64Payload(packetPlan.clientSends[2]);
}

TEST_CASE("Zone-in arrival weather follows the Dalamud setting", "[map][zone-in-dispatch]")
{
    const std::uint64_t expectedDalamudWeather =
        static_cast<std::uint64_t>(bahamut::protocol::map::kSetWeatherDalamud) |
        (static_cast<std::uint64_t>(bahamut::protocol::map::kSetWeatherTransitionArrival) << 16);

    bahamut::map::MapSettings dalamudSettings;
    dalamudSettings.arrivalWeatherDalamud = true;
    bahamut::map::SetActiveMapSettings(dalamudSettings);

    bahamut::map::ZoneRegistry       zoneRegistry = MakeZoneRegistry();
    bahamut::map::MapSession         session      = MakeSession();
    bahamut::map::ZoneInPlan         zoneInPlan   = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(zoneInPlan);
    bahamut::map::ZoneInDispatchPacketPlan packetPlan =
        bahamut::map::BuildZoneInDispatchPackets(dispatchPlan.intents, zoneRegistry, nullptr, nullptr, 0, nullptr);

    const bool                         built = packetPlan.Succeeded() && packetPlan.clientSends.size() > 3 &&
                                               HasOpcode(packetPlan.clientSends[3], bahamut::protocol::MapServerOpcode::SetWeather);
    const std::optional<std::uint64_t> weatherValue =
        built ? ReadUInt64Payload(packetPlan.clientSends[3]) : std::nullopt;

    bahamut::map::SetActiveMapSettings(bahamut::map::MapSettings{});

    BAHAMUT_REQUIRE(built, "zone-in dispatch should build SetWeather with the setting on");
    BAHAMUT_REQUIRE((weatherValue.has_value() && *weatherValue == expectedDalamudWeather), "ARRIVAL_WEATHER_DALAMUD should ship the capture-observed Dalamud sky");
    BAHAMUT_REQUIRE(!bahamut::map::ActiveMapSettings().arrivalWeatherDalamud, "the arrival weather setting should default off");
}

TEST_CASE("Login zone-in dispatch builds the known packets and defers the rest", "[map][zone-in-dispatch]")
{
    bahamut::map::MapSession         session      = MakeSession();
    bahamut::map::ZoneRegistry       zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneInPlan         zoneInPlan   = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(zoneInPlan);
    bahamut::map::ZoneInDispatchPacketPlan packetPlan =
        bahamut::map::BuildZoneInDispatchPackets(dispatchPlan.intents, zoneRegistry, nullptr, nullptr, 0, nullptr);

    BAHAMUT_REQUIRE(packetPlan.Succeeded(), "login dispatch packet plan should succeed");
    BAHAMUT_REQUIRE(packetPlan.clientSends.size() == 28, "login dispatch should build known zone-in, inventory boundary, and static actor packets");
    BAHAMUT_REQUIRE(packetPlan.runtimeActions.size() == 6, "login dispatch should model instance, save, and Lua tail as runtime actions");
    BAHAMUT_REQUIRE(packetPlan.deferredIntents.size() == 9, "login dispatch should defer only unfinished packet families");

    std::optional<std::uint8_t>   zoningValue  = ReadUInt8Payload(packetPlan.clientSends[0]);
    std::optional<std::uint32_t>  dalamudValue = ReadUInt32Payload(packetPlan.clientSends[1]);
    std::optional<std::uint64_t>  musicValue   = ReadUInt64Payload(packetPlan.clientSends[2]);
    std::optional<std::uint64_t>  weatherValue = ReadUInt64Payload(packetPlan.clientSends[3]);
    bahamut::protocol::ByteReader mapReader(packetPlan.clientSends[4].payload);
    std::optional<std::uint32_t>  mapId      = mapReader.ReadUInt32();
    std::optional<std::uint32_t>  regionId   = mapReader.ReadUInt32();
    std::optional<std::uint32_t>  fixedValue = mapReader.ReadUInt32();

    const std::uint64_t expectedMusic = ExpectedMusicValue(77);
    const std::uint64_t expectedWeather =
        static_cast<std::uint64_t>(bahamut::protocol::map::kSetWeatherClear) | (static_cast<std::uint64_t>(bahamut::protocol::map::kSetWeatherTransitionImmediate) << 16);

    BAHAMUT_REQUIRE(HasOpcode(packetPlan.clientSends[0], bahamut::protocol::MapServerOpcode::ChangeShadowActorFlag), "login dispatch should first build SetActorIsZoning");
    BAHAMUT_REQUIRE(HasOpcode(packetPlan.clientSends[1], bahamut::protocol::MapServerOpcode::SetDalamud), "login dispatch should build setDalamud");
    BAHAMUT_REQUIRE(HasOpcode(packetPlan.clientSends[2], bahamut::protocol::MapServerOpcode::SetMusic), "login dispatch should build SetMusic");
    BAHAMUT_REQUIRE(HasOpcode(packetPlan.clientSends[3], bahamut::protocol::MapServerOpcode::SetWeather), "login dispatch should build SetWeather");
    BAHAMUT_REQUIRE(HasOpcode(packetPlan.clientSends[4], bahamut::protocol::MapServerOpcode::SetMap), "login dispatch should build SetMap");
    BAHAMUT_REQUIRE(HasOpcode(packetPlan.clientSends[5], bahamut::protocol::MapServerOpcode::InventoryBeginChange), "login dispatch should build InventoryBeginChange after spawn slot");
    BAHAMUT_REQUIRE(HasOpcode(packetPlan.clientSends[6], bahamut::protocol::MapServerOpcode::InventoryEndChange), "login dispatch should build InventoryEndChange after item package slots");
    BAHAMUT_REQUIRE(packetPlan.runtimeActions[0].kind == bahamut::map::ZoneInDispatchRuntimeActionKind::SendInstanceUpdate, "login dispatch should model SendZoneInPackets instance update");
    BAHAMUT_REQUIRE(!packetPlan.runtimeActions[0].force, "login dispatch first instance update should not be forced");
    BAHAMUT_REQUIRE(packetPlan.runtimeActions[1].kind == bahamut::map::ZoneInDispatchRuntimeActionKind::SavePlayerPosition, "login dispatch should model SavePlayerPosition after zone packets");
    BAHAMUT_REQUIRE(packetPlan.runtimeActions[2].kind == bahamut::map::ZoneInDispatchRuntimeActionKind::ClearInstance, "login dispatch should model ClearInstance");
    BAHAMUT_REQUIRE(packetPlan.runtimeActions[3].kind == bahamut::map::ZoneInDispatchRuntimeActionKind::SendInstanceUpdate, "login dispatch should model forced post-clear instance update");
    BAHAMUT_REQUIRE(packetPlan.runtimeActions[3].force, "login dispatch post-clear instance update should be forced");
    BAHAMUT_REQUIRE(packetPlan.runtimeActions[4].kind == bahamut::map::ZoneInDispatchRuntimeActionKind::UnlockUpdates, "login dispatch should model update unlock");
    BAHAMUT_REQUIRE(packetPlan.runtimeActions[5].kind == bahamut::map::ZoneInDispatchRuntimeActionKind::CallLuaOnZoneIn, "login dispatch should model onZoneIn callback");
    BAHAMUT_REQUIRE((zoningValue.has_value() && *zoningValue == 0), "login zoning packet should use false dim value");
    BAHAMUT_REQUIRE((dalamudValue.has_value() && *dalamudValue == bahamut::protocol::map::kSetDalamudHiddenLevel), "login Dalamud packet should hide the moon by default");
    BAHAMUT_REQUIRE((musicValue.has_value() && *musicValue == expectedMusic), "login music packet should pack day music and effect mode");
    BAHAMUT_REQUIRE((weatherValue.has_value() && *weatherValue == expectedWeather), "login weather packet should pack clear weather and immediate transition");
    BAHAMUT_REQUIRE((mapId.has_value() && *mapId == 101), "login SetMap should use zone region id as map id");
    BAHAMUT_REQUIRE((regionId.has_value() && *regionId == 23001), "login SetMap should use zone id as region actor id");
    BAHAMUT_REQUIRE((fixedValue.has_value() && *fixedValue == bahamut::protocol::map::kSetMapFixedValue), "login SetMap should preserve fixed payload value");
}

TEST_CASE("Login zone-in dispatch uses the mounted music", "[map][zone-in-dispatch]")
{
    bahamut::map::CharacterCore standingWithMountState = MakeCharacter();
    standingWithMountState.chocobo.mountState          = bahamut::map::kCharacterMountStateChocobo;

    bahamut::map::CharacterCore rentalChocobo = MakeCharacter();
    rentalChocobo.actorState                  = bahamut::protocol::map::kSetActorStateMounted;
    rentalChocobo.chocobo.mountState          = bahamut::map::kCharacterMountStateChocobo;
    rentalChocobo.chocobo.rentalExpireTime    = 0x12345678;

    bahamut::map::CharacterCore ownedChocobo = MakeCharacter();
    ownedChocobo.actorState                  = bahamut::protocol::map::kSetActorStateMounted;
    ownedChocobo.chocobo.mountState          = bahamut::map::kCharacterMountStateChocobo;

    bahamut::map::CharacterCore goobbue = MakeCharacter();
    goobbue.actorState                  = bahamut::protocol::map::kSetActorStateMounted;
    goobbue.chocobo.mountState          = bahamut::map::kCharacterMountStateGoobbue;

    std::optional<std::uint64_t> standingMusic = LoginMusicValue(std::move(standingWithMountState));
    std::optional<std::uint64_t> rentalMusic   = LoginMusicValue(std::move(rentalChocobo));
    std::optional<std::uint64_t> chocoboMusic  = LoginMusicValue(std::move(ownedChocobo));
    std::optional<std::uint64_t> goobbueMusic  = LoginMusicValue(std::move(goobbue));

    BAHAMUT_REQUIRE((standingMusic.has_value() && *standingMusic == ExpectedMusicValue(77)), "non-mounted zone-in should keep zone music even when mount state is set");
    BAHAMUT_REQUIRE((rentalMusic.has_value() && *rentalMusic == ExpectedMusicValue(64)), "mounted rental chocobo zone-in should use rental music");
    BAHAMUT_REQUIRE((chocoboMusic.has_value() && *chocoboMusic == ExpectedMusicValue(83)), "mounted chocobo zone-in should use chocobo music");
    BAHAMUT_REQUIRE((goobbueMusic.has_value() && *goobbueMusic == ExpectedMusicValue(98)), "mounted goobbue zone-in should use goobbue music");
}

TEST_CASE("Transfer zone-in dispatch builds cleanup packets and defers the rest", "[map][zone-in-dispatch]")
{
    bahamut::map::CharacterCore character         = MakeCharacter();
    character.destinationZoneId                   = 24002;
    character.destinationSpawnType                = 3;
    bahamut::map::MapSession         session      = MakeSession(std::move(character));
    bahamut::map::ZoneRegistry       zoneRegistry = MakeZoneRegistry({ 24002 });
    bahamut::map::ZoneInPlan         zoneInPlan   = bahamut::map::PlanTransferZoneIn(session, zoneRegistry);
    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(zoneInPlan);
    bahamut::map::ZoneInDispatchPacketPlan packetPlan =
        bahamut::map::BuildZoneInDispatchPackets(dispatchPlan.intents, zoneRegistry, nullptr, nullptr, 0, nullptr);

    BAHAMUT_REQUIRE(packetPlan.Succeeded(), "transfer dispatch packet plan should succeed");
    BAHAMUT_REQUIRE(packetPlan.clientSends.size() == 29, "transfer dispatch should add cleanup, inventory boundary, and static actor packets (keep-list mass delete is a runtime action)");
    BAHAMUT_REQUIRE(packetPlan.runtimeActions.size() == 7, "transfer dispatch should model instance, save, Lua, and keep-list mass delete as runtime actions");
    BAHAMUT_REQUIRE(packetPlan.deferredIntents.size() == 9, "transfer dispatch should defer only unfinished packet families");

    std::optional<std::uint8_t> transferState = ReadUInt8Payload(packetPlan.clientSends[0]);

    bool hasPlanTimeKeepListMassDelete = false;
    for (const bahamut::protocol::SubPacket& packet : packetPlan.clientSends)
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::MassDeleteActorStart) ||
            HasOpcode(packet, bahamut::protocol::MapServerOpcode::MassDeleteActorX11))
        {
            hasPlanTimeKeepListMassDelete = true;
            break;
        }
    }

    BAHAMUT_REQUIRE(HasOpcode(packetPlan.clientSends[0], bahamut::protocol::MapServerOpcode::Unknown0xE2), "transfer dispatch should build _0xE2 cleanup with no upfront wipe");
    BAHAMUT_REQUIRE(packetPlan.clientSends[0].header.sourceId == 0x100, "transfer _0xE2 packet should use player actor source");
    BAHAMUT_REQUIRE((transferState.has_value() && *transferState == 0x2), "transfer _0xE2 packet should use zone-change value");
    BAHAMUT_REQUIRE(!hasPlanTimeKeepListMassDelete, "transfer dispatch should not materialize the keep-list mass delete at plan time");
    BAHAMUT_REQUIRE(packetPlan.runtimeActions.back().kind == bahamut::map::ZoneInDispatchRuntimeActionKind::TransferKeepListMassDelete, "transfer dispatch should model the keep-list mass delete as the trailing runtime action");
}

TEST_CASE("Login transfer and content transfer dispatch keep their runtime action order", "[map][zone-in-dispatch]")
{
    const std::vector<ExpectedRuntimeAction> expectedRuntimeOrder = {
        { bahamut::map::ZoneInDispatchRuntimeActionKind::SendInstanceUpdate, false },
        { bahamut::map::ZoneInDispatchRuntimeActionKind::SavePlayerPosition, false },
        { bahamut::map::ZoneInDispatchRuntimeActionKind::ClearInstance, false },
        { bahamut::map::ZoneInDispatchRuntimeActionKind::SendInstanceUpdate, true },
        { bahamut::map::ZoneInDispatchRuntimeActionKind::UnlockUpdates, false },
        { bahamut::map::ZoneInDispatchRuntimeActionKind::CallLuaOnZoneIn, false }
    };

    std::vector<ExpectedRuntimeAction> expectedTransferRuntimeOrder = expectedRuntimeOrder;
    expectedTransferRuntimeOrder.push_back(
        { bahamut::map::ZoneInDispatchRuntimeActionKind::TransferKeepListMassDelete, false });

    bahamut::map::MapSession         loginSession      = MakeSession();
    bahamut::map::ZoneRegistry       loginZoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneInDispatchPlan loginDispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(
            bahamut::map::PlanLoginZoneIn(loginSession, loginZoneRegistry));
    bahamut::map::ZoneInDispatchPacketPlan loginPacketPlan =
        bahamut::map::BuildZoneInDispatchPackets(loginDispatchPlan.intents, loginZoneRegistry, nullptr, nullptr, 0, nullptr);

    bahamut::map::CharacterCore transferCharacter         = MakeCharacter();
    transferCharacter.destinationZoneId                   = 24002;
    transferCharacter.destinationSpawnType                = 3;
    bahamut::map::MapSession         transferSession      = MakeSession(std::move(transferCharacter));
    bahamut::map::ZoneRegistry       transferZoneRegistry = MakeZoneRegistry({ 24002 });
    bahamut::map::ZoneInDispatchPlan transferDispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(
            bahamut::map::PlanTransferZoneIn(transferSession, transferZoneRegistry));
    bahamut::map::ZoneInDispatchPacketPlan transferPacketPlan =
        bahamut::map::BuildZoneInDispatchPackets(
            transferDispatchPlan.intents,
            transferZoneRegistry,
            nullptr,
            nullptr,
            0,
            nullptr);

    bahamut::map::CharacterCore contentCharacter         = MakeCharacter(166);
    contentCharacter.currentPrivateArea                  = "PrivateAreaMasterPast";
    contentCharacter.currentPrivateAreaType              = 1;
    contentCharacter.destinationSpawnType                = 0x10;
    bahamut::map::MapSession         contentSession      = MakeSession(std::move(contentCharacter));
    bahamut::map::ZoneRegistry       contentZoneRegistry = MakeZoneRegistry({ 166 });
    bahamut::map::ZoneInDispatchPlan contentDispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(
            bahamut::map::PlanContentTransferZoneIn(contentSession, contentZoneRegistry));
    bahamut::map::ZoneInDispatchPacketPlan contentPacketPlan =
        bahamut::map::BuildZoneInDispatchPackets(
            contentDispatchPlan.intents,
            contentZoneRegistry,
            nullptr,
            nullptr,
            0,
            nullptr);

    const std::vector<bahamut::map::ZoneInDispatchIntentKind> transferCleanupPrefix = {
        bahamut::map::ZoneInDispatchIntentKind::Unknown0xE2Packet
    };
    const std::vector<bahamut::map::ZoneInDispatchIntentKind> contentCleanupPrefix = {
        bahamut::map::ZoneInDispatchIntentKind::WorldMasterInstanceEntryTextPacket,
        bahamut::map::ZoneInDispatchIntentKind::DeleteAllActorsPacket,
        bahamut::map::ZoneInDispatchIntentKind::Unknown0xE2Packet
    };

    std::optional<std::uint8_t> transferState;
    if (!transferPacketPlan.clientSends.empty())
    {
        transferState = ReadUInt8Payload(transferPacketPlan.clientSends[0]);
    }

    std::optional<std::uint8_t> contentState;
    if (contentPacketPlan.clientSends.size() > 2)
    {
        contentState = ReadUInt8Payload(contentPacketPlan.clientSends[2]);
    }

    BAHAMUT_REQUIRE(loginDispatchPlan.Succeeded(), "login runtime-order dispatch plan should succeed");
    BAHAMUT_REQUIRE(loginPacketPlan.Succeeded(), "login runtime-order packet plan should succeed");
    BAHAMUT_REQUIRE(loginDispatchPlan.intents.front().kind == bahamut::map::ZoneInDispatchIntentKind::SetActorIsZoningPacket, "login runtime-order dispatch should not prepend transfer cleanup");
    BAHAMUT_REQUIRE(MatchesRuntimeActionOrder(loginPacketPlan.runtimeActions, expectedRuntimeOrder), "login runtime actions should match tail order");
    BAHAMUT_REQUIRE(transferDispatchPlan.Succeeded(), "transfer runtime-order dispatch plan should succeed");
    BAHAMUT_REQUIRE(transferPacketPlan.Succeeded(), "transfer runtime-order packet plan should succeed");
    BAHAMUT_REQUIRE(HasIntentPrefix(transferDispatchPlan, transferCleanupPrefix), "transfer runtime-order dispatch should start with _0xE2, no upfront wipe");
    BAHAMUT_REQUIRE((transferState.has_value() && *transferState == 0x2), "transfer runtime-order _0xE2 packet should use zone-change value");
    BAHAMUT_REQUIRE(MatchesRuntimeActionOrder(transferPacketPlan.runtimeActions, expectedTransferRuntimeOrder), "transfer runtime actions should match tail order with trailing keep-list mass delete");
    BAHAMUT_REQUIRE(contentDispatchPlan.Succeeded(), "content-transfer runtime-order dispatch plan should succeed");
    BAHAMUT_REQUIRE(contentPacketPlan.Succeeded(), "content-transfer runtime-order packet plan should succeed");
    BAHAMUT_REQUIRE(HasIntentPrefix(contentDispatchPlan, contentCleanupPrefix), "content-transfer runtime-order dispatch should prepend cleanup packets");
    BAHAMUT_REQUIRE(contentDispatchPlan.intents[2].argument == 0x10, "content-transfer runtime-order dispatch should preserve _0xE2 argument");
    BAHAMUT_REQUIRE((contentState.has_value() && *contentState == 0x10), "content-transfer runtime-order _0xE2 packet should use content value");
    BAHAMUT_REQUIRE(contentDispatchPlan.intents[3].spawnType == 0x10, "content-transfer runtime-order dispatch should preserve destination spawn type");
    BAHAMUT_REQUIRE(MatchesRuntimeActionOrder(contentPacketPlan.runtimeActions, expectedRuntimeOrder), "content-transfer runtime actions should match tail order");
}

TEST_CASE("Transfer zone-in dispatch uses the transfer spawn type for the player spawn", "[map][zone-in-dispatch]")
{
    bahamut::map::CharacterCore character         = MakeCharacter();
    character.destinationZoneId                   = 24002;
    character.destinationSpawnType                = bahamut::protocol::map::kSetActorPositionSpawnTypeWarp2;
    bahamut::map::MapSession         session      = MakeSession(std::move(character));
    bahamut::map::ZoneRegistry       zoneRegistry = MakeZoneRegistry({ 24002 });
    bahamut::map::ZoneInPlan         zoneInPlan   = bahamut::map::PlanTransferZoneIn(session, zoneRegistry);
    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(zoneInPlan);
    bahamut::map::ZoneInDispatchPacketPlan packetPlan =
        bahamut::map::BuildZoneInDispatchPackets(
            dispatchPlan.intents,
            zoneRegistry,
            &*session.character,
            nullptr,
            0,
            nullptr);

    const bahamut::map::ZoneInDispatchIntent* spawnIntent =
        FindIntent(dispatchPlan, bahamut::map::ZoneInDispatchIntentKind::PlayerSpawnPackets);
    const bahamut::protocol::SubPacket* positionPacket =
        FindPlayerSpawnPacket(packetPlan, bahamut::protocol::MapServerOpcode::SetActorPosition);

    BAHAMUT_REQUIRE(packetPlan.Succeeded(), "transfer dispatch with character should succeed");
    BAHAMUT_REQUIRE(positionPacket != nullptr, "transfer dispatch should expand player position spawn entry");
    BAHAMUT_REQUIRE((spawnIntent != nullptr && spawnIntent->spawnType == bahamut::protocol::map::kSetActorPositionSpawnTypeWarp2), "transfer dispatch should carry transfer spawn type into player spawn intent");
    BAHAMUT_REQUIRE((spawnIntent != nullptr && !spawnIntent->isFirstSelfSpawn), "transfer dispatch should mark player spawn as a later self spawn");
    BAHAMUT_REQUIRE((positionPacket != nullptr && ReadUInt32Payload(*positionPacket) == 0), "transfer dispatch position packet should keep leading zero field");
    BAHAMUT_REQUIRE((positionPacket != nullptr && ReadUInt32At(*positionPacket, 4) == 0xFFFFFFFF), "transfer dispatch should write later-spawn actor-id field");
    BAHAMUT_REQUIRE((positionPacket != nullptr && ReadUInt16At(*positionPacket, 0x24) == bahamut::protocol::map::kSetActorPositionSpawnTypeWarp2), "transfer dispatch should write transfer spawn type into SetActorPosition");
    BAHAMUT_REQUIRE((positionPacket != nullptr && ReadUInt16At(*positionPacket, 0x26) == 1), "transfer dispatch should set zoning-player flag");
}

TEST_CASE("Zone-in dispatch scales the player speed bands", "[map][zone-in-dispatch]")
{
    bahamut::map::MapSession session              = MakeSession();
    session.speedProfile                          = bahamut::map::kMountedPlayerSpeedProfile;
    session.speedMultiplier                       = 2.0F;
    bahamut::map::ZoneRegistry       zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneInPlan         zoneInPlan   = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(zoneInPlan);
    bahamut::map::ZoneInDispatchPacketPlan packetPlan =
        bahamut::map::BuildZoneInDispatchPackets(
            dispatchPlan.intents,
            zoneRegistry,
            &*session.character,
            nullptr,
            0,
            nullptr);
    const bahamut::protocol::SubPacket* speedPacket =
        FindPlayerSpawnPacket(packetPlan, bahamut::protocol::MapServerOpcode::SetActorSpeed);

    bahamut::map::MapSession defaultSession = MakeSession();
    bahamut::map::ZoneInPlan defaultZoneInPlan =
        bahamut::map::PlanLoginZoneIn(defaultSession, zoneRegistry);
    bahamut::map::ZoneInDispatchPlan defaultDispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(defaultZoneInPlan);
    bahamut::map::ZoneInDispatchPacketPlan defaultPacketPlan =
        bahamut::map::BuildZoneInDispatchPackets(
            defaultDispatchPlan.intents,
            zoneRegistry,
            &*defaultSession.character,
            nullptr,
            0,
            nullptr);
    const bahamut::protocol::SubPacket* defaultSpeedPacket =
        FindPlayerSpawnPacket(defaultPacketPlan, bahamut::protocol::MapServerOpcode::SetActorSpeed);

    BAHAMUT_REQUIRE(packetPlan.Succeeded(), "scaled zone-in dispatch should succeed");
    BAHAMUT_REQUIRE((speedPacket != nullptr), "scaled zone-in should expand the player speed entry");
    BAHAMUT_REQUIRE((speedPacket != nullptr && ReadFloat32At(*speedPacket, 0x08) == bahamut::map::kMountedPlayerSpeedProfile.walk * 2.0F), "2x mounted zone-in should scale the walk band");
    BAHAMUT_REQUIRE((speedPacket != nullptr && ReadFloat32At(*speedPacket, 0x10) == bahamut::map::kMountedPlayerSpeedProfile.run * 2.0F), "2x mounted zone-in should scale the run band");
    BAHAMUT_REQUIRE((speedPacket != nullptr && ReadFloat32At(*speedPacket, 0x18) == bahamut::map::kMountedPlayerSpeedProfile.active * 2.0F), "2x mounted zone-in should scale the active band");
    BAHAMUT_REQUIRE((speedPacket != nullptr && ReadUInt32At(*speedPacket, 0x80) == 4), "scaled zone-in speed packet should keep the four-band count");
    BAHAMUT_REQUIRE(defaultPacketPlan.Succeeded(), "default zone-in dispatch should succeed");
    BAHAMUT_REQUIRE((defaultSpeedPacket != nullptr && ReadFloat32At(*defaultSpeedPacket, 0x00) == 0.0F), "default zone-in should keep literal stop 0");
    BAHAMUT_REQUIRE((defaultSpeedPacket != nullptr && ReadFloat32At(*defaultSpeedPacket, 0x08) == 2.0F), "default zone-in should keep literal walk 2");
    BAHAMUT_REQUIRE((defaultSpeedPacket != nullptr && ReadFloat32At(*defaultSpeedPacket, 0x10) == 5.0F), "default zone-in should keep literal run 5");
    BAHAMUT_REQUIRE((defaultSpeedPacket != nullptr && ReadFloat32At(*defaultSpeedPacket, 0x18) == 5.0F), "default zone-in should keep literal active 5");
    BAHAMUT_REQUIRE((defaultSpeedPacket != nullptr && ReadUInt32At(*defaultSpeedPacket, 0x80) == 4), "default zone-in should keep literal four-band count");
}

const bahamut::protocol::SubPacket* FindAreaMasterInstantiatePacket(
    const bahamut::map::ZoneInDispatchPacketPlan& packetPlan,
    std::uint32_t                                 zoneId)
{
    for (const bahamut::protocol::SubPacket& packet : packetPlan.clientSends)
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::ActorInstantiate) &&
            packet.header.sourceId == bahamut::map::MakeAreaMasterActorId(zoneId))
        {
            return &packet;
        }
    }

    return nullptr;
}

const bahamut::protocol::SubPacket* FindMusicPacket(
    const bahamut::map::ZoneInDispatchPacketPlan& packetPlan)
{
    for (const bahamut::protocol::SubPacket& packet : packetPlan.clientSends)
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetMusic))
        {
            return &packet;
        }
    }

    return nullptr;
}

bahamut::map::MapSession MakePastAreaTransferSession()
{
    bahamut::map::CharacterCore character = MakeCharacter(230);
    character.currentPrivateArea          = "PrivateAreaMasterPast";
    character.currentPrivateAreaType      = 1;
    character.destinationZoneId           = 230;
    character.destinationSpawnType        = 15;
    return MakeSession(std::move(character));
}

TEST_CASE("Private area transfer uses the private area master bind", "[map][zone-in-dispatch]")
{
    bahamut::map::MapSession              session             = MakePastAreaTransferSession();
    bahamut::map::ZoneRegistry            zoneRegistry        = MakePastTownZoneRegistry();
    bahamut::map::ZonePrivateAreaRegistry privateAreaRegistry = MakePastPrivateAreaRegistry();

    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(
            bahamut::map::PlanTransferZoneIn(session, zoneRegistry));
    bahamut::map::ZoneInDispatchPacketPlan packetPlan =
        bahamut::map::BuildZoneInDispatchPackets(
            dispatchPlan.intents,
            zoneRegistry,
            &*session.character,
            nullptr,
            0,
            &privateAreaRegistry);

    BAHAMUT_REQUIRE(packetPlan.Succeeded(), "private-area transfer dispatch should succeed");

    const bahamut::protocol::SubPacket* areaInstantiate = FindAreaMasterInstantiatePacket(packetPlan, 230);
    BAHAMUT_REQUIRE(areaInstantiate != nullptr, "private-area transfer should spawn an area master ActorInstantiate");

    constexpr std::size_t kActorInstantiateClassNameOffset  = 0x24;
    constexpr std::size_t kActorInstantiateInitParamsOffset = 0x44;
    constexpr std::size_t kActorInstantiateNameLimit        = 0x20;

    std::vector<std::uint8_t> expectedParams;
    AppendBytes(expectedParams, EncodeLuaString("/Area/PrivateArea/PrivateAreaMasterPast"));
    AppendBytes(expectedParams, EncodeLuaBool(false));
    AppendBytes(expectedParams, EncodeLuaBool(true));
    AppendBytes(expectedParams, EncodeLuaString("sea0Town01a"));
    AppendBytes(expectedParams, EncodeLuaString("PrivateAreaMasterPast"));
    AppendBytes(expectedParams, EncodeLuaInt32(1));
    AppendBytes(expectedParams, EncodeLuaByte(1));
    AppendBytes(expectedParams, EncodeLuaBool(true));
    AppendBytes(expectedParams, EncodeLuaBool(false));
    for (int falseCount = 0; falseCount < 6; ++falseCount)
    {
        AppendBytes(expectedParams, EncodeLuaBool(false));
    }
    expectedParams.push_back(0x0F);

    const std::vector<std::uint8_t>& payload     = areaInstantiate->payload;
    bool                             paramsMatch = payload.size() >= kActorInstantiateInitParamsOffset + expectedParams.size();
    for (std::size_t index = 0; paramsMatch && index < expectedParams.size(); ++index)
    {
        if (payload[kActorInstantiateInitParamsOffset + index] != expectedParams[index])
        {
            paramsMatch = false;
        }
    }

    BAHAMUT_REQUIRE(ReadAsciiAt(payload, kActorInstantiateClassNameOffset, kActorInstantiateNameLimit) == "PrivateAreaMasterPast", "private-area area master should use the PA class name on the wire");
    BAHAMUT_REQUIRE(paramsMatch, "private-area area master init params should match the private bind shape");
}

TEST_CASE("Private area transfer without a registry keeps the public bind", "[map][zone-in-dispatch]")
{
    constexpr std::size_t kActorInstantiateClassNameOffset  = 0x24;
    constexpr std::size_t kActorInstantiateInitParamsOffset = 0x44;
    constexpr std::size_t kActorInstantiateNameLimit        = 0x20;

    std::vector<std::uint8_t> expectedPublicParams;
    AppendBytes(expectedPublicParams, EncodeLuaString("/Area/Zone/ZoneMasterSeaS0"));
    AppendBytes(expectedPublicParams, EncodeLuaBool(false));
    AppendBytes(expectedPublicParams, EncodeLuaBool(true));
    AppendBytes(expectedPublicParams, EncodeLuaString("sea0Town01a"));
    AppendBytes(expectedPublicParams, EncodeLuaString(""));
    AppendBytes(expectedPublicParams, EncodeLuaInt32(-1));
    AppendBytes(expectedPublicParams, EncodeLuaByte(1));
    AppendBytes(expectedPublicParams, EncodeLuaBool(true));
    AppendBytes(expectedPublicParams, EncodeLuaBool(false));
    AppendBytes(expectedPublicParams, EncodeLuaBool(false));
    AppendBytes(expectedPublicParams, EncodeLuaBool(false));
    AppendBytes(expectedPublicParams, EncodeLuaBool(false));
    AppendBytes(expectedPublicParams, EncodeLuaBool(true));
    AppendBytes(expectedPublicParams, EncodeLuaBool(false));
    AppendBytes(expectedPublicParams, EncodeLuaBool(false));
    expectedPublicParams.push_back(0x0F);

    auto CheckPublicBind = [&](const bahamut::map::ZoneInDispatchPacketPlan& packetPlan,
                               std::string_view                              label) -> void
    {
        BAHAMUT_REQUIRE(packetPlan.Succeeded(), label);

        const bahamut::protocol::SubPacket* areaInstantiate = FindAreaMasterInstantiatePacket(packetPlan, 230);
        BAHAMUT_REQUIRE(areaInstantiate != nullptr, label);

        const std::vector<std::uint8_t>& payload     = areaInstantiate->payload;
        bool                             paramsMatch = payload.size() >= kActorInstantiateInitParamsOffset + expectedPublicParams.size();
        for (std::size_t index = 0; paramsMatch && index < expectedPublicParams.size(); ++index)
        {
            if (payload[kActorInstantiateInitParamsOffset + index] != expectedPublicParams[index])
            {
                paramsMatch = false;
            }
        }

        BAHAMUT_REQUIRE(ReadAsciiAt(payload, kActorInstantiateClassNameOffset, kActorInstantiateNameLimit) == "ZoneMasterSeaS0", label);
        BAHAMUT_REQUIRE(paramsMatch, label);
    };

    bahamut::map::MapSession         noRegistrySession = MakePastAreaTransferSession();
    bahamut::map::ZoneRegistry       zoneRegistry      = MakePastTownZoneRegistry();
    bahamut::map::ZoneInDispatchPlan noRegistryDispatch =
        bahamut::map::BuildZoneInDispatchPlan(
            bahamut::map::PlanTransferZoneIn(noRegistrySession, zoneRegistry));
    bahamut::map::ZoneInDispatchPacketPlan noRegistryPacketPlan =
        bahamut::map::BuildZoneInDispatchPackets(
            noRegistryDispatch.intents,
            zoneRegistry,
            &*noRegistrySession.character,
            nullptr,
            0,
            nullptr);

    bahamut::map::MapSession         missSession = MakePastAreaTransferSession();
    bahamut::map::ZoneInDispatchPlan missDispatch =
        bahamut::map::BuildZoneInDispatchPlan(
            bahamut::map::PlanTransferZoneIn(missSession, zoneRegistry));
    bahamut::map::ZonePrivateAreaRegistryBuildResult emptyRegistryResult =
        bahamut::map::BuildZonePrivateAreaRegistry({});
    bahamut::map::ZoneInDispatchPacketPlan missPacketPlan =
        bahamut::map::BuildZoneInDispatchPackets(
            missDispatch.intents,
            zoneRegistry,
            &*missSession.character,
            nullptr,
            0,
            &*emptyRegistryResult.registry);

    CheckPublicBind(noRegistryPacketPlan, "no-registry private-area transfer should keep the public area master bind");
    CheckPublicBind(missPacketPlan, "registry-miss private-area transfer should keep the public area master bind");
}

TEST_CASE("Private area transfer uses the private area day music", "[map][zone-in-dispatch]")
{
    bahamut::map::MapSession              session             = MakePastAreaTransferSession();
    bahamut::map::ZoneRegistry            zoneRegistry        = MakePastTownZoneRegistry();
    bahamut::map::ZonePrivateAreaRegistry privateAreaRegistry = MakePastPrivateAreaRegistry();
    std::uint16_t                         expected            = 40;
    SECTION("private-area track")
    {
    }
    SECTION("mount takes precedence over the private-area track")
    {
        session.character->actorState         = bahamut::protocol::map::kSetActorStateMounted;
        session.character->chocobo.mountState = bahamut::map::kCharacterMountStateChocobo;
        expected                              = 83;
    }

    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(
            bahamut::map::PlanTransferZoneIn(session, zoneRegistry));
    bahamut::map::ZoneInDispatchPacketPlan packetPlan =
        bahamut::map::BuildZoneInDispatchPackets(
            dispatchPlan.intents,
            zoneRegistry,
            &*session.character,
            nullptr,
            0,
            &privateAreaRegistry);

    BAHAMUT_REQUIRE(packetPlan.Succeeded(), "private-area transfer music dispatch should succeed");

    const bahamut::protocol::SubPacket* musicPacket = FindMusicPacket(packetPlan);
    BAHAMUT_REQUIRE(musicPacket != nullptr, "private-area transfer should ship a SetMusic entry");

    const std::optional<std::uint16_t> musicId = ReadUInt16At(*musicPacket, 0);

    BAHAMUT_REQUIRE((musicId.has_value() && *musicId == expected), "private-area transfer should resolve mount then private-area music");
    CHECK(ReadUInt16At(*musicPacket, 2) == bahamut::protocol::map::kSetMusicEffectFadeIn);
}

TEST_CASE("Zone-in dispatch packets reject a missing zone", "[map][zone-in-dispatch]")
{
    bahamut::map::MapSession         session      = MakeSession();
    bahamut::map::ZoneRegistry       zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneInPlan         zoneInPlan   = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(zoneInPlan);
    bahamut::map::ZoneRegistry             emptyZoneRegistry;
    bahamut::map::ZoneInDispatchPacketPlan packetPlan =
        bahamut::map::BuildZoneInDispatchPackets(dispatchPlan.intents, emptyZoneRegistry, nullptr, nullptr, 0, nullptr);

    BAHAMUT_REQUIRE(!packetPlan.Succeeded(), "missing zone packet dispatch should fail");
    BAHAMUT_REQUIRE(packetPlan.error == bahamut::map::ZoneInDispatchError::MissingZone, "missing zone packet dispatch should preserve failure reason");
    BAHAMUT_REQUIRE(packetPlan.clientSends.empty(), "missing zone packet dispatch should not keep partial client sends");
    BAHAMUT_REQUIRE(packetPlan.deferredIntents.empty(), "missing zone packet dispatch should not keep deferred work");
}

TEST_CASE("Login zone-in dispatch expands the known player spawn packets", "[map][zone-in-dispatch]")
{
    bahamut::map::MapSession         session      = MakeSession();
    bahamut::map::ZoneRegistry       zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneInPlan         zoneInPlan   = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(zoneInPlan);
    bahamut::map::AchievementSummary summary;
    summary.latestAchievementIds   = { 101 };
    summary.completedPacketOffsets = { 0 };
    bahamut::map::ZoneInDispatchPacketPlan packetPlan =
        bahamut::map::BuildZoneInDispatchPackets(
            dispatchPlan.intents,
            zoneRegistry,
            &*session.character,
            &summary,
            0,
            nullptr);

    BAHAMUT_REQUIRE(packetPlan.Succeeded(), "login dispatch with character should succeed");
    BAHAMUT_REQUIRE(packetPlan.clientSends.size() == 80, "login dispatch should add known player-spawn, item package, inventory, player-init, and static actor packets");
    BAHAMUT_REQUIRE(packetPlan.runtimeActions.size() == 6, "login dispatch should model known instance, save, and Lua runtime actions");
    BAHAMUT_REQUIRE(packetPlan.deferredIntents.empty(), "login dispatch should fully materialize player packet tails");

    const bahamut::map::ZoneInDispatchIntent* spawnIntent =
        FindIntent(dispatchPlan, bahamut::map::ZoneInDispatchIntentKind::PlayerSpawnPackets);

    const bahamut::protocol::SubPacket& addActor              = packetPlan.clientSends[5];
    const bahamut::protocol::SubPacket& commandForced         = packetPlan.clientSends[6];
    const bahamut::protocol::SubPacket& macroRequest          = packetPlan.clientSends[13];
    const bahamut::protocol::SubPacket& speed                 = packetPlan.clientSends[14];
    const bahamut::protocol::SubPacket& position              = packetPlan.clientSends[15];
    const bahamut::protocol::SubPacket& appearance            = packetPlan.clientSends[16];
    const bahamut::protocol::SubPacket& name                  = packetPlan.clientSends[17];
    const bahamut::protocol::SubPacket& unknown0xF            = packetPlan.clientSends[18];
    const bahamut::protocol::SubPacket& state                 = packetPlan.clientSends[19];
    const bahamut::protocol::SubPacket& subStat               = packetPlan.clientSends[20];
    const bahamut::protocol::SubPacket& initStatus            = packetPlan.clientSends[21];
    const bahamut::protocol::SubPacket& actorIcon             = packetPlan.clientSends[22];
    const bahamut::protocol::SubPacket& zoning                = packetPlan.clientSends[23];
    const bahamut::protocol::SubPacket& specialEventWork      = packetPlan.clientSends[24];
    const bahamut::protocol::SubPacket& achievementPoints     = packetPlan.clientSends[25];
    const bahamut::protocol::SubPacket& latestAchievements    = packetPlan.clientSends[26];
    const bahamut::protocol::SubPacket& completedAchievements = packetPlan.clientSends[27];
    const bahamut::protocol::SubPacket& actorInstantiate      = packetPlan.clientSends[28];
    const bahamut::protocol::SubPacket& inventoryBegin        = packetPlan.clientSends[29];
    const bahamut::protocol::SubPacket& normalPackageBegin    = packetPlan.clientSends[30];
    const bahamut::protocol::SubPacket& normalPackageEnd      = packetPlan.clientSends[31];
    const bahamut::protocol::SubPacket& currencyPackageBegin  = packetPlan.clientSends[32];
    const bahamut::protocol::SubPacket& equipmentBegin        = packetPlan.clientSends[42];
    const bahamut::protocol::SubPacket& equipmentEnd          = packetPlan.clientSends[43];
    const bahamut::protocol::SubPacket& inventoryEnd          = packetPlan.clientSends[44];

    BAHAMUT_REQUIRE(HasOpcode(addActor, bahamut::protocol::MapServerOpcode::AddActor), "expanded add-actor entry should carry an AddActor packet");
    BAHAMUT_REQUIRE(HasOpcode(commandForced, bahamut::protocol::MapServerOpcode::Unknown0x132), "first command-palette entry should carry 0x132");
    BAHAMUT_REQUIRE(HasOpcode(macroRequest, bahamut::protocol::MapServerOpcode::Unknown0x132), "final command-palette entry should carry 0x132");
    BAHAMUT_REQUIRE(HasOpcode(speed, bahamut::protocol::MapServerOpcode::SetActorSpeed), "expanded player-spawn should include SetActorSpeed");
    BAHAMUT_REQUIRE(HasOpcode(position, bahamut::protocol::MapServerOpcode::SetActorPosition), "expanded player-spawn should include SetActorPosition");
    BAHAMUT_REQUIRE((spawnIntent != nullptr && spawnIntent->isFirstSelfSpawn), "login dispatch should mark player spawn as the first self spawn");
    BAHAMUT_REQUIRE(ReadUInt32At(position, 4) == 0xFFFFFFFF, "login dispatch should write the self actor-id sentinel");
    BAHAMUT_REQUIRE(ReadUInt16At(position, 0x24) == bahamut::protocol::map::kSetActorPositionSpawnTypePlayerWake, "login dispatch should force first-spawn wake type");
    BAHAMUT_REQUIRE(ReadUInt16At(position, 0x26) == 1, "login dispatch should set first-spawn zoning-player flag");
    BAHAMUT_REQUIRE(HasOpcode(appearance, bahamut::protocol::MapServerOpcode::SetActorAppearance), "appearance entry should carry SetActorAppearance");
    BAHAMUT_REQUIRE(HasOpcode(name, bahamut::protocol::MapServerOpcode::SetDisplayName), "expanded player-spawn should include SetDisplayName");
    BAHAMUT_REQUIRE(HasOpcode(unknown0xF, bahamut::protocol::MapServerOpcode::Unknown0xF), "expanded player-spawn should include 0xF packet");
    BAHAMUT_REQUIRE(HasOpcode(state, bahamut::protocol::MapServerOpcode::SetActorState), "expanded player-spawn should include SetActorState");
    BAHAMUT_REQUIRE(HasOpcode(subStat, bahamut::protocol::MapServerOpcode::SetActorSubStat), "expanded player-spawn should include SetActorSubStat");
    BAHAMUT_REQUIRE(HasOpcode(initStatus, bahamut::protocol::MapServerOpcode::SetActorStatusAll), "init status entry should carry SetActorStatusAll");
    BAHAMUT_REQUIRE(HasOpcode(actorIcon, bahamut::protocol::MapServerOpcode::SetActorIcon), "expanded player-spawn should include ChangeActorExtraStat");
    BAHAMUT_REQUIRE(HasOpcode(zoning, bahamut::protocol::MapServerOpcode::ChangeShadowActorFlag), "expanded player-spawn should include player zoning clear");
    BAHAMUT_REQUIRE(HasOpcode(specialEventWork, bahamut::protocol::MapServerOpcode::SetSpecialEventWork), "expanded player-spawn should carry SetSpecialEventWork");
    BAHAMUT_REQUIRE(HasOpcode(achievementPoints, bahamut::protocol::MapServerOpcode::SetAchievementPoints), "expanded player-spawn should carry SetAchievementPoints");
    BAHAMUT_REQUIRE(HasOpcode(latestAchievements, bahamut::protocol::MapServerOpcode::SetLatestAchievements), "expanded player-spawn should carry SetLatestAchievements");
    BAHAMUT_REQUIRE(HasOpcode(completedAchievements, bahamut::protocol::MapServerOpcode::SetCompletedAchievements), "expanded player-spawn should carry SetCompletedAchievements");
    BAHAMUT_REQUIRE(HasOpcode(actorInstantiate, bahamut::protocol::MapServerOpcode::ActorInstantiate), "expanded player-spawn should carry ActorInstantiate");
    BAHAMUT_REQUIRE(HasOpcode(inventoryBegin, bahamut::protocol::MapServerOpcode::InventoryBeginChange), "expanded dispatch should materialize inventory begin");
    BAHAMUT_REQUIRE(HasOpcode(normalPackageBegin, bahamut::protocol::MapServerOpcode::InventorySetBegin), "normal package begin should carry InventorySetBegin");
    BAHAMUT_REQUIRE(ReadUInt16At(normalPackageBegin, kInventorySetBeginPackageIdOffset) == bahamut::map::kCharacterItemPackageNormal, "normal package should preserve package id");
    BAHAMUT_REQUIRE(HasOpcode(normalPackageEnd, bahamut::protocol::MapServerOpcode::InventorySetEnd), "normal package end should carry InventorySetEnd");
    BAHAMUT_REQUIRE(HasOpcode(currencyPackageBegin, bahamut::protocol::MapServerOpcode::InventorySetBegin), "currency package should begin with InventorySetBegin");
    BAHAMUT_REQUIRE(ReadUInt16At(currencyPackageBegin, kInventorySetBeginPackageIdOffset) == bahamut::map::kCharacterItemPackageCurrencyCrystals, "item package dispatch should preserve send order");
    BAHAMUT_REQUIRE(HasOpcode(equipmentBegin, bahamut::protocol::MapServerOpcode::InventorySetBegin), "equipment update begin should carry InventorySetBegin");
    BAHAMUT_REQUIRE(HasOpcode(equipmentEnd, bahamut::protocol::MapServerOpcode::InventorySetEnd), "equipment update end should carry InventorySetEnd");
    BAHAMUT_REQUIRE(HasOpcode(inventoryEnd, bahamut::protocol::MapServerOpcode::InventoryEndChange), "expanded dispatch should materialize inventory end");
}

TEST_CASE("Login zone-in dispatch sends Calamity event work", "[map][zone-in-dispatch]")
{
    const bahamut::map::MapSettings prior    = bahamut::map::ActiveMapSettings();
    bahamut::map::MapSettings       settings = prior;
    settings.calamityMode                    = true;
    bahamut::map::SetActiveMapSettings(settings);

    bahamut::map::MapSession   session      = MakeSession(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    const auto                 plan =
        bahamut::map::BuildZoneInDispatchPlan(bahamut::map::PlanLoginZoneIn(session, zoneRegistry));
    const auto packets = bahamut::map::BuildZoneInDispatchPackets(
        plan.intents, zoneRegistry, &*session.character, nullptr, 0, nullptr);
    bahamut::map::SetActiveMapSettings(prior);

    std::vector<std::uint16_t> work;
    for (const auto& packet : packets.clientSends)
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetSpecialEventWork))
        {
            work.push_back(ReadUInt16At(packet, 2).value_or(0));
        }
    }
    CHECK(work == std::vector<std::uint16_t>{ 20U });
}

TEST_CASE("Login zone-in dispatch projects hydrated profile packets in order", "[map][zone-in-dispatch]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.gcCurrent                   = 1;
    character.gcRankLimsa                 = 2;
    character.gcRankGridania              = 3;
    character.gcRankUldah                 = 4;
    character.currentTitle                = 99;
    character.achievementPoints           = 1234;
    character.chocobo.hasChocobo          = true;
    character.chocobo.hasGoobbue          = true;
    character.chocobo.chocoboAppearance   = 7;
    character.chocobo.chocoboName         = "Boko";
    character.chocobo.mountState          = bahamut::map::kCharacterMountStateChocobo;
    character.chocobo.rentalExpireTime    = 0x12345678;
    character.chocobo.rentalMinLeft       = 9;

    bahamut::map::AchievementSummary summary;
    summary.latestAchievementIds   = { 101 };
    summary.completedPacketOffsets = { 0 };

    bahamut::map::MapSession         session      = MakeSession(std::move(character));
    bahamut::map::ZoneRegistry       zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneInPlan         zoneInPlan   = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(zoneInPlan);
    bahamut::map::ZoneInDispatchPacketPlan packetPlan =
        bahamut::map::BuildZoneInDispatchPackets(
            dispatchPlan.intents,
            zoneRegistry,
            &*session.character,
            &summary,
            0,
            nullptr);

    BAHAMUT_REQUIRE(packetPlan.Succeeded(), "profile dispatch should succeed");
    BAHAMUT_REQUIRE(packetPlan.clientSends.size() == 86, "profile dispatch should add sourced player profile packets");

    const std::vector<bahamut::protocol::MapServerOpcode> expectedOpcodes = {
        bahamut::protocol::MapServerOpcode::SetGrandCompany,
        bahamut::protocol::MapServerOpcode::SetPlayerTitle,
        bahamut::protocol::MapServerOpcode::SetSpecialEventWork,
        bahamut::protocol::MapServerOpcode::SetChocoboName,
        bahamut::protocol::MapServerOpcode::SetHasChocobo,
        bahamut::protocol::MapServerOpcode::VehicleGrade,
        bahamut::protocol::MapServerOpcode::SetAchievementPoints,
        bahamut::protocol::MapServerOpcode::SetLatestAchievements,
        bahamut::protocol::MapServerOpcode::SetCompletedAchievements,
        bahamut::protocol::MapServerOpcode::ChocoboGrade
    };

    std::vector<const bahamut::protocol::SubPacket*> packets;
    for (const bahamut::protocol::SubPacket& packet : packetPlan.clientSends)
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::InventoryBeginChange))
        {
            break;
        }

        for (bahamut::protocol::MapServerOpcode opcode : expectedOpcodes)
        {
            if (HasOpcode(packet, opcode))
            {
                packets.push_back(&packet);
                break;
            }
        }
    }

    bool profileOrderMatches = packets.size() == expectedOpcodes.size();
    for (std::size_t index = 0; profileOrderMatches && index < packets.size(); ++index)
    {
        profileOrderMatches = HasOpcode(*packets[index], expectedOpcodes[index]);
    }

    BAHAMUT_REQUIRE(profileOrderMatches, "profile dispatch should preserve CreatePlayerRelatedPackets order");
    BAHAMUT_REQUIRE(packets.size() == expectedOpcodes.size(), "profile dispatch should collect all sourced profile packets");

    BAHAMUT_REQUIRE(HasOpcode(*packets[0], bahamut::protocol::MapServerOpcode::SetGrandCompany), "profile dispatch should send SetGrandCompany");
    BAHAMUT_REQUIRE((packets[0]->payload[0] == 1 && packets[0]->payload[1] == 2 && packets[0]->payload[2] == 3 && packets[0]->payload[3] == 4), "profile dispatch should write Grand Company fields");
    BAHAMUT_REQUIRE(HasOpcode(*packets[1], bahamut::protocol::MapServerOpcode::SetPlayerTitle), "profile dispatch should send SetPlayerTitle");
    BAHAMUT_REQUIRE((ReadUInt64Payload(*packets[1]).has_value() && *ReadUInt64Payload(*packets[1]) == 99), "profile dispatch should write selected title");
    BAHAMUT_REQUIRE(HasOpcode(*packets[3], bahamut::protocol::MapServerOpcode::SetChocoboName), "profile dispatch should send SetChocoboName");
    BAHAMUT_REQUIRE(ReadAsciiAt(packets[3]->payload, 0, 16) == "Boko", "profile dispatch should write chocobo name");
    BAHAMUT_REQUIRE(HasOpcode(*packets[4], bahamut::protocol::MapServerOpcode::SetHasChocobo), "profile dispatch should send SetHasChocobo");
    BAHAMUT_REQUIRE((ReadUInt8Payload(*packets[4]).has_value() && *ReadUInt8Payload(*packets[4]) == 1), "profile dispatch should write chocobo ownership");
    BAHAMUT_REQUIRE(HasOpcode(*packets[5], bahamut::protocol::MapServerOpcode::VehicleGrade), "profile dispatch should send SetHasGoobbue");
    BAHAMUT_REQUIRE((ReadUInt8Payload(*packets[5]).has_value() && *ReadUInt8Payload(*packets[5]) == 1), "profile dispatch should write goobbue ownership");
    BAHAMUT_REQUIRE(HasOpcode(*packets[6], bahamut::protocol::MapServerOpcode::SetAchievementPoints), "profile dispatch should send SetAchievementPoints");
    BAHAMUT_REQUIRE((ReadUInt64Payload(*packets[6]).has_value() && *ReadUInt64Payload(*packets[6]) == 1234), "profile dispatch should write achievement points");
    BAHAMUT_REQUIRE(HasOpcode(*packets[7], bahamut::protocol::MapServerOpcode::SetLatestAchievements), "profile dispatch should send SetLatestAchievements");
    BAHAMUT_REQUIRE((ReadUInt32At(*packets[7], 0).has_value() && *ReadUInt32At(*packets[7], 0) == 101), "profile dispatch should write latest achievement summary");
    BAHAMUT_REQUIRE(HasOpcode(*packets[8], bahamut::protocol::MapServerOpcode::SetCompletedAchievements), "profile dispatch should send SetCompletedAchievements");
    BAHAMUT_REQUIRE(packets[8]->payload[0] == 0x80, "profile dispatch should write completed achievement flags");
    BAHAMUT_REQUIRE(HasOpcode(*packets[9], bahamut::protocol::MapServerOpcode::ChocoboGrade), "profile dispatch should send SetCurrentMountChocobo");
    BAHAMUT_REQUIRE((ReadUInt32At(*packets[9], 0).has_value() && *ReadUInt32At(*packets[9], 0) == 0x12345678), "profile dispatch should write mount rental expiry");
    BAHAMUT_REQUIRE((packets[9]->payload[4] == 9 && packets[9]->payload[5] == 0), "profile dispatch should write mount rental minutes with grade 0");
}

TEST_CASE("Login zone-in dispatch expands the loaded item packages", "[map][zone-in-dispatch]")
{
    bahamut::map::MapSession session = MakeSession();
    session.character->itemPackages[0].items.push_back(MakeInventoryItem());
    bahamut::map::ZoneRegistry       zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneInPlan         zoneInPlan   = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(zoneInPlan);
    bahamut::map::AchievementSummary summary;
    summary.latestAchievementIds   = { 101 };
    summary.completedPacketOffsets = { 0 };
    bahamut::map::ZoneInDispatchPacketPlan packetPlan =
        bahamut::map::BuildZoneInDispatchPackets(
            dispatchPlan.intents,
            zoneRegistry,
            &*session.character,
            &summary,
            0,
            nullptr);

    BAHAMUT_REQUIRE(packetPlan.Succeeded(), "loaded item package dispatch should succeed");
    BAHAMUT_REQUIRE(packetPlan.clientSends.size() == 81, "loaded item package dispatch should include one list packet, player init, and static actors");
    BAHAMUT_REQUIRE(packetPlan.runtimeActions.size() == 6, "loaded item package dispatch should model runtime tail actions");
    BAHAMUT_REQUIRE(packetPlan.deferredIntents.empty(), "loaded item package dispatch should not defer item packages");

    const bahamut::protocol::SubPacket& normalPackageBegin = packetPlan.clientSends[30];
    const bahamut::protocol::SubPacket& normalPackageList  = packetPlan.clientSends[31];
    const bahamut::protocol::SubPacket& normalPackageEnd   = packetPlan.clientSends[32];
    const bahamut::protocol::SubPacket& nextPackageBegin   = packetPlan.clientSends[33];
    const bahamut::protocol::SubPacket& inventoryEnd       = packetPlan.clientSends[45];

    BAHAMUT_REQUIRE(HasOpcode(normalPackageBegin, bahamut::protocol::MapServerOpcode::InventorySetBegin), "loaded normal package should begin with set envelope");
    BAHAMUT_REQUIRE(HasOpcode(normalPackageList, bahamut::protocol::MapServerOpcode::InventoryListX01), "loaded normal package should carry InventoryListX01");
    BAHAMUT_REQUIRE(HasOpcode(normalPackageEnd, bahamut::protocol::MapServerOpcode::InventorySetEnd), "loaded normal package should end with set envelope");
    BAHAMUT_REQUIRE(ReadUInt16At(nextPackageBegin, kInventorySetBeginPackageIdOffset) == bahamut::map::kCharacterItemPackageCurrencyCrystals, "loaded item packages should continue in dispatch order");
    BAHAMUT_REQUIRE(HasOpcode(inventoryEnd, bahamut::protocol::MapServerOpcode::InventoryEndChange), "loaded item packages should finish before inventory end");
}

TEST_CASE("Login zone-in dispatch adds inn player packets for inn zones", "[map][zone-in-dispatch]")
{
    bahamut::map::MapSession session              = MakeSession();
    session.character->completedQuests            = { 110001, 112048 };
    bahamut::map::ZoneRegistry       zoneRegistry = MakeInnZoneRegistry();
    bahamut::map::ZoneInPlan         zoneInPlan   = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(zoneInPlan);
    bahamut::map::AchievementSummary summary;
    summary.latestAchievementIds   = { 101 };
    summary.completedPacketOffsets = { 0 };
    bahamut::map::ZoneInDispatchPacketPlan packetPlan =
        bahamut::map::BuildZoneInDispatchPackets(
            dispatchPlan.intents,
            zoneRegistry,
            &*session.character,
            &summary,
            0,
            nullptr);

    BAHAMUT_REQUIRE(packetPlan.Succeeded(), "inn zone dispatch should succeed");
    BAHAMUT_REQUIRE(packetPlan.clientSends.size() == 82, "inn zone dispatch should add cutscene and dream packets");
    BAHAMUT_REQUIRE(packetPlan.deferredIntents.empty(), "inn zone dispatch should fully materialize player packet tails");

    const bahamut::protocol::SubPacket* cutsceneBook =
        FindPlayerSpawnPacket(packetPlan, bahamut::protocol::MapServerOpcode::SetCutsceneBook);
    const bahamut::protocol::SubPacket* playerDream =
        FindPlayerSpawnPacket(packetPlan, bahamut::protocol::MapServerOpcode::SetPlayerDream);

    const bool foundCutsceneBook =
        cutsceneBook != nullptr &&
        cutsceneBook->payload[0] == 0 && cutsceneBook->payload[1] == 0 &&
        cutsceneBook->payload[2] == 0 && cutsceneBook->payload[3] == 0 &&
        cutsceneBook->payload[8] == 0 && cutsceneBook->payload[9] == 0x01 &&
        cutsceneBook->payload[10] == 0 && cutsceneBook->payload[264] == 0x80;
    const bool foundPlayerDream =
        playerDream != nullptr && playerDream->payload[0] == 0x16 && playerDream->payload[1] == 3;

    BAHAMUT_REQUIRE(foundCutsceneBook, "inn zone dispatch should include SetCutsceneBook from player spawn");
    BAHAMUT_REQUIRE(foundPlayerDream, "inn zone dispatch should include SetPlayerDream from player spawn");
}

TEST_CASE("Login zone-in dispatch expands the loaded equipment", "[map][zone-in-dispatch]")
{
    bahamut::map::MapSession session = MakeSession();
    session.character->activeEquipment.entries.push_back(MakeEquipmentEntry(10, 3));
    bahamut::map::ZoneRegistry       zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneInPlan         zoneInPlan   = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(zoneInPlan);
    bahamut::map::AchievementSummary summary;
    summary.latestAchievementIds   = { 101 };
    summary.completedPacketOffsets = { 0 };
    bahamut::map::ZoneInDispatchPacketPlan packetPlan =
        bahamut::map::BuildZoneInDispatchPackets(
            dispatchPlan.intents,
            zoneRegistry,
            &*session.character,
            &summary,
            0,
            nullptr);

    BAHAMUT_REQUIRE(packetPlan.Succeeded(), "loaded equipment dispatch should succeed");
    BAHAMUT_REQUIRE(packetPlan.clientSends.size() == 81, "loaded equipment dispatch should include one linked item packet, player init, and static actors");
    BAHAMUT_REQUIRE(packetPlan.runtimeActions.size() == 6, "loaded equipment dispatch should model runtime tail actions");
    BAHAMUT_REQUIRE(packetPlan.deferredIntents.empty(), "loaded equipment dispatch should not defer equipment");

    const bahamut::protocol::SubPacket& equipmentBegin = packetPlan.clientSends[42];
    const bahamut::protocol::SubPacket& equipmentList  = packetPlan.clientSends[43];
    const bahamut::protocol::SubPacket& equipmentEnd   = packetPlan.clientSends[44];
    const bahamut::protocol::SubPacket& inventoryEnd   = packetPlan.clientSends[45];

    BAHAMUT_REQUIRE(HasOpcode(equipmentBegin, bahamut::protocol::MapServerOpcode::InventorySetBegin), "loaded equipment should begin with set envelope");
    BAHAMUT_REQUIRE(HasOpcode(equipmentList, bahamut::protocol::MapServerOpcode::LinkedItemListX01), "loaded equipment should carry LinkedItemListX01");
    BAHAMUT_REQUIRE(HasOpcode(equipmentEnd, bahamut::protocol::MapServerOpcode::InventorySetEnd), "loaded equipment should end with set envelope");
    BAHAMUT_REQUIRE(HasOpcode(inventoryEnd, bahamut::protocol::MapServerOpcode::InventoryEndChange), "loaded equipment should finish before inventory end");
}

TEST_CASE("Login zone-in dispatch expands the system actor spawns", "[map][zone-in-dispatch]")
{
    constexpr std::size_t kActorInstantiateObjectNameOffset = 0x04;
    constexpr std::size_t kActorInstantiateClassNameOffset  = 0x24;
    constexpr std::size_t kActorInstantiateInitParamsOffset = 0x44;
    constexpr std::size_t kActorInstantiateNameLimit        = 0x20;

    bahamut::map::MapSession         session      = MakeSession();
    bahamut::map::ZoneRegistry       zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneInPlan         zoneInPlan   = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(zoneInPlan);
    bahamut::map::AchievementSummary summary;
    summary.latestAchievementIds   = { 101 };
    summary.completedPacketOffsets = { 0 };
    bahamut::map::ZoneInDispatchPacketPlan packetPlan =
        bahamut::map::BuildZoneInDispatchPackets(
            dispatchPlan.intents,
            zoneRegistry,
            &*session.character,
            &summary,
            0,
            nullptr);

    BAHAMUT_REQUIRE(packetPlan.Succeeded(), "system actor dispatch should succeed");
    BAHAMUT_REQUIRE(packetPlan.clientSends.size() == 80, "system actor dispatch should expand static actor entries");

    const bahamut::protocol::SubPacket& areaAdd          = packetPlan.clientSends[59];
    const bahamut::protocol::SubPacket& areaInstantiate  = packetPlan.clientSends[65];
    const bahamut::protocol::SubPacket& debugAdd         = packetPlan.clientSends[66];
    const bahamut::protocol::SubPacket& debugInstantiate = packetPlan.clientSends[72];
    const bahamut::protocol::SubPacket& worldAdd         = packetPlan.clientSends[73];
    const bahamut::protocol::SubPacket& worldInstantiate = packetPlan.clientSends[79];

    std::string areaActorName = bahamut::map::BuildAreaMasterActorName(23001);

    BAHAMUT_REQUIRE(HasOpcode(areaAdd, bahamut::protocol::MapServerOpcode::AddActor), "area master should carry AddActor");
    BAHAMUT_REQUIRE(areaAdd.header.sourceId == bahamut::map::MakeAreaMasterActorId(23001), "area master should use the encoded zone controller id");
    BAHAMUT_REQUIRE(areaAdd.payload[0] == 0, "area master AddActor should use static actor value");
    BAHAMUT_REQUIRE(HasOpcode(areaInstantiate, bahamut::protocol::MapServerOpcode::ActorInstantiate), "area master should carry ActorInstantiate");
    BAHAMUT_REQUIRE(areaInstantiate.header.sourceId == bahamut::map::MakeAreaMasterActorId(23001), "area master should finish with its own ActorInstantiate");
    BAHAMUT_REQUIRE(ReadAsciiAt(areaInstantiate.payload, kActorInstantiateObjectNameOffset, kActorInstantiateNameLimit) == areaActorName, "area master should preserve actor name");
    BAHAMUT_REQUIRE(ReadAsciiAt(areaInstantiate.payload, kActorInstantiateClassNameOffset, kActorInstantiateNameLimit) == "ZoneMasterSeaS0", "area master should use zone class name");
    BAHAMUT_REQUIRE(areaInstantiate.payload[kActorInstantiateInitParamsOffset] == 0x02, "area master script bind should start with string param");
    BAHAMUT_REQUIRE(ReadAsciiAt(areaInstantiate.payload, kActorInstantiateInitParamsOffset + 1, 0x40) == "/Area/Zone/ZoneMasterSeaS0", "area master script bind should preserve zone class path");
    BAHAMUT_REQUIRE(debugAdd.header.sourceId == bahamut::map::kDebugActorId, "debug actor should preserve actor id");
    BAHAMUT_REQUIRE(HasOpcode(debugAdd, bahamut::protocol::MapServerOpcode::AddActor), "debug actor should begin with AddActor");
    BAHAMUT_REQUIRE(HasOpcode(debugInstantiate, bahamut::protocol::MapServerOpcode::ActorInstantiate), "debug actor should carry ActorInstantiate");
    BAHAMUT_REQUIRE(ReadAsciiAt(debugInstantiate.payload, kActorInstantiateObjectNameOffset, kActorInstantiateNameLimit) == "debug", "debug actor should preserve actor name");
    BAHAMUT_REQUIRE(ReadAsciiAt(debugInstantiate.payload, kActorInstantiateInitParamsOffset + 1, 0x40) == "/System/Debug.prog", "debug actor script bind should preserve script path");
    BAHAMUT_REQUIRE(worldAdd.header.sourceId == bahamut::map::kWorldMasterActorId, "world master should preserve actor id");
    BAHAMUT_REQUIRE(HasOpcode(worldAdd, bahamut::protocol::MapServerOpcode::AddActor), "world master should begin with AddActor");
    BAHAMUT_REQUIRE(HasOpcode(worldInstantiate, bahamut::protocol::MapServerOpcode::ActorInstantiate), "world master should carry ActorInstantiate");
    BAHAMUT_REQUIRE(ReadAsciiAt(worldInstantiate.payload, kActorInstantiateObjectNameOffset, kActorInstantiateNameLimit) == "worldMaster", "world master should preserve actor name");
    BAHAMUT_REQUIRE(ReadAsciiAt(worldInstantiate.payload, kActorInstantiateInitParamsOffset + 1, 0x40) == "/World/WorldMaster_event", "world master script bind should preserve script path");
}

TEST_CASE("Login zone-in dispatch expands the player init properties", "[map][zone-in-dispatch]")
{
    bahamut::map::MapSession         session      = MakeSession();
    bahamut::map::ZoneRegistry       zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneInPlan         zoneInPlan   = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(zoneInPlan);
    bahamut::map::ZoneInDispatchPacketPlan packetPlan =
        bahamut::map::BuildZoneInDispatchPackets(
            dispatchPlan.intents,
            zoneRegistry,
            &*session.character,
            nullptr,
            0,
            nullptr);

    BAHAMUT_REQUIRE(packetPlan.Succeeded(), "player init dispatch should succeed");

    // The dispatch builds the init stream with time 0 and default session facts.
    const bahamut::map::PlayerInitPlan playerInitPlan =
        bahamut::map::BuildInitialPlayerInitPlan(*session.character);
    const std::vector<const bahamut::protocol::SubPacket*> playerInitPackets =
        PlayerInitPackets(packetPlan);
    const std::vector<ExpectedRuntimeAction> expectedRuntimeOrder = {
        { bahamut::map::ZoneInDispatchRuntimeActionKind::SendInstanceUpdate, false },
        { bahamut::map::ZoneInDispatchRuntimeActionKind::SavePlayerPosition, false },
        { bahamut::map::ZoneInDispatchRuntimeActionKind::ClearInstance, false },
        { bahamut::map::ZoneInDispatchRuntimeActionKind::SendInstanceUpdate, true },
        { bahamut::map::ZoneInDispatchRuntimeActionKind::UnlockUpdates, false },
        { bahamut::map::ZoneInDispatchRuntimeActionKind::CallLuaOnZoneIn, false }
    };

    BAHAMUT_REQUIRE(playerInitPlan.Succeeded(), "player init plan should succeed");
    BAHAMUT_REQUIRE(playerInitPackets.size() > 1, "player init dispatch should chunk the continuous /_init stream");
    BAHAMUT_REQUIRE(playerInitPackets.size() == playerInitPlan.entries.size(), "player init dispatch should send every player init entry");
    BAHAMUT_REQUIRE(MatchesRuntimeActionOrder(packetPlan.runtimeActions, expectedRuntimeOrder), "player init dispatch should preserve runtime tail order");

    for (std::size_t index = 0; index < playerInitPackets.size(); ++index)
    {
        const bahamut::map::PlayerInitEntry& entry  = playerInitPlan.entries[index];
        const bahamut::protocol::SubPacket*  packet = playerInitPackets[index];
        BAHAMUT_REQUIRE(packet != nullptr, "player init entry should be present");
        BAHAMUT_REQUIRE((entry.HasPacket() && entry.packet->payload == packet->payload), "player init dispatch should send the player init plan in order");
        BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::SetActorProperty), "player init entries should carry SetActorProperty");
        BAHAMUT_REQUIRE(PayloadContainsString(*packet, ExpectedPlayerInitTarget(entry.kind)), "player init entries should target the expected player init path");
    }

    BAHAMUT_REQUIRE(playerInitPlan.entries.front().kind == bahamut::map::PlayerInitEntryKind::CorePropertyPacket, "player init should begin with core properties");
    BAHAMUT_REQUIRE(HasPlayerInitKind(playerInitPlan.entries, bahamut::map::PlayerInitEntryKind::DefaultCommandPropertyPackets), "player init should arm the starter command slots");
    BAHAMUT_REQUIRE(HasPlayerInitKind(playerInitPlan.entries, bahamut::map::PlayerInitEntryKind::DefaultCommandCategoryPropertyPackets), "player init should include default command categories");
    BAHAMUT_REQUIRE(HasPlayerInitKind(playerInitPlan.entries, bahamut::map::PlayerInitEntryKind::DefaultCommandAcquiredPropertyPackets), "player init should include acquired command properties");
    BAHAMUT_REQUIRE(HasPlayerInitKind(playerInitPlan.entries, bahamut::map::PlayerInitEntryKind::DefaultCommandCompatibilityPropertyPackets), "player init should include command compatibility properties");
    BAHAMUT_REQUIRE(HasPlayerInitUInt32Property(playerInitPackets, "charaWork.depictionJudge", 0xA0F50911U), "player init should include system properties");
    BAHAMUT_REQUIRE(HasPlayerInitKind(playerInitPlan.entries, bahamut::map::PlayerInitEntryKind::CharaStateAtQuicklyForAllPacket), "player init should include chara stateAtQuicklyForAll properties");
    BAHAMUT_REQUIRE(HasPlayerInitKind(playerInitPlan.entries, bahamut::map::PlayerInitEntryKind::PlayerStateAtQuicklyForAllPacket), "player init should include player stateAtQuicklyForAll properties");
    BAHAMUT_REQUIRE(HasPlayerInitKind(playerInitPlan.entries, bahamut::map::PlayerInitEntryKind::BattleParameterPacket), "player init should include battleParameter properties");
}

TEST_CASE("Login zone-in dispatch matches the expected order", "[map][zone-in-dispatch]")
{
    bahamut::map::MapSession   session      = MakeSession();
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneInPlan   zoneInPlan   = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);

    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(zoneInPlan);
    const std::vector<bahamut::map::ZoneInDispatchIntentKind> expectedPrefix = {
        bahamut::map::ZoneInDispatchIntentKind::SetActorIsZoningPacket,
        bahamut::map::ZoneInDispatchIntentKind::SetDalamudPacket,
        bahamut::map::ZoneInDispatchIntentKind::SetMusicPacket,
        bahamut::map::ZoneInDispatchIntentKind::SetWeatherPacket,
        bahamut::map::ZoneInDispatchIntentKind::SetMapPacket,
        bahamut::map::ZoneInDispatchIntentKind::PlayerSpawnPackets,
        bahamut::map::ZoneInDispatchIntentKind::InventoryBeginChangePacket
    };
    const std::vector<std::uint16_t> expectedPackageOrder = {
        bahamut::map::kCharacterItemPackageNormal,
        bahamut::map::kCharacterItemPackageCurrencyCrystals,
        bahamut::map::kCharacterItemPackageKeyItems,
        bahamut::map::kCharacterItemPackageBazaar,
        bahamut::map::kCharacterItemPackageMeldRequest,
        bahamut::map::kCharacterItemPackageLoot
    };

    BAHAMUT_REQUIRE(dispatchPlan.Succeeded(), "login dispatch plan should succeed");
    BAHAMUT_REQUIRE(dispatchPlan.intents.size() == 25, "login dispatch should include all base intents");
    BAHAMUT_REQUIRE(HasIntentPrefix(dispatchPlan, expectedPrefix), "login dispatch should start with SendZoneInPackets order");
    BAHAMUT_REQUIRE(ItemPackageOrder(dispatchPlan) == expectedPackageOrder, "login dispatch should preserve item package send order");
    BAHAMUT_REQUIRE(dispatchPlan.intents[20].kind == bahamut::map::ZoneInDispatchIntentKind::SavePlayerPosition, "login dispatch should save player position after SendZoneInPackets");
    BAHAMUT_REQUIRE(dispatchPlan.intents[21].kind == bahamut::map::ZoneInDispatchIntentKind::ClearInstance, "login dispatch should clear instance after saving player position");
    BAHAMUT_REQUIRE(dispatchPlan.intents.back().kind == bahamut::map::ZoneInDispatchIntentKind::CallLuaOnZoneIn, "login dispatch should end with onZoneIn callback intent");
    BAHAMUT_REQUIRE(dispatchPlan.intents[0].sessionId == 0x100, "login dispatch should preserve session id");
    BAHAMUT_REQUIRE(dispatchPlan.intents[0].actorId == 0x100, "login dispatch should preserve actor id");
    BAHAMUT_REQUIRE(dispatchPlan.intents[0].zoneId == 23001, "login dispatch should preserve zone id");
}

TEST_CASE("Transfer zone-in dispatch includes cleanup packets", "[map][zone-in-dispatch]")
{
    bahamut::map::CharacterCore character   = MakeCharacter();
    character.destinationZoneId             = 24002;
    character.destinationSpawnType          = 3;
    bahamut::map::MapSession   session      = MakeSession(std::move(character));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 24002 });
    bahamut::map::ZoneInPlan   zoneInPlan   = bahamut::map::PlanTransferZoneIn(session, zoneRegistry);

    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(zoneInPlan);
    const std::vector<bahamut::map::ZoneInDispatchIntentKind> expectedPrefix = {
        bahamut::map::ZoneInDispatchIntentKind::Unknown0xE2Packet,
        bahamut::map::ZoneInDispatchIntentKind::SetActorIsZoningPacket
    };

    BAHAMUT_REQUIRE(dispatchPlan.Succeeded(), "transfer dispatch plan should succeed");
    BAHAMUT_REQUIRE(dispatchPlan.intents.size() == 27, "transfer dispatch should add cleanup and keep-list mass delete intents");
    BAHAMUT_REQUIRE(HasIntentPrefix(dispatchPlan, expectedPrefix), "transfer dispatch should start with the _0xE2 cleanup packet, no upfront wipe");
    BAHAMUT_REQUIRE(dispatchPlan.intents[0].argument == 0x2, "transfer dispatch should preserve _0xE2Packet argument");
    BAHAMUT_REQUIRE(dispatchPlan.intents[1].spawnType == 3, "transfer dispatch should preserve spawn type on send intents");
}

TEST_CASE("Transfer zone-in dispatch closes with the mass delete keep list", "[map][zone-in-dispatch]")
{
    bahamut::map::CharacterCore character   = MakeCharacter();
    character.destinationZoneId             = 24002;
    character.destinationSpawnType          = 3;
    bahamut::map::MapSession   session      = MakeSession(std::move(character));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 24002 });
    bahamut::map::ZoneInPlan   zoneInPlan   = bahamut::map::PlanTransferZoneIn(session, zoneRegistry);

    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(zoneInPlan);

    BAHAMUT_REQUIRE(dispatchPlan.Succeeded(), "transfer dispatch plan should succeed");
    BAHAMUT_REQUIRE(dispatchPlan.intents.size() == 27, "transfer dispatch should add cleanup and keep-list mass delete intents");

    const bahamut::map::ZoneInDispatchIntent& lastIntent       = dispatchPlan.intents.back();
    const bahamut::map::ZoneInDispatchIntent& beforeMassDelete = dispatchPlan.intents[dispatchPlan.intents.size() - 2];

    BAHAMUT_REQUIRE(lastIntent.kind == bahamut::map::ZoneInDispatchIntentKind::TransferKeepListMassDelete, "transfer dispatch should end with the keep-list mass delete runtime-action intent");
    BAHAMUT_REQUIRE(beforeMassDelete.kind == bahamut::map::ZoneInDispatchIntentKind::CallLuaOnZoneIn, "transfer dispatch keep-list mass delete should trail CallLuaOnZoneIn so it spares the spawned NPCs");
}

TEST_CASE("Resident geometry transfer uses the wipe and reload recipe", "[map][zone-in-dispatch]")
{
    bahamut::map::CharacterCore character   = MakeCharacter(230);
    character.destinationZoneId             = 230;
    character.destinationSpawnType          = 15;
    bahamut::map::MapSession   session      = MakeSession(std::move(character));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 230 });
    bahamut::map::ZoneInPlan   zoneInPlan   = bahamut::map::PlanTransferZoneIn(session, zoneRegistry);

    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(zoneInPlan);

    const std::vector<bahamut::map::ZoneInDispatchIntentKind> expectedPrefix = {
        bahamut::map::ZoneInDispatchIntentKind::DeleteAllActorsPacket,
        bahamut::map::ZoneInDispatchIntentKind::Unknown0xE2Packet,
        bahamut::map::ZoneInDispatchIntentKind::SetActorIsZoningPacket
    };

    bool hasKeepListMassDelete = false;
    for (const bahamut::map::ZoneInDispatchIntent& intent : dispatchPlan.intents)
    {
        if (intent.kind == bahamut::map::ZoneInDispatchIntentKind::MassDeleteActorStartPacket || intent.kind == bahamut::map::ZoneInDispatchIntentKind::MassDeleteActorExemptChunkPacket || intent.kind == bahamut::map::ZoneInDispatchIntentKind::MassDeleteActorEndPacket || intent.kind == bahamut::map::ZoneInDispatchIntentKind::TransferKeepListMassDelete)
        {
            hasKeepListMassDelete = true;
        }
    }

    BAHAMUT_REQUIRE(dispatchPlan.Succeeded(), "resident-geometry transfer plan should succeed");
    BAHAMUT_REQUIRE(zoneInPlan.residentGeometry, "same-zone transfer should be flagged resident geometry");
    BAHAMUT_REQUIRE(HasIntentPrefix(dispatchPlan, expectedPrefix), "resident-geometry transfer should lead with the upfront wipe then _0xE2");
    BAHAMUT_REQUIRE(dispatchPlan.intents[0].kind == bahamut::map::ZoneInDispatchIntentKind::DeleteAllActorsPacket, "resident-geometry transfer should wipe all actors first");
    BAHAMUT_REQUIRE(dispatchPlan.intents[1].argument == 0x10, "resident-geometry transfer _0xE2 should carry the 0x10 reload state");
    BAHAMUT_REQUIRE(!hasKeepListMassDelete, "resident-geometry transfer should NOT append a keep-list mass delete");
}

bool hasKeepListMassDelete(const bahamut::map::ZoneInDispatchPlan& dispatchPlan)
{
    for (const bahamut::map::ZoneInDispatchIntent& intent : dispatchPlan.intents)
    {
        if (intent.kind == bahamut::map::ZoneInDispatchIntentKind::MassDeleteActorStartPacket || intent.kind == bahamut::map::ZoneInDispatchIntentKind::MassDeleteActorExemptChunkPacket || intent.kind == bahamut::map::ZoneInDispatchIntentKind::MassDeleteActorEndPacket || intent.kind == bahamut::map::ZoneInDispatchIntentKind::TransferKeepListMassDelete)
        {
            return true;
        }
    }

    return false;
}

// A transfer back to the zone the session left last, public or private area
// alike, lands on geometry the client has not released, so it reloads rather
// than streams; a transfer into any other zone keeps the plain recipe.
TEST_CASE("Transfer back to the previous zone uses the wipe and reload recipe", "[map][zone-in-dispatch]")
{
    struct RecipeProbe
    {
        bahamut::map::ZoneInPlan         zoneInPlan;
        bahamut::map::ZoneInDispatchPlan dispatchPlan;
    };

    const auto probeTransferFrom = [](std::uint32_t previousZoneId, bool intoPrivateArea)
    {
        bahamut::map::CharacterCore character = MakeCharacter(230);
        character.destinationZoneId           = 24002;
        character.destinationSpawnType        = 3;
        if (intoPrivateArea)
        {
            character.currentPrivateArea     = "PrivateAreaMasterPast";
            character.currentPrivateAreaType = 8;
        }
        bahamut::map::MapSession session        = MakeSession(std::move(character));
        session.previousZoneId                  = previousZoneId;
        bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry({ 230, 24002 });

        RecipeProbe probe;
        probe.zoneInPlan   = bahamut::map::PlanTransferZoneIn(session, zoneRegistry);
        probe.dispatchPlan = bahamut::map::BuildZoneInDispatchPlan(probe.zoneInPlan);
        return probe;
    };

    const RecipeProbe                       returnProbe      = probeTransferFrom(24002, true);
    const RecipeProbe                       publicProbe      = probeTransferFrom(24002, false);
    const RecipeProbe                       strangerProbe    = probeTransferFrom(133, true);
    const bahamut::map::ZoneInDispatchPlan& returnDispatch   = returnProbe.dispatchPlan;
    const bahamut::map::ZoneInDispatchPlan& publicDispatch   = publicProbe.dispatchPlan;
    const bahamut::map::ZoneInDispatchPlan& strangerDispatch = strangerProbe.dispatchPlan;

    const std::vector<bahamut::map::ZoneInDispatchIntentKind> expectedPrefix = {
        bahamut::map::ZoneInDispatchIntentKind::DeleteAllActorsPacket,
        bahamut::map::ZoneInDispatchIntentKind::Unknown0xE2Packet,
        bahamut::map::ZoneInDispatchIntentKind::SetActorIsZoningPacket
    };

    BAHAMUT_REQUIRE(returnDispatch.Succeeded(), "private-area return-transfer dispatch plan should succeed");
    BAHAMUT_REQUIRE(returnProbe.zoneInPlan.residentGeometry, "a private-area transfer back to the previous zone should be flagged resident geometry");
    BAHAMUT_REQUIRE(HasIntentPrefix(returnDispatch, expectedPrefix), "a private-area transfer back to the previous zone should lead with the upfront wipe then _0xE2");
    BAHAMUT_REQUIRE((returnDispatch.intents.size() > 1 && returnDispatch.intents[1].argument == bahamut::map::kContentTransferZoneChangeState), "a private-area transfer back to the previous zone should carry the 0x10 reload state");
    BAHAMUT_REQUIRE(!hasKeepListMassDelete(returnDispatch), "a private-area transfer back to the previous zone should NOT append a keep-list mass delete");
    BAHAMUT_REQUIRE(publicDispatch.Succeeded(), "public return-transfer dispatch plan should succeed");
    BAHAMUT_REQUIRE(publicProbe.zoneInPlan.residentGeometry, "a public transfer back to the previous zone should be flagged resident geometry");
    BAHAMUT_REQUIRE(HasIntentPrefix(publicDispatch, expectedPrefix), "a public transfer back to the previous zone should lead with the upfront wipe then _0xE2");
    BAHAMUT_REQUIRE((publicDispatch.intents.size() > 1 && publicDispatch.intents[1].argument == bahamut::map::kContentTransferZoneChangeState), "a public transfer back to the previous zone should carry the 0x10 reload state");
    BAHAMUT_REQUIRE(!hasKeepListMassDelete(publicDispatch), "a public transfer back to the previous zone should NOT append a keep-list mass delete");
    BAHAMUT_REQUIRE(strangerDispatch.Succeeded(), "third-zone transfer dispatch plan should succeed");
    BAHAMUT_REQUIRE(!strangerProbe.zoneInPlan.residentGeometry, "a transfer to a zone the session never held should keep the plain recipe");
    BAHAMUT_REQUIRE((!strangerDispatch.intents.empty() && strangerDispatch.intents[0].kind == bahamut::map::ZoneInDispatchIntentKind::Unknown0xE2Packet), "a transfer to a zone the session never held should not wipe upfront");
    BAHAMUT_REQUIRE(hasKeepListMassDelete(strangerDispatch), "a transfer to a zone the session never held should still run the keep-list mass delete");
}

// The login arrival's save action moves the character before the arrival count
// increments, and the client never displayed the saved zone, so a login onto a
// pending destination records no previous zone.
TEST_CASE("Login arrival records no previous zone", "[map][zone-in-dispatch]")
{
    constexpr std::uint32_t kSavedZoneId       = 230;
    constexpr std::uint32_t kDestinationZoneId = 24002;
    constexpr std::uint32_t kThirdZoneId       = 133;

    bahamut::map::CharacterCore character = MakeCharacter(kSavedZoneId);
    character.destinationZoneId           = kDestinationZoneId;
    character.destinationSpawnType        = 3;
    bahamut::map::MapSession session      = MakeSession(std::move(character));
    session.zoneInArrivalCount            = 0;

    bahamut::map::MoveCharacterToZone(session, kDestinationZoneId);
    const std::uint32_t previousZoneAfterLogin = session.previousZoneId;

    session.zoneId                                 = kDestinationZoneId;
    session.character->destinationZoneId           = kSavedZoneId;
    bahamut::map::ZoneRegistry       zoneRegistry  = MakeZoneRegistry({ kSavedZoneId, kDestinationZoneId });
    bahamut::map::ZoneInPlan         intoSavedPlan = bahamut::map::PlanTransferZoneIn(session, zoneRegistry);
    bahamut::map::ZoneInDispatchPlan intoSavedDispatch =
        bahamut::map::BuildZoneInDispatchPlan(intoSavedPlan);

    session.zoneInArrivalCount = 1;
    bahamut::map::MoveCharacterToZone(session, kThirdZoneId);
    const std::uint32_t previousZoneAfterArrival = session.previousZoneId;

    BAHAMUT_REQUIRE(previousZoneAfterLogin == 0, "a login onto a pending destination should record no previous zone");
    BAHAMUT_REQUIRE(intoSavedDispatch.Succeeded(), "the first transfer into the saved zone should plan");
    BAHAMUT_REQUIRE(!intoSavedPlan.residentGeometry, "the first transfer into a login's saved zone should not be flagged resident geometry");
    BAHAMUT_REQUIRE((!intoSavedDispatch.intents.empty() && intoSavedDispatch.intents[0].kind == bahamut::map::ZoneInDispatchIntentKind::Unknown0xE2Packet), "the first transfer into a login's saved zone should not wipe upfront");
    BAHAMUT_REQUIRE(CountIntentKind(intoSavedDispatch, bahamut::map::ZoneInDispatchIntentKind::TransferKeepListMassDelete) == 1, "the first transfer into a login's saved zone should run the keep-list mass delete");
    BAHAMUT_REQUIRE(previousZoneAfterArrival == kDestinationZoneId, "a move after a dispatched arrival should record the zone it leaves");
}

TEST_CASE("Instance entry text ships on content and private area warps", "[map][zone-in-dispatch]")
{
    bahamut::map::CharacterCore content              = MakeCharacter(166);
    content.currentPrivateArea                       = "PrivateAreaMasterPast";
    content.currentPrivateAreaType                   = 1;
    content.destinationSpawnType                     = 0x10;
    bahamut::map::MapSession         contentSession  = MakeSession(std::move(content));
    bahamut::map::ZoneRegistry       contentRegistry = MakeZoneRegistry({ 166 });
    bahamut::map::ZoneInDispatchPlan contentDispatch =
        bahamut::map::BuildZoneInDispatchPlan(
            bahamut::map::PlanContentTransferZoneIn(contentSession, contentRegistry));
    bahamut::map::ZoneInDispatchPacketPlan contentPackets =
        bahamut::map::BuildZoneInDispatchPackets(contentDispatch.intents, contentRegistry, nullptr, nullptr, 0, nullptr);

    const bahamut::protocol::SubPacket* contentMusic = FindMusicPacket(contentPackets);
    REQUIRE(contentMusic != nullptr);
    CHECK(ReadUInt16At(*contentMusic, 2) == bahamut::protocol::map::kSetMusicEffectFadeIn);

    const bool contentTextLeads =
        !contentDispatch.intents.empty() && contentDispatch.intents[0].kind == bahamut::map::ZoneInDispatchIntentKind::WorldMasterInstanceEntryTextPacket;
    bool contentTextPacketOk = false;
    if (contentPackets.Succeeded() && !contentPackets.clientSends.empty())
    {
        const bahamut::protocol::SubPacket& text = contentPackets.clientSends[0];
        const std::optional<std::uint16_t>  textId =
            ReadUInt16At(text, bahamut::protocol::map::kGameMessageWithoutActorTextIdOffset);
        contentTextPacketOk = text.header.sourceId == bahamut::map::kWorldMasterActorId && textId.has_value() && *textId == 34108;
    }

    bahamut::map::CharacterCore privateArea          = MakeCharacter(230);
    privateArea.destinationZoneId                    = 230;
    privateArea.currentPrivateArea                   = "PrivateAreaMasterPast";
    privateArea.currentPrivateAreaType               = 1;
    privateArea.destinationSpawnType                 = 15;
    bahamut::map::MapSession         privateSession  = MakeSession(std::move(privateArea));
    bahamut::map::ZoneRegistry       privateRegistry = MakeZoneRegistry({ 230 });
    bahamut::map::ZoneInDispatchPlan privateDispatch =
        bahamut::map::BuildZoneInDispatchPlan(
            bahamut::map::PlanTransferZoneIn(privateSession, privateRegistry));

    bahamut::map::CharacterCore publicChar          = MakeCharacter();
    publicChar.destinationZoneId                    = 24002;
    publicChar.destinationSpawnType                 = 3;
    bahamut::map::MapSession         publicSession  = MakeSession(std::move(publicChar));
    bahamut::map::ZoneRegistry       publicRegistry = MakeZoneRegistry({ 24002 });
    bahamut::map::ZoneInDispatchPlan publicDispatch =
        bahamut::map::BuildZoneInDispatchPlan(
            bahamut::map::PlanTransferZoneIn(publicSession, publicRegistry));

    bahamut::map::CharacterCore crossZone          = MakeCharacter();
    crossZone.destinationZoneId                    = 230;
    crossZone.currentPrivateArea                   = "PrivateAreaMasterPast";
    crossZone.currentPrivateAreaType               = 1;
    crossZone.destinationSpawnType                 = 15;
    bahamut::map::MapSession         crossSession  = MakeSession(std::move(crossZone));
    bahamut::map::ZoneRegistry       crossRegistry = MakeZoneRegistry({ 230 });
    bahamut::map::ZoneInDispatchPlan crossDispatch =
        bahamut::map::BuildZoneInDispatchPlan(
            bahamut::map::PlanTransferZoneIn(crossSession, crossRegistry));

    auto findMassDelete = [](const bahamut::map::ZoneInDispatchPlan& dispatch)
        -> const bahamut::map::ZoneInDispatchIntent*
    {
        for (const bahamut::map::ZoneInDispatchIntent& intent : dispatch.intents)
        {
            if (intent.kind == bahamut::map::ZoneInDispatchIntentKind::TransferKeepListMassDelete)
            {
                return &intent;
            }
        }

        return nullptr;
    };
    const bahamut::map::ZoneInDispatchIntent* crossMassDelete  = findMassDelete(crossDispatch);
    const bahamut::map::ZoneInDispatchIntent* publicMassDelete = findMassDelete(publicDispatch);

    BAHAMUT_REQUIRE(contentTextLeads, "content warp should lead with the instance-entry text intent");
    BAHAMUT_REQUIRE(contentTextPacketOk, "the content instance-entry packet should be WorldMaster text 34108");
    BAHAMUT_REQUIRE(CountIntentKind(privateDispatch, bahamut::map::ZoneInDispatchIntentKind::WorldMasterInstanceEntryTextPacket) == 1, "a resident private-area flip should ship exactly one instance-entry text");
    BAHAMUT_REQUIRE(CountIntentKind(crossDispatch, bahamut::map::ZoneInDispatchIntentKind::WorldMasterInstanceEntryTextPacket) == 0, "a cross-zone private-area transfer routes the instance text through the keep-list mass delete action");
    BAHAMUT_REQUIRE(crossMassDelete != nullptr, "a cross-zone private-area transfer should plan a keep-list mass delete");
    BAHAMUT_REQUIRE((crossMassDelete == nullptr || crossMassDelete->argument == 1), "a cross-zone private-area transfer's keep-list mass delete should request the trailing instance text");
    BAHAMUT_REQUIRE(CountIntentKind(publicDispatch, bahamut::map::ZoneInDispatchIntentKind::WorldMasterInstanceEntryTextPacket) == 0, "a public transfer should not ship the instance-entry text");
    BAHAMUT_REQUIRE((publicMassDelete != nullptr && publicMassDelete->argument == 0), "a public transfer's keep-list mass delete should not request the instance text");
}

TEST_CASE("Zone-in dispatch rejects a failed zone-in plan", "[map][zone-in-dispatch]")
{
    bahamut::map::ZoneInPlan failedPlan;
    failedPlan.error = bahamut::map::ZoneInError::MissingZone;

    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(failedPlan);

    BAHAMUT_REQUIRE(!dispatchPlan.Succeeded(), "failed zone-in dispatch should fail");
    BAHAMUT_REQUIRE(dispatchPlan.error == bahamut::map::ZoneInDispatchError::FailedZoneInPlan, "failed zone-in dispatch should preserve failure reason");
    BAHAMUT_REQUIRE(dispatchPlan.intents.empty(), "failed zone-in dispatch should not queue intents");
}

TEST_CASE("Zone-in dispatch rejects a missing item package", "[map][zone-in-dispatch]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.itemPackages.clear();
    bahamut::map::MapSession         session      = MakeSession(std::move(character));
    bahamut::map::ZoneRegistry       zoneRegistry = MakeZoneRegistry();
    bahamut::map::ZoneInPlan         zoneInPlan   = bahamut::map::PlanLoginZoneIn(session, zoneRegistry);
    bahamut::map::ZoneInDispatchPlan dispatchPlan =
        bahamut::map::BuildZoneInDispatchPlan(zoneInPlan);

    bahamut::map::ZoneInDispatchPacketPlan packetPlan =
        bahamut::map::BuildZoneInDispatchPackets(
            dispatchPlan.intents,
            zoneRegistry,
            &*session.character,
            nullptr,
            0,
            nullptr);

    BAHAMUT_REQUIRE(!packetPlan.Succeeded(), "missing item package dispatch should fail");
    BAHAMUT_REQUIRE(packetPlan.error == bahamut::map::ZoneInDispatchError::MissingItemPackage, "missing item package dispatch should preserve failure reason");
    BAHAMUT_REQUIRE(packetPlan.clientSends.empty(), "missing item package dispatch should not keep partial sends");
    BAHAMUT_REQUIRE(packetPlan.deferredIntents.empty(), "missing item package dispatch should not keep partial deferred work");
}

} // namespace
