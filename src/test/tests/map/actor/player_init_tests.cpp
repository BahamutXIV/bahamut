#include "data/enums/command.h"
#include "harness/packet_opcode.h"
#include "harness/require.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "actor/player_init.h"
#include "actor/status_effect_container.h"
#include "hash/murmur2.h"
#include "map_runtime_internal.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/opcodes.h"
#include "quest_journal.h"

namespace
{

inline constexpr std::string_view kPlayerInitTarget       = "/_init";
inline constexpr std::string_view kQuestJournalTargetName = "playerWork/journal";
inline constexpr std::string_view kCharaStateAtQuicklyForAllTarget =
    "charaWork/stateAtQuicklyForAll";
inline constexpr std::string_view kCharaBattleParameterTarget =
    "charaWork/battleParameter";
inline constexpr std::uint8_t kMoreTargetMarkerBase  = 0x60;
inline constexpr std::uint8_t kFinalTargetMarkerBase = 0x82;

struct PropertyView
{
    std::uint8_t size        = 0;
    std::size_t  valueOffset = 0;
};

std::optional<std::uint32_t> ReadUInt32At(
    const std::vector<std::uint8_t>& bytes,
    std::size_t                      offset)
{
    if (offset > bytes.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(bytes).subspan(offset));
    return reader.ReadUInt32();
}

std::optional<std::uint16_t> ReadUInt16At(
    const std::vector<std::uint8_t>& bytes,
    std::size_t                      offset)
{
    if (offset > bytes.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(bytes).subspan(offset));
    return reader.ReadUInt16();
}

std::optional<float> ReadFloat32At(
    const std::vector<std::uint8_t>& bytes,
    std::size_t                      offset)
{
    if (offset > bytes.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(bytes).subspan(offset));
    return reader.ReadFloat32();
}

std::optional<PropertyView> FindProperty(
    const bahamut::protocol::SubPacket& packet,
    std::string_view                    name)
{
    const std::uint32_t propertyId = bahamut::hash::MurmurHash2(name);
    std::size_t         offset     = 1;
    while (offset < packet.payload.size() && offset <= packet.payload[0])
    {
        const std::uint8_t size = packet.payload[offset];
        if (size >= 0x60)
        {
            break;
        }

        ++offset;
        std::optional<std::uint32_t> actualPropertyId = ReadUInt32At(packet.payload, offset);
        if (!actualPropertyId.has_value())
        {
            return std::nullopt;
        }

        offset += sizeof(std::uint32_t);
        if (*actualPropertyId == propertyId)
        {
            return PropertyView{ size, offset };
        }

        offset += size;
    }

    return std::nullopt;
}

std::size_t CountProperty(
    const bahamut::protocol::SubPacket& packet,
    std::string_view                    name)
{
    const std::uint32_t propertyId = bahamut::hash::MurmurHash2(name);
    std::size_t         matches    = 0;
    std::size_t         offset     = 1;
    while (offset < packet.payload.size() && offset <= packet.payload[0])
    {
        const std::uint8_t size = packet.payload[offset];
        if (size >= 0x60)
        {
            break;
        }

        ++offset;
        std::optional<std::uint32_t> actualPropertyId = ReadUInt32At(packet.payload, offset);
        if (!actualPropertyId.has_value())
        {
            break;
        }

        offset += sizeof(std::uint32_t);
        if (*actualPropertyId == propertyId)
        {
            ++matches;
        }

        offset += size;
    }

    return matches;
}

bool PayloadMatchesString(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset,
    std::string_view                    value)
{
    if (offset + value.size() > packet.payload.size())
    {
        return false;
    }

    for (std::size_t index = 0; index < value.size(); ++index)
    {
        if (packet.payload[offset + index] != static_cast<std::uint8_t>(value[index]))
        {
            return false;
        }
    }

    return true;
}

std::optional<std::uint8_t> TargetMarker(
    const bahamut::protocol::SubPacket& packet,
    std::string_view                    target)
{
    if (packet.payload.empty() || packet.payload[0] < target.size() + 1)
    {
        return std::nullopt;
    }

    const std::size_t markerOffset = packet.payload[0] - target.size();
    if (markerOffset >= packet.payload.size() || !PayloadMatchesString(packet, markerOffset + 1, target))
    {
        return std::nullopt;
    }

    return packet.payload[markerOffset];
}

std::string_view TargetForKind(bahamut::map::PlayerInitEntryKind kind)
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
            return kPlayerInitTarget;
        case bahamut::map::PlayerInitEntryKind::QuestJournalPropertyPackets:
            return kQuestJournalTargetName;
        case bahamut::map::PlayerInitEntryKind::BazaarPropertyPacket:
        case bahamut::map::PlayerInitEntryKind::NpcLinkshellPropertyPackets:
        case bahamut::map::PlayerInitEntryKind::ExpBonusPropertyPacket:
        case bahamut::map::PlayerInitEntryKind::IdentityPropertyPacket:
            return kPlayerInitTarget;
        case bahamut::map::PlayerInitEntryKind::CharaStateAtQuicklyForAllPacket:
        case bahamut::map::PlayerInitEntryKind::PlayerStateAtQuicklyForAllPacket:
            return kCharaStateAtQuicklyForAllTarget;
        case bahamut::map::PlayerInitEntryKind::BattleParameterPacket:
            return kCharaBattleParameterTarget;
    }

    return kPlayerInitTarget;
}

const bahamut::protocol::SubPacket* FindPacketWithProperty(
    const bahamut::map::PlayerInitPlan& plan,
    std::string_view                    name,
    std::optional<PropertyView>&        property)
{
    for (const bahamut::map::PlayerInitEntry& entry : plan.entries)
    {
        if (!entry.HasPacket())
        {
            continue;
        }

        property = FindProperty(*entry.packet, name);
        if (property.has_value())
        {
            return &*entry.packet;
        }
    }

    property = std::nullopt;
    return nullptr;
}

bahamut::map::CharacterCore MakeCharacter()
{
    bahamut::map::CharacterCore character;
    character.id                        = 0x100;
    character.name                      = "Aldric";
    character.guardian                  = 3;
    character.birthDay                  = 4;
    character.birthMonth                = 5;
    character.initialTown               = 6;
    character.tribe                     = 7;
    character.restBonus                 = 9565;
    character.restBonusExpRate          = 9565.0F / 29000.0F;
    character.parameters.hp             = 321;
    character.parameters.hpMax          = 654;
    character.parameters.mp             = 111;
    character.parameters.mpMax          = 222;
    character.parameters.mainSkill      = bahamut::ClassId::Thm;
    character.parameters.mainSkillLevel = 44;
    character.classExperience.thm       = 123456;
    return character;
}

bahamut::map::CharacterInventoryItem MakeBazaarItem(
    std::uint64_t serverItemId,
    std::uint8_t  bazaarMode)
{
    bahamut::map::CharacterInventoryItem item;
    item.serverItemId        = serverItemId;
    item.itemId              = 6001;
    item.quantity            = 1;
    item.dealing             = bahamut::map::CharacterItemDealing{};
    item.dealing->bazaarMode = bazaarMode;
    return item;
}

void ExpectContinuousInitStream(const bahamut::map::PlayerInitPlan& plan)
{
    BAHAMUT_REQUIRE(plan.Succeeded(), "player init plan should succeed");
    BAHAMUT_REQUIRE(!plan.entries.empty(), "player init plan should emit packets");

    for (std::size_t index = 0; index < plan.entries.size(); ++index)
    {
        const bahamut::map::PlayerInitEntry& entry = plan.entries[index];
        BAHAMUT_REQUIRE(entry.HasPacket(), "player init entry should carry packet");
        BAHAMUT_REQUIRE(HasOpcode(*entry.packet, bahamut::protocol::MapServerOpcode::SetActorProperty), "player init should use SetActorProperty");
        BAHAMUT_REQUIRE(entry.packet->header.sourceId == 0x100, "player init should preserve actor id");
        BAHAMUT_REQUIRE(entry.packet->payload.size() == bahamut::protocol::map::kSetActorPropertyPayloadSize, "player init should use payload size");

        const std::string_view      target = TargetForKind(entry.kind);
        std::optional<std::uint8_t> marker = TargetMarker(*entry.packet, target);
        const bool                  sameTargetContinues =
            (target == kPlayerInitTarget || target == kQuestJournalTargetName) && index + 1 < plan.entries.size() && TargetForKind(plan.entries[index + 1].kind) == target;
        const std::uint8_t expectedMarker =
            static_cast<std::uint8_t>(
                (sameTargetContinues ? kMoreTargetMarkerBase : kFinalTargetMarkerBase) + target.size());
        BAHAMUT_REQUIRE((marker.has_value() && *marker == expectedMarker), "player init should preserve target continuation markers");
    }
}

TEST_CASE("Player init builds a continuous property stream", "[map][player-init]")
{
    bahamut::map::CharacterCore  character = MakeCharacter();
    bahamut::map::PlayerInitPlan plan      = bahamut::map::BuildInitialPlayerInitPlan(character);

    ExpectContinuousInitStream(plan);
    BAHAMUT_REQUIRE(plan.entries.size() > 1, "player init should chunk large property stream");

    std::optional<PropertyView> hp;
    std::optional<PropertyView> mainSkill;
    std::optional<PropertyView> mainSkillSlot2;
    std::optional<PropertyView> generalParameter0;
    std::optional<PropertyView> generalParameter2;
    std::optional<PropertyView> generalParameter3;
    std::optional<PropertyView> cast0;
    std::optional<PropertyView> cast1;
    std::optional<PropertyView> skillPoint;
    std::optional<PropertyView> commandBorder;
    std::optional<PropertyView> restBonus;
    std::optional<PropertyView> tribe;
    std::optional<PropertyView> initialTown;

    const bahamut::protocol::SubPacket* hpPacket =
        FindPacketWithProperty(plan, "charaWork.parameterSave.hp[0]", hp);
    const bahamut::protocol::SubPacket* mainSkillPacket =
        FindPacketWithProperty(plan, "charaWork.parameterSave.state_mainSkill[0]", mainSkill);
    const bahamut::protocol::SubPacket* mainSkillSlot2Packet =
        FindPacketWithProperty(plan, "charaWork.parameterSave.state_mainSkill[2]", mainSkillSlot2);
    const bahamut::protocol::SubPacket* generalParameter0Packet =
        FindPacketWithProperty(plan, "charaWork.battleTemp.generalParameter[0]", generalParameter0);
    const bahamut::protocol::SubPacket* generalParameter2Packet =
        FindPacketWithProperty(plan, "charaWork.battleTemp.generalParameter[2]", generalParameter2);
    const bahamut::protocol::SubPacket* generalParameterPacket =
        FindPacketWithProperty(plan, "charaWork.battleTemp.generalParameter[3]", generalParameter3);
    const bahamut::protocol::SubPacket* cast0Packet =
        FindPacketWithProperty(plan, "charaWork.battleTemp.castGauge_speed[0]", cast0);
    const bahamut::protocol::SubPacket* cast1Packet =
        FindPacketWithProperty(plan, "charaWork.battleTemp.castGauge_speed[1]", cast1);
    const bahamut::protocol::SubPacket* skillPointPacket =
        FindPacketWithProperty(plan, "charaWork.battleSave.skillPoint[21]", skillPoint);
    const bahamut::protocol::SubPacket* commandBorderPacket =
        FindPacketWithProperty(plan, "charaWork.commandBorder", commandBorder);
    const bahamut::protocol::SubPacket* restBonusPacket =
        FindPacketWithProperty(plan, "playerWork.restBonusExpRate", restBonus);
    const bahamut::protocol::SubPacket* tribePacket =
        FindPacketWithProperty(plan, "playerWork.tribe", tribe);
    const bahamut::protocol::SubPacket* initialTownPacket =
        FindPacketWithProperty(plan, "playerWork.initialTown", initialTown);

    BAHAMUT_REQUIRE((hpPacket != nullptr && hp.has_value() && hp->size == sizeof(std::uint16_t)), "player init should include hp property");
    BAHAMUT_REQUIRE(ReadUInt16At(hpPacket->payload, hp->valueOffset).value_or(0) == character.parameters.hp, "player init should write hp");
    BAHAMUT_REQUIRE((mainSkillPacket != nullptr && mainSkill.has_value() && mainSkillPacket->payload[mainSkill->valueOffset] == bahamut::ClassIdValue<std::uint8_t>(character.parameters.mainSkill)), "player init should write main skill");
    BAHAMUT_REQUIRE((mainSkillSlot2Packet != nullptr && mainSkillSlot2.has_value() && mainSkillSlot2Packet->payload[mainSkillSlot2->valueOffset] == bahamut::ClassIdValue<std::uint8_t>(character.parameters.mainSkill)), "player init should write main skill slot 2 alongside slot 0");
    BAHAMUT_REQUIRE((generalParameter0Packet != nullptr && generalParameter0.has_value() && ReadUInt16At(generalParameter0Packet->payload, generalParameter0->valueOffset) == 1), "player init should seed first nameplate general parameter");
    BAHAMUT_REQUIRE((generalParameter2Packet != nullptr && generalParameter2.has_value() && ReadUInt16At(generalParameter2Packet->payload, generalParameter2->valueOffset) == 1), "player init should seed third nameplate general parameter");
    BAHAMUT_REQUIRE((generalParameterPacket != nullptr && generalParameter3.has_value() && ReadUInt16At(generalParameterPacket->payload, generalParameter3->valueOffset) == 1), "player init should write seeded general parameter before commands");
    BAHAMUT_REQUIRE((cast0Packet != nullptr && cast0.has_value() && ReadFloat32At(cast0Packet->payload, cast0->valueOffset).value_or(0.0F) == 1.0F), "player init should write first cast gauge speed before commands");
    BAHAMUT_REQUIRE((cast1Packet != nullptr && cast1.has_value() && ReadFloat32At(cast1Packet->payload, cast1->valueOffset).value_or(0.0F) == 0.25F), "player init should write second cast gauge speed before commands");
    BAHAMUT_REQUIRE((skillPointPacket != nullptr && skillPoint.has_value() && ReadUInt32At(skillPointPacket->payload, skillPoint->valueOffset).value_or(0) == 123456), "player init should write active class experience");
    BAHAMUT_REQUIRE((commandBorderPacket != nullptr && commandBorder.has_value() && commandBorderPacket->payload[commandBorder->valueOffset] == bahamut::map::kCharacterHotbarCommandBorder), "player init should write command border after active class experience");
    BAHAMUT_REQUIRE((restBonusPacket != nullptr && restBonus.has_value() && ReadFloat32At(restBonusPacket->payload, restBonus->valueOffset).value_or(0.0F) == character.restBonusExpRate), "player init should project the absolute rested pool over EXP to next level");
    BAHAMUT_REQUIRE((tribePacket != nullptr && tribe.has_value() && tribePacket->payload[tribe->valueOffset] == character.tribe), "player init should write tribe");
    BAHAMUT_REQUIRE((initialTownPacket != nullptr && initialTown.has_value() && initialTownPacket->payload[initialTown->valueOffset] == character.initialTown), "player init should write initial town");
}

TEST_CASE("Player init builds general parameter properties", "[map][player-init]")
{
    bahamut::map::CharacterCore character      = MakeCharacter();
    character.battleTemp.generalParameters[2]  = 111;
    character.battleTemp.generalParameters[18] = 222;

    bahamut::map::PlayerInitPlan plan = bahamut::map::BuildInitialPlayerInitPlan(character);
    ExpectContinuousInitStream(plan);

    std::optional<PropertyView>         generalParameter2;
    std::optional<PropertyView>         generalParameter18;
    const bahamut::protocol::SubPacket* generalParameter2Packet =
        FindPacketWithProperty(plan, "charaWork.battleTemp.generalParameter[2]", generalParameter2);
    const bahamut::protocol::SubPacket* generalParameter18Packet =
        FindPacketWithProperty(plan, "charaWork.battleTemp.generalParameter[18]", generalParameter18);

    BAHAMUT_REQUIRE((generalParameter2Packet != nullptr && generalParameter2.has_value() && ReadUInt16At(generalParameter2Packet->payload, generalParameter2->valueOffset) == 111), "general parameter init should include seeded nameplate visibility parameters");
    BAHAMUT_REQUIRE((generalParameter18Packet != nullptr && generalParameter18.has_value() && ReadUInt16At(generalParameter18Packet->payload, generalParameter18->valueOffset) == 222), "general parameter init should include nonzero battleTemp general parameters");
}

TEST_CASE("Player potencial follows the level table", "[map][player-init]")
{
    constexpr std::array<std::pair<std::uint16_t, float>, 12> kExpected = { { { std::uint16_t{ 0 }, 1.0F },
                                                                              { std::uint16_t{ 1 }, 1.0F },
                                                                              { std::uint16_t{ 3 }, 1.5F },
                                                                              { std::uint16_t{ 4 }, 1.75F },
                                                                              { std::uint16_t{ 5 }, 2.0F },
                                                                              { std::uint16_t{ 26 }, 6.6F },
                                                                              { std::uint16_t{ 27 }, 6.8F },
                                                                              { std::uint16_t{ 31 }, 7.6F },
                                                                              { std::uint16_t{ 50 }, 11.4F },
                                                                              { std::uint16_t{ 97 }, 20.8F },
                                                                              { std::uint16_t{ 98 }, 21.0F },
                                                                              { std::uint16_t{ 99 }, 21.0F } } };
    for (const auto& [level, expected] : kExpected)
    {
        CAPTURE(level);
        CHECK(bahamut::map::PlayerPotencial(level) == expected);

        bahamut::map::CharacterCore character = MakeCharacter();
        character.parameters.mainSkillLevel   = level;
        for (const auto& plan : { bahamut::map::BuildInitialPlayerInitPlan(character), bahamut::map::BuildPeerPlayerInitPlan(character) })
        {
            std::optional<PropertyView> potencial;
            const auto*                 packet = FindPacketWithProperty(plan, "charaWork.battleSave.potencial", potencial);
            REQUIRE(packet != nullptr);
            CHECK(ReadFloat32At(packet->payload, potencial->valueOffset) == expected);
        }
    }
}

TEST_CASE("Player init carries the remaining bonus point flag", "[map][player-init]")
{
    bahamut::map::CharacterCore character = MakeCharacter();

    bahamut::map::PlayerInitSessionFacts noneRemainingFacts;
    bahamut::map::PlayerInitSessionFacts someRemainingFacts;
    someRemainingFacts.hasUnspentBonusPoints = true;

    bahamut::map::PlayerInitPlan noneRemainingPlan =
        bahamut::map::BuildInitialPlayerInitPlan(character, 0, noneRemainingFacts);
    bahamut::map::PlayerInitPlan someRemainingPlan =
        bahamut::map::BuildInitialPlayerInitPlan(character, 0, someRemainingFacts);
    ExpectContinuousInitStream(noneRemainingPlan);
    ExpectContinuousInitStream(someRemainingPlan);

    std::optional<PropertyView>         noneRemaining;
    std::optional<PropertyView>         someRemaining;
    const bahamut::protocol::SubPacket* noneRemainingPacket =
        FindPacketWithProperty(noneRemainingPlan, "playerWork.isRemainBonusPoint", noneRemaining);
    const bahamut::protocol::SubPacket* someRemainingPacket =
        FindPacketWithProperty(someRemainingPlan, "playerWork.isRemainBonusPoint", someRemaining);

    BAHAMUT_REQUIRE((noneRemainingPacket != nullptr && noneRemaining.has_value() && noneRemainingPacket->payload[noneRemaining->valueOffset] == 0), "login init should carry isRemainBonusPoint 0 with no budget left");
    BAHAMUT_REQUIRE((someRemainingPacket != nullptr && someRemaining.has_value() && someRemainingPacket->payload[someRemaining->valueOffset] == 1), "login init should carry isRemainBonusPoint 1 with budget left");
}

TEST_CASE("Player init builds status shown time properties", "[map][player-init]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.statusEffects.push_back({ 230105, 45, 0, 0, 0, 0 });
    character.statusEffects.push_back({ 223129, 300, 0, 0, 0, 0 });
    character.statusEffects.push_back({ 230106, 60, 0, 0, 0, 0 });
    character.statusEffects.push_back({ 223130, 0, 0, 0, 0, 0 });

    bahamut::map::PlayerInitPlan plan = bahamut::map::BuildInitialPlayerInitPlan(character, 1000);
    ExpectContinuousInitStream(plan);

    std::optional<PropertyView>         firstStatusTime;
    std::optional<PropertyView>         secondStatusTime;
    const bahamut::protocol::SubPacket* firstStatusTimePacket =
        FindPacketWithProperty(plan, "charaWork.statusShownTime[0]", firstStatusTime);
    const bahamut::protocol::SubPacket* secondStatusTimePacket =
        FindPacketWithProperty(plan, "charaWork.statusShownTime[1]", secondStatusTime);
    std::optional<PropertyView>         thirdStatusTime;
    const bahamut::protocol::SubPacket* thirdStatusTimePacket =
        FindPacketWithProperty(plan, "charaWork.statusShownTime[2]", thirdStatusTime);

    BAHAMUT_REQUIRE((firstStatusTimePacket != nullptr && firstStatusTime.has_value() && ReadUInt32At(firstStatusTimePacket->payload, firstStatusTime->valueOffset) == 1300), "status shown time init should use current Unix time plus duration");
    BAHAMUT_REQUIRE((secondStatusTimePacket != nullptr && secondStatusTime.has_value() && ReadUInt32At(secondStatusTimePacket->payload, secondStatusTime->valueOffset) == 0xFFFFFFFFU), "a visible effect without an end should publish all ones");
    BAHAMUT_REQUIRE(thirdStatusTimePacket == nullptr, "server-only gathering state should not occupy a client time slot");
}

TEST_CASE("Player init takes status shown time from the live effect", "[map][player-init]")
{
    bahamut::map::CharacterCore               character = MakeCharacter();
    const bahamut::map::CharacterStatusEffect row{ 223129, 300, 0, 0, 0, 0 };
    character.statusEffects = { row };
    bahamut::map::StatusEffectContainer held;
    static_cast<void>(held.Add(bahamut::map::StatusEffect::FromCharacterRow(row, 900000U)));
    bahamut::map::PlayerInitSessionFacts facts;
    facts.statusEffects = &held;

    for (const bahamut::map::PlayerInitPlan& plan : { bahamut::map::BuildInitialPlayerInitPlan(character, 1000, facts),
                                                      bahamut::map::BuildPeerPlayerInitPlan(character, 1000, &held) })
    {
        std::optional<PropertyView>         time;
        const bahamut::protocol::SubPacket* packet =
            FindPacketWithProperty(plan, "charaWork.statusShownTime[0]", time);
        REQUIRE(packet != nullptr);
        REQUIRE(time.has_value());
        CHECK(ReadUInt32At(packet->payload, time->valueOffset) == 1200U);
    }
}

TEST_CASE("Player init builds default command properties", "[map][player-init]")
{
    bahamut::map::CharacterCore  character = MakeCharacter();
    bahamut::map::PlayerInitPlan plan      = bahamut::map::BuildInitialPlayerInitPlan(character);
    ExpectContinuousInitStream(plan);

    std::optional<PropertyView>         command0;
    std::optional<PropertyView>         command12;
    std::optional<PropertyView>         command14;
    std::optional<PropertyView>         command15;
    const bahamut::protocol::SubPacket* command0Packet =
        FindPacketWithProperty(plan, "charaWork.command[0]", command0);
    const bahamut::protocol::SubPacket* command14Packet =
        FindPacketWithProperty(plan, "charaWork.command[14]", command14);
    const bahamut::protocol::SubPacket* command15Packet =
        FindPacketWithProperty(plan, "charaWork.command[15]", command15);
    const bahamut::protocol::SubPacket* command12Packet =
        FindPacketWithProperty(plan, "charaWork.command[12]", command12);

    BAHAMUT_REQUIRE((command0Packet != nullptr && command0.has_value() && ReadUInt32At(command0Packet->payload, command0->valueOffset) == (0xA0F00000U | 21001U)), "starter command slot 0 should arm the active-mode toggle (0xA0F05209)");
    BAHAMUT_REQUIRE((command12Packet != nullptr && command12.has_value() && ReadUInt32At(command12Packet->payload, command12->valueOffset) == 0U), "starter command slot 12 should explicitly clear Synthesize outside crafting");
    BAHAMUT_REQUIRE(command14Packet == nullptr, "a character without the Parley reward should get no starter command slot 14");
    BAHAMUT_REQUIRE((command15Packet != nullptr && command15.has_value() && ReadUInt32At(command15Packet->payload, command15->valueOffset) == (0xA0F00000U | 22015U)), "skipping slot 14 should leave slot 15 on the final ready command");
}

// The reward grant, not login, puts Parley in slot 14; the slot is skipped
// rather than removed so every later starter command keeps its own index.
TEST_CASE("Player init builds the Parley command property when acquired", "[map][player-init]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.acquiredCommands            = { static_cast<std::uint32_t>(bahamut::Command::Parley) };
    bahamut::map::PlayerInitSessionFacts facts;
    facts.learnedCommandIds = { static_cast<std::uint32_t>(bahamut::Command::Parley) };

    bahamut::map::PlayerInitPlan plan =
        bahamut::map::BuildInitialPlayerInitPlan(character, 0, facts);
    ExpectContinuousInitStream(plan);

    std::optional<PropertyView>         command14;
    std::optional<PropertyView>         command15;
    std::optional<PropertyView>         commandAcquired;
    const bahamut::protocol::SubPacket* command14Packet =
        FindPacketWithProperty(plan, "charaWork.command[14]", command14);
    const bahamut::protocol::SubPacket* command15Packet =
        FindPacketWithProperty(plan, "charaWork.command[15]", command15);
    const bahamut::protocol::SubPacket* commandAcquiredPacket =
        FindPacketWithProperty(plan, "charaWork.commandAcquired[3497]", commandAcquired);

    BAHAMUT_REQUIRE((command14Packet != nullptr && command14.has_value() && ReadUInt32At(command14Packet->payload, command14->valueOffset) == (0xA0F00000U | 29497U)), "an acquired Parley should fill starter command slot 14");
    BAHAMUT_REQUIRE((command15Packet != nullptr && command15.has_value() && ReadUInt32At(command15Packet->payload, command15->valueOffset) == (0xA0F00000U | 22015U)), "filling slot 14 should leave slot 15 on the final ready command");
    BAHAMUT_REQUIRE((commandAcquiredPacket != nullptr && commandAcquired.has_value() && commandAcquiredPacket->payload[commandAcquired->valueOffset] == 1), "an acquired Parley should derive commandAcquired[3497]");
}

TEST_CASE("Player init builds default command category properties", "[map][player-init]")
{
    bahamut::map::CharacterCore  character = MakeCharacter();
    bahamut::map::PlayerInitPlan plan      = bahamut::map::BuildInitialPlayerInitPlan(character);
    ExpectContinuousInitStream(plan);

    std::optional<PropertyView>         category0;
    std::optional<PropertyView>         category63;
    const bahamut::protocol::SubPacket* category0Packet =
        FindPacketWithProperty(plan, "charaWork.commandCategory[0]", category0);
    const bahamut::protocol::SubPacket* category63Packet =
        FindPacketWithProperty(plan, "charaWork.commandCategory[63]", category63);

    BAHAMUT_REQUIRE((category0Packet != nullptr && category0.has_value() && category0Packet->payload[category0->valueOffset] == bahamut::map::kCharacterHotbarCommandCategory), "default command categories should write first category");
    BAHAMUT_REQUIRE((category63Packet != nullptr && category63.has_value() && category63Packet->payload[category63->valueOffset] == bahamut::map::kCharacterHotbarCommandCategory), "default command categories should write final category");
}

TEST_CASE("Player init builds default command acquired properties", "[map][player-init]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.hotbar.entries.push_back({ 0, 27150, 0 }); // GLA hotbar command.
    bahamut::map::PlayerInitPlan plan = bahamut::map::BuildInitialPlayerInitPlan(character);
    ExpectContinuousInitStream(plan);

    std::optional<PropertyView>         commandAcquired;
    std::optional<PropertyView>         additional35;
    const bahamut::protocol::SubPacket* commandAcquiredPacket =
        FindPacketWithProperty(plan, "charaWork.commandAcquired[1150]", commandAcquired);
    const bahamut::protocol::SubPacket* additional35Packet =
        FindPacketWithProperty(plan, "charaWork.additionalCommandAcquired[35]", additional35);

    std::optional<PropertyView> additional0;
    const auto*                 additional0Packet = FindPacketWithProperty(plan, "charaWork.additionalCommandAcquired[0]", additional0);
    INFO("Cover and Fingerprints of the Gods are unlearned");
    REQUIRE(additional0Packet != nullptr);
    REQUIRE(additional0Packet->payload[additional0->valueOffset] == 0);
    BAHAMUT_REQUIRE((commandAcquiredPacket != nullptr && commandAcquired.has_value() && commandAcquiredPacket->payload[commandAcquired->valueOffset] == 1), "GLA hotbar command 27150 should derive commandAcquired[1150]");
    BAHAMUT_REQUIRE((additional35Packet != nullptr && additional35.has_value() && additional35Packet->payload[additional35->valueOffset] == 0), "an unlearned Fingerprints of the Gods should not be listed");

    character.acquiredCommands          = { 29742 };
    const auto                  learned = bahamut::map::BuildInitialPlayerInitPlan(character);
    std::optional<PropertyView> learned35;
    const auto*                 learnedPacket = FindPacketWithProperty(learned, "charaWork.additionalCommandAcquired[35]", learned35);
    REQUIRE(learnedPacket != nullptr);
    REQUIRE(learnedPacket->payload[learned35->valueOffset] == 1);
}

TEST_CASE("Job action catalog matches evidence", "[map][player-init]")
{
    using namespace bahamut::map;
    // No xtx_command seed is shipped; literals follow xivl-decomp:docs/script/job-action-acquisition.md.
    const std::array<JobAction, 35> expected = { {
        { bahamut::ClassId::Pld, 0, 27146, "Cover" },
        { bahamut::ClassId::Pld, 1, 27147, "Divine Veil" },
        { bahamut::ClassId::Pld, 2, 27148, "Hallowed Ground" },
        { bahamut::ClassId::Pld, 3, 27149, "Holy Succor" },
        { bahamut::ClassId::Pld, 4, 27159, "Spirits Within" },
        { bahamut::ClassId::War, 5, 27186, "Vengeance" },
        { bahamut::ClassId::War, 6, 27187, "Antagonize" },
        { bahamut::ClassId::War, 7, 27188, "Collusion" },
        { bahamut::ClassId::War, 8, 27189, "Mighty Strikes" },
        { bahamut::ClassId::War, 9, 27192, "Steel Cyclone" },
        { bahamut::ClassId::Mnk, 10, 27106, "Hundred Fists" },
        { bahamut::ClassId::Mnk, 11, 27107, "Spinning Heel" },
        { bahamut::ClassId::Mnk, 12, 27108, "Shoulder Tackle" },
        { bahamut::ClassId::Mnk, 13, 27109, "Fists of Wind" },
        { bahamut::ClassId::Mnk, 14, 27118, "Dragon Kick" },
        { bahamut::ClassId::Drg, 15, 27266, "Jump" },
        { bahamut::ClassId::Drg, 16, 27267, "Elusive Jump" },
        { bahamut::ClassId::Drg, 17, 27268, "Dragonfire Dive" },
        { bahamut::ClassId::Drg, 18, 27272, "Disembowel" },
        { bahamut::ClassId::Drg, 19, 27277, "Ring of Talons" },
        { bahamut::ClassId::Brd, 20, 27227, "Battle Voice" },
        { bahamut::ClassId::Brd, 21, 27232, "Rain of Death" },
        { bahamut::ClassId::Brd, 22, 27237, "Ballad of Magi" },
        { bahamut::ClassId::Brd, 23, 27238, "Paeon of War" },
        { bahamut::ClassId::Brd, 24, 27239, "Minuet of Rigor" },
        { bahamut::ClassId::Whm, 25, 27344, "Presence of Mind" },
        { bahamut::ClassId::Whm, 26, 27345, "Benediction" },
        { bahamut::ClassId::Whm, 27, 27357, "Esuna" },
        { bahamut::ClassId::Whm, 28, 27358, "Regen" },
        { bahamut::ClassId::Whm, 29, 27359, "Holy" },
        { bahamut::ClassId::Blm, 30, 27305, "Convert" },
        { bahamut::ClassId::Blm, 31, 27316, "Burst" },
        { bahamut::ClassId::Blm, 32, 27317, "Sleepga" },
        { bahamut::ClassId::Blm, 33, 27318, "Flare" },
        { bahamut::ClassId::Blm, 34, 27319, "Freeze" },
    } };
    for (std::size_t index = 0; index < expected.size(); ++index)
    {
        const JobAction& row = expected[index];
        INFO("Lua index " << index + 1 << ", command " << row.commandId << ", " << row.name);
        const JobAction& actual = JobActions()[index];
        REQUIRE(actual.jobId == row.jobId);
        REQUIRE(actual.additionalIndex == row.additionalIndex);
        REQUIRE(actual.commandId == row.commandId);
        REQUIRE(actual.name == row.name);
        REQUIRE(FindJobAction(row.commandId) == &actual);
    }
    INFO("Element 35 is not a job action; raw IDs must not narrow into the catalog");
    REQUIRE(FindJobAction(29742) == nullptr);
    REQUIRE(FindJobAction(27146U + 65536U) == nullptr);
}

TEST_CASE("Job action flags follow learned state", "[map][player-init]")
{
    using namespace bahamut::map;
    for (const bool learned : { false, true })
    {
        for (const bool ownsStone : { false, true })
        {
            for (const std::uint32_t jobId : { 0U, 17U })
            {
                auto character                      = MakeCharacter();
                character.currentJob                = bahamut::ClassIdFromValue(jobId);
                character.parameters.mainSkill      = bahamut::ClassId::Mrd;
                character.parameters.mainSkillLevel = 50;
                character.classLevels.mrd           = 50;
                character.hotbar.entries.push_back({ 0, 27186, 0 });
                if (ownsStone)
                {
                    character.itemPackages.push_back({ kCharacterItemPackageKeyItems });
                    character.itemPackages.back().items.push_back({ 5001, 2000203, 1, 1 });
                }
                if (learned)
                {
                    character.acquiredCommands = { 27186 };
                }
                const auto plan = BuildInitialPlayerInitPlan(character);
                INFO("Vengeance: learned=" << learned << ", owns stone=" << ownsStone << ", job=" << jobId);
                REQUIRE(plan.Succeeded());
                for (std::uint32_t index = 0; index < 35; ++index)
                {
                    INFO("Native additional index " << index);
                    std::optional<PropertyView> property;
                    const auto*                 packet = FindPacketWithProperty(plan, "charaWork.additionalCommandAcquired[" + std::to_string(index) + "]", property);
                    REQUIRE(packet != nullptr);
                    REQUIRE(property->size == 1);
                    REQUIRE(packet->payload[property->valueOffset] == (learned && index == 5U ? 1 : 0));
                }
            }
        }
    }
}

TEST_CASE("Player init derives command acquired per hotbar command", "[map][player-init]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.hotbar.entries.push_back({ 0, 27313, 0 }); // THM hotbar command.
    bahamut::map::PlayerInitPlan plan = bahamut::map::BuildInitialPlayerInitPlan(character);
    ExpectContinuousInitStream(plan);

    std::optional<PropertyView>         thmAcquired;
    std::optional<PropertyView>         glaAcquired;
    const bahamut::protocol::SubPacket* thmAcquiredPacket =
        FindPacketWithProperty(plan, "charaWork.commandAcquired[1313]", thmAcquired);
    const bahamut::protocol::SubPacket* glaAcquiredPacket =
        FindPacketWithProperty(plan, "charaWork.commandAcquired[1150]", glaAcquired);

    BAHAMUT_REQUIRE((thmAcquiredPacket != nullptr && thmAcquired.has_value() && thmAcquiredPacket->payload[thmAcquired->valueOffset] == 1), "THM hotbar command 27313 should derive commandAcquired[1313]");
    BAHAMUT_REQUIRE(glaAcquiredPacket == nullptr, "THM-only hotbar should not emit the GLA commandAcquired[1150] index");
}

TEST_CASE("Player init carries learned command acquired in the init stream", "[map][player-init]")
{
    bahamut::map::CharacterCore          character = MakeCharacter();
    bahamut::map::PlayerInitSessionFacts facts;
    facts.learnedCommandIds = { 27141, 27142 };

    bahamut::map::PlayerInitPlan plan =
        bahamut::map::BuildInitialPlayerInitPlan(character, 0, facts);
    ExpectContinuousInitStream(plan);

    std::optional<PropertyView>         aegisBoon;
    std::optional<PropertyView>         rampart;
    const bahamut::protocol::SubPacket* aegisBoonPacket =
        FindPacketWithProperty(plan, "charaWork.commandAcquired[1141]", aegisBoon);
    const bahamut::protocol::SubPacket* rampartPacket =
        FindPacketWithProperty(plan, "charaWork.commandAcquired[1142]", rampart);

    BAHAMUT_REQUIRE((aegisBoonPacket != nullptr && aegisBoon.has_value() && aegisBoonPacket->payload[aegisBoon->valueOffset] == 1), "learned command 27141 should derive commandAcquired[1141] with an empty hotbar");
    BAHAMUT_REQUIRE(TargetMarker(*aegisBoonPacket, kPlayerInitTarget).has_value(), "a learned commandAcquired byte should ride the init target");
    BAHAMUT_REQUIRE((rampartPacket != nullptr && rampart.has_value() && rampartPacket->payload[rampart->valueOffset] == 1), "learned command 27142 should derive commandAcquired[1142] with an empty hotbar");
}

TEST_CASE("Player init emits hotbar and learned command acquired once", "[map][player-init]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.hotbar.entries.push_back({ 0, 27141, 0 }); // GLA hotbar command.
    bahamut::map::PlayerInitSessionFacts facts;
    facts.learnedCommandIds = { 27141, 27142 };

    bahamut::map::PlayerInitPlan plan =
        bahamut::map::BuildInitialPlayerInitPlan(character, 0, facts);
    ExpectContinuousInitStream(plan);

    std::size_t aegisBoonCount = 0;
    for (const bahamut::map::PlayerInitEntry& entry : plan.entries)
    {
        if (entry.HasPacket())
        {
            aegisBoonCount += CountProperty(*entry.packet, "charaWork.commandAcquired[1141]");
        }
    }

    std::optional<PropertyView>         rampart;
    const bahamut::protocol::SubPacket* rampartPacket =
        FindPacketWithProperty(plan, "charaWork.commandAcquired[1142]", rampart);

    BAHAMUT_REQUIRE(aegisBoonCount == 1, "a learned command already on the hotbar should carry one commandAcquired byte");
    BAHAMUT_REQUIRE((rampartPacket != nullptr && rampart.has_value() && rampartPacket->payload[rampart->valueOffset] == 1), "the learned command off the hotbar should still carry its commandAcquired byte");
}

TEST_CASE("Player init chunks learned command acquired bytes", "[map][player-init]")
{
    bahamut::map::CharacterCore          character = MakeCharacter();
    bahamut::map::PlayerInitSessionFacts facts;
    for (std::uint32_t offset = 0; offset < 40; ++offset)
    {
        facts.learnedCommandIds.push_back(29502 + offset);
    }

    bahamut::map::PlayerInitPlan plan =
        bahamut::map::BuildInitialPlayerInitPlan(character, 0, facts);
    ExpectContinuousInitStream(plan);

    bool allEmitted = true;
    for (std::uint32_t offset = 0; offset < 40; ++offset)
    {
        std::optional<PropertyView> acquired;
        const std::string           name =
            "charaWork.commandAcquired[" + std::to_string(3502 + offset) + "]";
        const bahamut::protocol::SubPacket* packet =
            FindPacketWithProperty(plan, name, acquired);
        allEmitted = allEmitted && packet != nullptr && acquired.has_value() &&
                     packet->payload[acquired->valueOffset] == 1;
    }

    BAHAMUT_REQUIRE(allEmitted, "a learned set past one packet's byte budget should still emit every acquired byte");
}

TEST_CASE("Player init builds default command compatibility properties", "[map][player-init]")
{
    bahamut::map::CharacterCore  character = MakeCharacter();
    bahamut::map::PlayerInitPlan plan      = bahamut::map::BuildInitialPlayerInitPlan(character);
    ExpectContinuousInitStream(plan);

    std::optional<PropertyView>         compatibility0;
    std::optional<PropertyView>         compatibility39;
    const bahamut::protocol::SubPacket* compatibility0Packet =
        FindPacketWithProperty(plan, "charaWork.parameterSave.commandSlot_compatibility[0]", compatibility0);
    const bahamut::protocol::SubPacket* compatibility39Packet =
        FindPacketWithProperty(plan, "charaWork.parameterSave.commandSlot_compatibility[39]", compatibility39);

    BAHAMUT_REQUIRE((compatibility0Packet != nullptr && compatibility0.has_value() && compatibility0Packet->payload[compatibility0->valueOffset] == 1), "default command compatibility properties should write first compatibility slot");
    BAHAMUT_REQUIRE((compatibility39Packet != nullptr && compatibility39.has_value() && compatibility39Packet->payload[compatibility39->valueOffset] == 1), "default command compatibility properties should write final compatibility slot");
}

TEST_CASE("Player init builds system default properties", "[map][player-init]")
{
    bahamut::map::CharacterCore  character = MakeCharacter();
    bahamut::map::PlayerInitPlan plan      = bahamut::map::BuildInitialPlayerInitPlan(character);
    ExpectContinuousInitStream(plan);

    std::optional<PropertyView>         forceFloat0;
    std::optional<PropertyView>         forceInt0;
    std::optional<PropertyView>         otherClass0;
    std::optional<PropertyView>         gift1;
    std::optional<PropertyView>         depictionJudge;
    const bahamut::protocol::SubPacket* forceFloat0Packet =
        FindPacketWithProperty(plan, "charaWork.parameterTemp.forceControl_float_forClientSelf[0]", forceFloat0);
    const bahamut::protocol::SubPacket* forceInt0Packet =
        FindPacketWithProperty(plan, "charaWork.parameterTemp.forceControl_int16_forClientSelf[0]", forceInt0);
    const bahamut::protocol::SubPacket* otherClass0Packet =
        FindPacketWithProperty(plan, "charaWork.parameterTemp.otherClassAbilityCount[0]", otherClass0);
    const bahamut::protocol::SubPacket* gift1Packet =
        FindPacketWithProperty(plan, "charaWork.parameterTemp.giftCount[1]", gift1);
    const bahamut::protocol::SubPacket* depictionJudgePacket =
        FindPacketWithProperty(plan, "charaWork.depictionJudge", depictionJudge);

    BAHAMUT_REQUIRE((forceFloat0Packet != nullptr && forceFloat0.has_value() && ReadFloat32At(forceFloat0Packet->payload, forceFloat0->valueOffset).value_or(0.0F) == 1.0F), "system properties should write force-control float");
    BAHAMUT_REQUIRE((forceInt0Packet != nullptr && forceInt0.has_value() && ReadUInt16At(forceInt0Packet->payload, forceInt0->valueOffset) == 0xFFFF), "system properties should write force-control int16");
    BAHAMUT_REQUIRE((otherClass0Packet != nullptr && otherClass0.has_value() && otherClass0Packet->payload[otherClass0->valueOffset] == 0), "system properties should write other class ability count");
    BAHAMUT_REQUIRE((gift1Packet != nullptr && gift1.has_value() && gift1Packet->payload[gift1->valueOffset] == 5), "system properties should write gift count");
    BAHAMUT_REQUIRE((depictionJudgePacket != nullptr && depictionJudge.has_value() && ReadUInt32At(depictionJudgePacket->payload, depictionJudge->valueOffset) == 0xA0F50911U), "system properties should write depiction judge");
}

TEST_CASE("Player init builds quest and NPC linkshell properties", "[map][player-init]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.scenarioQuests.push_back({ 2, 90001, "{}", 0, 0 });
    character.localGuildleves.push_back({ 3, 91001, false, true });
    character.regionalGuildleves.push_back({ 4, 120, true, true });
    character.npcLinkshells.push_back({ 42, true, false });
    character.npcLinkshells.push_back({ 43, false, true });

    bahamut::map::PlayerInitPlan plan = bahamut::map::BuildInitialPlayerInitPlan(character);
    ExpectContinuousInitStream(plan);

    std::optional<PropertyView>         scenario;
    std::optional<PropertyView>         localGuildleve;
    std::optional<PropertyView>         regionalGuildleve;
    std::optional<PropertyView>         regionalDone;
    std::optional<PropertyView>         regionalChecked;
    std::optional<PropertyView>         npcCalling;
    std::optional<PropertyView>         npcExtra;
    const bahamut::protocol::SubPacket* scenarioPacket =
        FindPacketWithProperty(plan, "playerWork.questScenario[2]", scenario);
    const bahamut::protocol::SubPacket* localGuildlevePacket =
        FindPacketWithProperty(plan, "playerWork.questGuildleve[3]", localGuildleve);
    const bahamut::protocol::SubPacket* regionalGuildlevePacket =
        FindPacketWithProperty(plan, "work.guildleveId[4]", regionalGuildleve);
    const bahamut::protocol::SubPacket* regionalDonePacket =
        FindPacketWithProperty(plan, "work.guildleveDone[4]", regionalDone);
    const bahamut::protocol::SubPacket* regionalCheckedPacket =
        FindPacketWithProperty(plan, "work.guildleveChecked[4]", regionalChecked);
    const bahamut::protocol::SubPacket* npcCallingPacket =
        FindPacketWithProperty(plan, "playerWork.npcLinkshellChatCalling[42]", npcCalling);
    const bahamut::protocol::SubPacket* npcExtraPacket =
        FindPacketWithProperty(plan, "playerWork.npcLinkshellChatExtra[43]", npcExtra);

    BAHAMUT_REQUIRE((scenarioPacket != nullptr && scenario.has_value() && ReadUInt32At(scenarioPacket->payload, scenario->valueOffset) == (bahamut::map::kCharacterScenarioQuestPrefix | 90001U)), "quest progress properties should write packed scenario quest id");
    BAHAMUT_REQUIRE((localGuildlevePacket != nullptr && localGuildleve.has_value() && ReadUInt32At(localGuildlevePacket->payload, localGuildleve->valueOffset) == (bahamut::map::kCharacterGuildleveQuestPrefix | 91001U)), "quest progress properties should write packed local guildleve id");
    BAHAMUT_REQUIRE((regionalGuildlevePacket != nullptr && regionalGuildleve.has_value() && ReadUInt16At(regionalGuildlevePacket->payload, regionalGuildleve->valueOffset) == 120), "quest progress properties should write regional guildleve id");
    BAHAMUT_REQUIRE((regionalDonePacket != nullptr && regionalDone.has_value() && regionalDonePacket->payload[regionalDone->valueOffset] == 1), "quest progress properties should map regional abandoned to done flag");
    BAHAMUT_REQUIRE((regionalCheckedPacket != nullptr && regionalChecked.has_value() && regionalCheckedPacket->payload[regionalChecked->valueOffset] == 1), "quest progress properties should map regional completed to checked flag");
    BAHAMUT_REQUIRE((npcCallingPacket != nullptr && npcCalling.has_value() && npcCallingPacket->payload[npcCalling->valueOffset] == 1), "NPC linkshell properties should write calling flag");
    BAHAMUT_REQUIRE((npcExtraPacket != nullptr && npcExtra.has_value() && npcExtraPacket->payload[npcExtra->valueOffset] == 1), "NPC linkshell properties should write extra flag");
}

TEST_CASE("Player init projects typed local guildleves into the work array at index 8 plus slot", "[map][player-init]")
{
    using State                           = bahamut::map::CharacterLocalGuildleveAttempt::State;
    bahamut::map::CharacterCore character = MakeCharacter();
    character.localGuildleves.push_back({ 3, 120006, false, false, bahamut::map::CharacterLocalGuildleveAttempt{ 4, 9, State::Failed, 0 } });
    character.localGuildleves.push_back({ 5, 120010, false, false, bahamut::map::CharacterLocalGuildleveAttempt{ 1, 2, State::Active, 1 } });
    character.localGuildleves.push_back({ 1, 120012, false, false, bahamut::map::CharacterLocalGuildleveAttempt{ 2, 3, State::Completed, 1 } });
    character.localGuildleves.push_back({ 2, 120014, false, false, bahamut::map::CharacterLocalGuildleveAttempt{ 2, 3, State::Accepted, 3 } });
    // An id outside the local range and a slot past the array project nothing.
    character.localGuildleves.push_back({ 6, 91001, false, false });
    character.localGuildleves.push_back({ 9, 120020, false, false });

    bahamut::map::PlayerInitPlan plan = bahamut::map::BuildInitialPlayerInitPlan(character);
    ExpectContinuousInitStream(plan);

    const auto value = [&](std::string_view name) -> std::optional<std::uint32_t>
    {
        std::optional<PropertyView>         property;
        const bahamut::protocol::SubPacket* packet = FindPacketWithProperty(plan, name, property);
        if (packet == nullptr || !property.has_value())
        {
            return std::nullopt;
        }
        std::uint32_t result = 0;
        for (std::size_t byte = 0; byte < property->size; ++byte)
        {
            result |= static_cast<std::uint32_t>(packet->payload[property->valueOffset + byte]) << (8U * byte);
        }
        return result;
    };
    CHECK(value("work.guildleveId[11]") == 6U);
    CHECK(value("work.guildleveDone[11]") == 1U);
    CHECK(value("work.guildleveChecked[11]") == 0U);
    CHECK(value("work.guildleveId[13]") == 10U);
    CHECK(value("work.guildleveDone[13]") == 0U);
    CHECK(value("work.guildleveChecked[13]") == 1U);
    CHECK(value("work.guildleveDone[9]") == 1U);
    CHECK(value("work.guildleveChecked[9]") == 1U);
    CHECK(value("work.guildleveDone[10]") == 0U);
    CHECK(value("work.guildleveChecked[10]") == 0U);
    CHECK_FALSE(value("work.guildleveId[14]").has_value());
    CHECK_FALSE(value("work.guildleveId[17]").has_value());
}

TEST_CASE("Player init builds bazaar properties", "[map][player-init]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.bazaar.repairType           = 2;

    bahamut::map::CharacterItemPackage bazaarPackage;
    bazaarPackage.packageId = bahamut::map::kCharacterItemPackageBazaar;
    bazaarPackage.items.push_back(MakeBazaarItem(7001, 11));
    bazaarPackage.items.push_back(MakeBazaarItem(7002, 30));
    character.itemPackages.push_back(std::move(bazaarPackage));

    bahamut::map::CharacterItemPackage meldRequestPackage;
    meldRequestPackage.packageId = bahamut::map::kCharacterItemPackageMeldRequest;
    meldRequestPackage.items.push_back(MakeBazaarItem(7003, 40));
    character.itemPackages.push_back(std::move(meldRequestPackage));

    bahamut::map::PlayerInitPlan plan = bahamut::map::BuildInitialPlayerInitPlan(character);
    ExpectContinuousInitStream(plan);

    std::optional<PropertyView>         repairType;
    std::optional<PropertyView>         bazaarRetail;
    std::optional<PropertyView>         bazaarRepair;
    std::optional<PropertyView>         bazaarMateria;
    const bahamut::protocol::SubPacket* repairTypePacket =
        FindPacketWithProperty(plan, "charaWork.eventSave.repairType", repairType);
    const bahamut::protocol::SubPacket* bazaarRetailPacket =
        FindPacketWithProperty(plan, "charaWork.eventTemp.bazaarRetail", bazaarRetail);
    const bahamut::protocol::SubPacket* bazaarRepairPacket =
        FindPacketWithProperty(plan, "charaWork.eventTemp.bazaarRepair", bazaarRepair);
    const bahamut::protocol::SubPacket* bazaarMateriaPacket =
        FindPacketWithProperty(plan, "charaWork.eventTemp.bazaarMateria", bazaarMateria);

    BAHAMUT_REQUIRE((repairTypePacket != nullptr && repairType.has_value() && repairTypePacket->payload[repairType->valueOffset] == 2), "bazaar properties should write repair type");
    BAHAMUT_REQUIRE((bazaarRetailPacket != nullptr && bazaarRetail.has_value() && bazaarRetailPacket->payload[bazaarRetail->valueOffset] == 1), "bazaar properties should write retail flag");
    BAHAMUT_REQUIRE((bazaarRepairPacket != nullptr && bazaarRepair.has_value() && bazaarRepairPacket->payload[bazaarRepair->valueOffset] == 1), "bazaar properties should write repair flag");
    BAHAMUT_REQUIRE((bazaarMateriaPacket != nullptr && bazaarMateria.has_value() && bazaarMateriaPacket->payload[bazaarMateria->valueOffset] == 1), "bazaar properties should write materia flag");
}

TEST_CASE("Player init builds hotbar properties", "[map][player-init]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.hotbar.entries.push_back({ 3, 400, 1200 });
    character.hotbar.entries.push_back({ 5, 401, 1300, 120 });

    bahamut::map::PlayerInitPlan plan = bahamut::map::BuildInitialPlayerInitPlan(character);
    ExpectContinuousInitStream(plan);

    std::optional<PropertyView>         command;
    std::optional<PropertyView>         maxRecast;
    std::optional<PropertyView>         recast;
    std::optional<PropertyView>         repeatedRecast;
    std::optional<PropertyView>         knownMaxRecast;
    const bahamut::protocol::SubPacket* commandPacket =
        FindPacketWithProperty(plan, "charaWork.command[35]", command);
    const bahamut::protocol::SubPacket* maxRecastPacket =
        FindPacketWithProperty(plan, "charaWork.parameterTemp.maxCommandRecastTime[3]", maxRecast);
    const bahamut::protocol::SubPacket* recastPacket =
        FindPacketWithProperty(plan, "charaWork.parameterSave.commandSlot_recastTime[3]", recast);
    const bahamut::protocol::SubPacket* repeatedRecastPacket =
        FindPacketWithProperty(plan, "charaWork.parameterSave.commandSlot_recastTime[3]", repeatedRecast);
    const bahamut::protocol::SubPacket* knownMaxRecastPacket =
        FindPacketWithProperty(plan, "charaWork.parameterTemp.maxCommandRecastTime[5]", knownMaxRecast);

    BAHAMUT_REQUIRE((commandPacket != nullptr && command.has_value() && ReadUInt32At(commandPacket->payload, command->valueOffset) == (bahamut::map::kCharacterHotbarCommandPrefix | 400U)), "hotbar properties should write packed command id");
    BAHAMUT_REQUIRE((maxRecastPacket != nullptr && maxRecast.has_value() && ReadUInt16At(maxRecastPacket->payload, maxRecast->valueOffset) == 1), "hotbar properties should write fallback max recast");
    BAHAMUT_REQUIRE((recastPacket != nullptr && recast.has_value() && ReadUInt32At(recastPacket->payload, recast->valueOffset) == 1200), "hotbar properties should write recast time");
    BAHAMUT_REQUIRE((repeatedRecastPacket != nullptr && repeatedRecast.has_value() && ReadUInt32At(repeatedRecastPacket->payload, repeatedRecast->valueOffset) == 1200), "recast timer properties should repeat nonzero recast time");
    BAHAMUT_REQUIRE((knownMaxRecastPacket != nullptr && knownMaxRecast.has_value() && ReadUInt16At(knownMaxRecastPacket->payload, knownMaxRecast->valueOffset) == 120), "hotbar properties should write the command's own max recast when known, not the unknown-command fallback");
}

TEST_CASE("Player init chunks large progress property sets", "[map][player-init]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    for (std::uint16_t slot = 0; slot < 16; ++slot)
    {
        character.scenarioQuests.push_back(
            { slot, static_cast<std::uint32_t>(90000 + slot), "{}", 0, 0 });
    }

    bahamut::map::PlayerInitPlan plan = bahamut::map::BuildInitialPlayerInitPlan(character);
    ExpectContinuousInitStream(plan);

    std::optional<PropertyView>         scenario15;
    const bahamut::protocol::SubPacket* scenario15Packet =
        FindPacketWithProperty(plan, "playerWork.questScenario[15]", scenario15);

    BAHAMUT_REQUIRE(plan.entries.size() > 1, "large player init progress property set should split into multiple packets");
    BAHAMUT_REQUIRE((scenario15Packet != nullptr && scenario15.has_value() && ReadUInt32At(scenario15Packet->payload, scenario15->valueOffset) == (bahamut::map::kCharacterScenarioQuestPrefix | 90015U)), "large player init progress property set should include final scenario quest");
}

TEST_CASE("Peer init plan builds the core snapshot only", "[map][player-init]")
{
    bahamut::map::CharacterCore  character = MakeCharacter();
    bahamut::map::PlayerInitPlan plan      = bahamut::map::BuildPeerPlayerInitPlan(character, 1000);

    ExpectContinuousInitStream(plan);

    for (const bahamut::map::PlayerInitEntry& entry : plan.entries)
    {
        BAHAMUT_REQUIRE(entry.kind == bahamut::map::PlayerInitEntryKind::CorePropertyPacket, "a peer without bazaar state should only emit core property packets, never hotbar/quest/system kinds");
    }

    std::optional<PropertyView>         hp;
    std::optional<PropertyView>         hpMax;
    const bahamut::protocol::SubPacket* hpPacket =
        FindPacketWithProperty(plan, "charaWork.parameterSave.hp[0]", hp);
    const bahamut::protocol::SubPacket* hpMaxPacket =
        FindPacketWithProperty(plan, "charaWork.parameterSave.hpMax[0]", hpMax);

    BAHAMUT_REQUIRE((hpPacket != nullptr && hp.has_value() && hp->size == sizeof(std::uint16_t)), "peer player init should include hp property");
    BAHAMUT_REQUIRE(ReadUInt16At(hpPacket->payload, hp->valueOffset).value_or(0) == character.parameters.hp, "peer player init should write hp");
    BAHAMUT_REQUIRE((hpMaxPacket != nullptr && hpMax.has_value() && hpMax->size == sizeof(std::uint16_t)), "peer player init should include hpMax property");
    BAHAMUT_REQUIRE(ReadUInt16At(hpMaxPacket->payload, hpMax->valueOffset).value_or(0) == character.parameters.hpMax, "peer player init should write hpMax");
    BAHAMUT_REQUIRE(TargetMarker(*plan.entries.front().packet, kPlayerInitTarget).has_value(), "peer player init should target /_init");
}

TEST_CASE("Player init lowers the bazaar tax in an inn room", "[map][player-init]")
{
    const bahamut::map::CharacterCore    character = MakeCharacter();
    const bool                           isInn     = GENERATE(false, true);
    bahamut::map::PlayerInitSessionFacts facts;
    facts.lowBazaarTax = isInn;

    for (const bahamut::map::PlayerInitPlan& plan : { bahamut::map::BuildInitialPlayerInitPlan(character, 1000, facts),
                                                      bahamut::map::BuildPeerPlayerInitPlan(character, 1000, nullptr, isInn) })
    {
        std::optional<PropertyView>         tax;
        const bahamut::protocol::SubPacket* packet =
            FindPacketWithProperty(plan, "charaWork.eventSave.bazaarTax", tax);
        REQUIRE(packet != nullptr);
        REQUIRE(tax.has_value());
        CHECK(tax->size == 1U);
        CHECK(packet->payload[tax->valueOffset] == (isInn ? 5U : 10U));
    }
}

TEST_CASE("Peer init plan carries bazaar properties", "[map][player-init]")
{
    bahamut::map::CharacterCore character = MakeCharacter();

    bahamut::map::CharacterItemPackage bazaarPackage;
    bazaarPackage.packageId = bahamut::map::kCharacterItemPackageBazaar;
    bazaarPackage.items.push_back(MakeBazaarItem(7001, 11));
    character.itemPackages.push_back(std::move(bazaarPackage));

    bahamut::map::PlayerInitPlan plan = bahamut::map::BuildPeerPlayerInitPlan(character, 1000);
    ExpectContinuousInitStream(plan);

    std::optional<PropertyView>         bazaarRetail;
    const bahamut::protocol::SubPacket* bazaarRetailPacket =
        FindPacketWithProperty(plan, "charaWork.eventTemp.bazaarRetail", bazaarRetail);
    BAHAMUT_REQUIRE((bazaarRetailPacket != nullptr && bazaarRetail.has_value() && bazaarRetailPacket->payload[bazaarRetail->valueOffset] == 1), "peer player init should write the retail bazaar flag");
}

} // namespace

TEST_CASE("Player init rejects obsolete command ids and indexes the live command range", "[map][player-init]")
{
    using namespace bahamut::map;
    for (const std::uint32_t id : { 29902U, 29910U, 29917U, 29918U })
    {
        CAPTURE(id);
        CharacterCore character  = MakeCharacter();
        character.hotbar.entries = { { 0, 29502, 0 }, { 1, id, 0 } };
        const auto hotbarPlan    = BuildInitialPlayerInitPlan(character);
        CHECK(hotbarPlan.error == PlayerInitError::InvalidCommandId);
        CHECK(hotbarPlan.entries.empty());
        character.hotbar.entries.clear();
        PlayerInitSessionFacts facts;
        facts.learnedCommandIds = { 29502, id };
        const auto learnedPlan  = BuildInitialPlayerInitPlan(character, 0, facts);
        CHECK(learnedPlan.error == PlayerInitError::InvalidCommandId);
        CHECK(learnedPlan.entries.empty());
        CHECK_FALSE(CommandAcquiredIndex(id).has_value());
        CHECK_FALSE(CommandAcquiredIndex(0xA0F00000U | id).has_value());
    }
    for (std::uint32_t id = 29502; id <= 29553; ++id)
    {
        CAPTURE(id);
        CharacterCore character  = MakeCharacter();
        character.hotbar.entries = { { 0, id, 0 } };
        CHECK(BuildInitialPlayerInitPlan(character).Succeeded());
        REQUIRE(CommandAcquiredIndex(id).has_value());
        CHECK(*CommandAcquiredIndex(id) == id - 26000);
    }
}

TEST_CASE("Peer player init retains the currently projected linkshell crest", "[map][linkshell][player-init]")
{
    auto character = MakeCharacter();
    for (const std::uint16_t crest : { std::uint16_t(7), std::uint16_t(0) })
    {
        character.activeLinkshellCrest = crest;
        const auto plan                = bahamut::map::BuildPeerPlayerInitPlan(character);
        REQUIRE(plan.Succeeded());
        bool found = false;
        for (const auto& entry : plan.entries)
        {
            if (!entry.packet.has_value())
            {
                continue;
            }
            const auto property = FindProperty(*entry.packet, "charaWork.eventTemp.linkshellIcon[0]");
            if (!property.has_value())
            {
                continue;
            }
            found = true;
            CHECK(property->size == 2);
            CHECK(ReadUInt16At(entry.packet->payload, property->valueOffset) == crest);
        }
        CHECK(found);
    }
}

TEST_CASE("Synthesize starter slot follows the crafting class", "[map][class-actions][player-init]")
{
    using namespace bahamut::map;
    for (const auto classId : { bahamut::ClassId::Gla, bahamut::ClassId::Arc, bahamut::ClassId::Thm, bahamut::ClassId::Crp, bahamut::ClassId::Bsm, bahamut::ClassId::Cul, bahamut::ClassId::Min, bahamut::ClassId::Fsh })
    {
        CAPTURE(classId);
        auto character                 = MakeCharacter();
        character.parameters.mainSkill = classId;
        const auto plan                = BuildInitialPlayerInitPlan(character);
        REQUIRE(plan.Succeeded());
        std::optional<PropertyView> property;
        const auto*                 packet = FindPacketWithProperty(plan, "charaWork.command[12]", property);
        REQUIRE(packet != nullptr);
        REQUIRE(property.has_value());
        const std::uint32_t expected = classId >= bahamut::ClassId::Crp && classId <= bahamut::ClassId::Cul
                                           ? kCharacterHotbarCommandPrefix | 22001U
                                           : 0U;
        CHECK(ReadUInt32At(packet->payload, property->valueOffset) == expected);
    }
}

TEST_CASE("Profession contextual commands publish hidden slots once", "[map][class-actions][gathering][player-init]")
{
    using namespace bahamut::map;

    struct Example
    {
        std::uint8_t  classId;
        std::int32_t  offhandToolKind;
        bool          fishingEnabled;
        std::uint16_t primary;
        std::uint16_t secondary;
    };

    std::vector<Example> examples = {
        { static_cast<std::uint8_t>(bahamut::ClassId::Min), 0, false, 22002, 0 },
        { static_cast<std::uint8_t>(bahamut::ClassId::Min), 6104, false, 22002, 22006 },
        { static_cast<std::uint8_t>(bahamut::ClassId::Min), 6106, false, 22002, 0 },
        { static_cast<std::uint8_t>(bahamut::ClassId::Btn), 0, false, 22003, 0 },
        { static_cast<std::uint8_t>(bahamut::ClassId::Btn), 6106, false, 22003, 22007 },
        { static_cast<std::uint8_t>(bahamut::ClassId::Btn), 6104, false, 22003, 0 },
        { static_cast<std::uint8_t>(bahamut::ClassId::Fsh), 0, true, 22004, 0 },
        { static_cast<std::uint8_t>(bahamut::ClassId::Fsh), 6108, true, 22004, 22008 },
        { static_cast<std::uint8_t>(bahamut::ClassId::Fsh), 6104, true, 22004, 0 },
        { static_cast<std::uint8_t>(bahamut::ClassId::Fsh), 6108, false, 0, 0 },
        { static_cast<std::uint8_t>(bahamut::ClassId::Gla), 6104, true, 0, 0 },
        { static_cast<std::uint8_t>(bahamut::ClassId::Thm), 6106, true, 0, 0 },
        { 42, 6108, true, 0, 0 }
    };
    for (std::uint8_t classId = static_cast<std::uint8_t>(bahamut::ClassId::Crp); classId <= static_cast<std::uint8_t>(bahamut::ClassId::Cul); ++classId)
    {
        examples.push_back({ classId, 6108, true, 22001, 0 });
    }
    for (const auto& example : examples)
    {
        CAPTURE(example.classId, example.offhandToolKind, example.fishingEnabled);
        auto character                 = MakeCharacter();
        character.parameters.mainSkill = bahamut::ClassIdFromValue(example.classId);
        character.hotbar.entries       = { { 0, 27150, 111 } };
        PlayerInitSessionFacts facts;
        facts.offhandToolKind = example.offhandToolKind;
        facts.fishingEnabled  = example.fishingEnabled;
        const auto plan       = BuildInitialPlayerInitPlan(character, 0, facts);
        REQUIRE(plan.Succeeded());
        ExpectContinuousInitStream(plan);
        for (const auto slot : { 20, 21 })
        {
            const auto                  commandId    = slot == 20 ? example.primary : example.secondary;
            const std::string           commandName  = "charaWork.command[" + std::to_string(slot) + "]";
            const std::string           categoryName = "charaWork.commandCategory[" + std::to_string(slot) + "]";
            std::optional<PropertyView> command;
            std::optional<PropertyView> category;
            const auto*                 commandPacket  = FindPacketWithProperty(plan, commandName, command);
            const auto*                 categoryPacket = FindPacketWithProperty(plan, categoryName, category);
            REQUIRE(commandPacket != nullptr);
            REQUIRE(categoryPacket != nullptr);
            REQUIRE(command.has_value());
            REQUIRE(category.has_value());
            CHECK(command->size == sizeof(std::uint32_t));
            CHECK(category->size == sizeof(std::uint8_t));
            CHECK(ReadUInt32At(commandPacket->payload, command->valueOffset) ==
                  (commandId == 0 ? 0U : kCharacterHotbarCommandPrefix | commandId));
            CHECK(categoryPacket->payload[category->valueOffset] == (commandId == 0 ? 0 : 6));
            std::size_t commandCount  = 0;
            std::size_t categoryCount = 0;
            for (const auto& entry : plan.entries)
            {
                if (entry.packet.has_value())
                {
                    commandCount += CountProperty(*entry.packet, commandName);
                    categoryCount += CountProperty(*entry.packet, categoryName);
                }
            }
            CHECK(commandCount == 1);
            CHECK(categoryCount == 1);
        }
        std::optional<PropertyView> hotbarCommand;
        const auto*                 hotbarPacket = FindPacketWithProperty(
            plan, "charaWork.command[" + std::to_string(character.hotbar.commandBorder) + "]", hotbarCommand);
        REQUIRE(hotbarPacket != nullptr);
        REQUIRE(hotbarCommand.has_value());
        CHECK(ReadUInt32At(hotbarPacket->payload, hotbarCommand->valueOffset) ==
              (kCharacterHotbarCommandPrefix | 27150U));
        std::optional<PropertyView> recastTime;
        const auto*                 recastPacket = FindPacketWithProperty(
            plan, "charaWork.parameterSave.commandSlot_recastTime[0]", recastTime);
        REQUIRE(recastPacket != nullptr);
        REQUIRE(recastTime.has_value());
        CHECK(ReadUInt32At(recastPacket->payload, recastTime->valueOffset) == 111);
    }
}

TEST_CASE("Additional action display uses pending visible slots and class cap", "[map][class-actions][player-init]")
{
    using namespace bahamut::map;
    CommandAcquisition acquisition;
    acquisition.availabilityIndex.Add(bahamut::ClassId::Gla, 1, 27150);
    acquisition.availabilityIndex.Add(bahamut::ClassId::Cnj, 1, 27342);
    acquisition.availabilityIndex.Add(bahamut::kNoClassId, 1, 22001);
    for (const auto [level, capacity] : std::array<std::pair<std::uint16_t, std::uint8_t>, 8>{ { { 1, 1 }, { 9, 1 }, { 10, 2 }, { 14, 2 }, { 15, 3 }, { 30, 6 }, { 40, 8 }, { 50, 10 } } })
    {
        CAPTURE(level);
        auto character                      = MakeCharacter();
        character.parameters.mainSkill      = bahamut::ClassId::Gla;
        character.parameters.mainSkillLevel = level;
        character.classLevels.gla           = level;
        character.hotbar.classId            = bahamut::ClassId::Gla;
        character.hotbar.entries            = { { 0, 27150, 111 }, { 1, 27342, 222 }, { 9, 27342, 333 }, { 29, 22001, 0 }, { 30, 27342, 444 } };
        const auto layout                   = PrepareAdditionalActionLayout(character, acquisition);
        CHECK(layout.count == 2);
        CHECK(layout.capacity == capacity);
        PlayerInitSessionFacts facts;
        facts.additionalActions = layout;
        const auto plan         = BuildInitialPlayerInitPlan(character, 0, facts);
        REQUIRE(plan.Succeeded());
        for (const auto index : { 0, 1 })
        {
            std::optional<PropertyView> property;
            const auto*                 packet = FindPacketWithProperty(plan,
                                                                        "charaWork.parameterTemp.otherClassAbilityCount[" + std::to_string(index) + "]",
                                                                        property);
            REQUIRE(packet != nullptr);
            REQUIRE(property.has_value());
            CHECK(packet->payload[property->valueOffset] == (index == 0 ? layout.count : layout.capacity));
        }
        CHECK(character.hotbar.entries.size() == 5);
        CHECK(character.hotbar.entries[1].recastTime == 222);
    }
}

TEST_CASE("Additional action job capacity preserves existing excess entries", "[map][class-actions][player-init]")
{
    using namespace bahamut::map;
    CommandAcquisition acquisition;
    // Protect is a Conjurer action; Regen belongs exclusively to White Mage.
    const std::array<std::uint32_t, 5> commands{ 27346, 27347, 27349, 27350, 27351 };
    for (const auto command : commands)
    {
        acquisition.availabilityIndex.Add(bahamut::ClassId::Cnj, 1, command);
    }
    for (const auto [level, capacity] : std::array<std::pair<std::uint16_t, std::uint8_t>, 5>{ { { 30, 3 }, { 39, 3 }, { 40, 4 }, { 49, 4 }, { 50, 5 } } })
    {
        CAPTURE(level);
        auto character                      = MakeCharacter();
        character.parameters.mainSkill      = bahamut::ClassId::Gla;
        character.parameters.mainSkillLevel = level;
        character.classLevels.gla           = level;
        character.classLevels.cnj           = 1;
        character.currentJob                = bahamut::ClassId::Pld;
        character.hotbar.classId            = bahamut::ClassId::Gla;
        character.hotbar.entries            = { { 0, 27346, 111 }, { 1, 27347, 222 }, { 2, 27349, 333 }, { 3, 27350, 444 }, { 4, 27351, 555 } };
        const auto layout                   = PrepareAdditionalActionLayout(character, acquisition);
        INFO("Five compatible class actions remain intact even above the job's capacity");
        REQUIRE(layout.capacity == capacity);
        REQUIRE(layout.count == 5);
        REQUIRE(layout.WithinCapacity() == (capacity == 5));
        for (std::size_t slot = 0; slot < character.hotbar.entries.size(); ++slot)
        {
            INFO("slot " << slot);
            REQUIRE(CanUseAdditionalAction(character, acquisition, commands[slot]));
            REQUIRE(layout.compatibility[slot] == 1);
            REQUIRE(character.hotbar.entries[slot].commandId == commands[slot]);
            REQUIRE(character.hotbar.entries[slot].recastTime == (slot + 1) * 111);
        }
        REQUIRE(character.hotbar.entries.size() == 5);
    }
}

TEST_CASE("Level jump reports every slot that becomes usable", "[map][class-actions][player-init]")
{
    using namespace bahamut::map;
    CommandAcquisition acquisition;
    auto               character        = MakeCharacter();
    character.parameters.mainSkill      = bahamut::ClassId::Gla;
    character.parameters.mainSkillLevel = 30;
    character.classLevels.gla           = 30;
    character.hotbar.classId            = bahamut::ClassId::Gla;
    character.hotbar.entries.clear();
    for (std::uint16_t slot = 0; slot < kVisibleActionSlotCount; ++slot)
    {
        const std::uint32_t command = 21000U + slot;
        acquisition.availabilityIndex.Add(bahamut::ClassId::Gla, 2, command);
        character.hotbar.entries.push_back({ slot, command, 0 });
    }

    std::vector<bahamut::protocol::SubPacket> sends;
    REQUIRE(runtime_detail::AppendAdditionalActionLevelUpdate(sends, character, acquisition, 1));
    for (std::uint16_t slot = 0; slot < kVisibleActionSlotCount; ++slot)
    {
        CAPTURE(slot);
        const std::string name    = "charaWork.parameterSave.commandSlot_compatibility[" + std::to_string(slot) + "]";
        std::size_t       matches = 0;
        for (const auto& packet : sends)
        {
            matches += CountProperty(packet, name);
        }
        CHECK(matches == 1);
    }
}

TEST_CASE("Additional actions keep standard job source boundaries", "[map][class-actions][player-init]")
{
    using namespace bahamut::map;

    struct Sources
    {
        bahamut::ClassId base;
        bahamut::ClassId job;
        bahamut::ClassId first;
        bahamut::ClassId second;
    };

    const std::array sources = {
        Sources{ bahamut::ClassId::Arc, bahamut::ClassId::Brd, bahamut::ClassId::Cnj, bahamut::ClassId::Thm },
        Sources{ bahamut::ClassId::Thm, bahamut::ClassId::Blm, bahamut::ClassId::Pug, bahamut::ClassId::Arc },
        Sources{ bahamut::ClassId::Lnc, bahamut::ClassId::Drg, bahamut::ClassId::Pug, bahamut::ClassId::Arc },
        Sources{ bahamut::ClassId::Pug, bahamut::ClassId::Mnk, bahamut::ClassId::Lnc, bahamut::ClassId::Arc },
        Sources{ bahamut::ClassId::Gla, bahamut::ClassId::Pld, bahamut::ClassId::Mrd, bahamut::ClassId::Cnj },
        Sources{ bahamut::ClassId::Mrd, bahamut::ClassId::War, bahamut::ClassId::Gla, bahamut::ClassId::Pug },
        Sources{ bahamut::ClassId::Cnj, bahamut::ClassId::Whm, bahamut::ClassId::Gla, bahamut::ClassId::Pug }
    };
    for (const auto& policy : sources)
    {
        auto character                 = MakeCharacter();
        character.parameters.mainSkill = policy.base;
        character.currentJob           = policy.job;
        CommandAcquisition acquisition;
        for (const auto source : { bahamut::ClassId::Arc, bahamut::ClassId::Cnj, bahamut::ClassId::Thm, bahamut::ClassId::Pug, bahamut::ClassId::Lnc, bahamut::ClassId::Mrd, bahamut::ClassId::Gla })
        {
            acquisition.availabilityIndex.Add(source, 1, 27150);
            CHECK(IsActionSourceCompatible(character, acquisition, 27150) ==
                  (source == policy.base || source == policy.first || source == policy.second));
        }
        acquisition.availabilityIndex.Add(policy.job, 1, 27150);
        CHECK(IsActionSourceCompatible(character, acquisition, 27150));
        acquisition.availabilityIndex.Add(policy.job == bahamut::ClassId::Pld ? bahamut::ClassId::Brd : bahamut::ClassId::Pld, 1, 27150);
        CHECK_FALSE(IsActionSourceCompatible(character, acquisition, 27150));
    }
}

TEST_CASE("Additional action SQL masks enforce weapon and discipline restrictions", "[map][class-actions][player-init]")
{
    using namespace bahamut::map;
    CommandAcquisition acquisition;
    acquisition.availabilityIndex.Add(bahamut::ClassId::Arc, 1, 27228, 1);    // Heavy Shot: DoW.
    acquisition.availabilityIndex.Add(bahamut::ClassId::Arc, 14, 27225, 64);  // Raging Strike: archery.
    acquisition.availabilityIndex.Add(bahamut::ClassId::Arc, 1, 27259, 0);    // Light Shot: native only.
    acquisition.availabilityIndex.Add(bahamut::ClassId::Cnj, 2, 27346, 3);    // Cure: DoW or DoM.
    acquisition.availabilityIndex.Add(bahamut::ClassId::Cnj, 10, 27342, 512); // Cleric Stance: conjury.
    auto character                 = MakeCharacter();
    character.parameters.mainSkill = bahamut::ClassId::Gla;
    CHECK(IsActionSourceCompatible(character, acquisition, 27228));
    CHECK_FALSE(IsActionSourceCompatible(character, acquisition, 27225));
    CHECK_FALSE(IsActionSourceCompatible(character, acquisition, 27259));
    CHECK(IsActionSourceCompatible(character, acquisition, 27346));
    CHECK_FALSE(IsActionSourceCompatible(character, acquisition, 27342));
    character.currentJob = bahamut::ClassId::Pld;
    CHECK_FALSE(IsActionSourceCompatible(character, acquisition, 27228));
    CHECK(IsActionSourceCompatible(character, acquisition, 27346));
    character.parameters.mainSkill = bahamut::ClassId::Thm;
    character.currentJob           = bahamut::kNoClassId;
    CHECK_FALSE(IsActionSourceCompatible(character, acquisition, 27228));
    CHECK(IsActionSourceCompatible(character, acquisition, 27346));
    character.parameters.mainSkill = bahamut::ClassId::Arc;
    CHECK(IsActionSourceCompatible(character, acquisition, 27225));
    CHECK(IsActionSourceCompatible(character, acquisition, 27259));
    character.parameters.mainSkill = bahamut::ClassId::Cnj;
    CHECK(IsActionSourceCompatible(character, acquisition, 27342));
}

TEST_CASE("Pending init compatibility preserves eligible legacy excess actions", "[map][class-actions][player-init]")
{
    using namespace bahamut::map;
    CommandAcquisition acquisition;
    acquisition.availabilityIndex.Add(bahamut::ClassId::Gla, 1, 27150, 1);
    acquisition.availabilityIndex.Add(bahamut::ClassId::Arc, 1, 27228, 1);
    acquisition.availabilityIndex.Add(bahamut::ClassId::Arc, 14, 27225, 64);
    acquisition.availabilityIndex.Add(bahamut::ClassId::Arc, 1, 27259, 0);
    acquisition.availabilityIndex.Add(bahamut::ClassId::Cnj, 2, 27346, 3);
    auto character                      = MakeCharacter();
    character.parameters.mainSkill      = bahamut::ClassId::Gla;
    character.parameters.mainSkillLevel = 1;
    character.classLevels.gla           = 1;
    character.classLevels.arc           = 14;
    character.classLevels.cnj           = 2;
    character.hotbar.classId            = bahamut::ClassId::Gla;
    character.hotbar.entries            = { { 0, 27150, 0 }, { 1, 27228, 0 }, { 2, 27225, 0 }, { 3, 27259, 0 }, { 4, 27346, 0 } };
    const auto layout                   = PrepareAdditionalActionLayout(character, acquisition);
    CHECK(layout.count == 4);
    CHECK(layout.capacity == 1);
    CHECK(CanUseAdditionalAction(character, acquisition, 27228));
    CHECK(CanUseAdditionalAction(character, acquisition, 27346));
    PlayerInitSessionFacts facts;
    facts.additionalActions = layout;
    const auto plan         = BuildInitialPlayerInitPlan(character, 0, facts);
    REQUIRE(plan.Succeeded());
    for (const std::uint16_t slot : std::array<std::uint16_t, 7>{ 0, 1, 2, 3, 4, 5, 39 })
    {
        CAPTURE(slot);
        std::optional<PropertyView> property;
        const auto*                 packet = FindPacketWithProperty(plan,
                                                                    "charaWork.parameterSave.commandSlot_compatibility[" + std::to_string(slot) + "]",
                                                                    property);
        REQUIRE(packet != nullptr);
        REQUIRE(property.has_value());
        CHECK(packet->payload[property->valueOffset] == (slot == 0 || slot == 1 || slot == 4 ? 1 : 0));
    }
    character.currentJob = bahamut::ClassId::Pld;
    const auto jobLayout = PrepareAdditionalActionLayout(character, acquisition);
    CHECK(jobLayout.compatibility[1] == 0);
    CHECK(jobLayout.compatibility[4] == 1);
    CHECK(character.hotbar.entries.size() == 5);
}
