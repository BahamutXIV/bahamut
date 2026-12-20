#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "actor/actor_event_conditions.h"
#include "actor/actor_event_conditions_json.h"
#include "actor/script/script_actor_lookup.h"
#include "common/db/fake_database.h"
#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "hash/murmur2.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/0x00ca_add_actor.h"
#include "protocol/game/s2c/0x00ce_set_actor_position.h"
#include "protocol/game/s2c/0x00d0_set_actor_speed.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/0x013d_set_display_name.h"
#include "protocol/game/s2c/0x0144_set_actor_sub_stat.h"
#include "protocol/game/s2c/0x0145_set_actor_icon.h"
#include "protocol/game/s2c/0x0179_set_actor_status_all.h"
#include "protocol/game/s2c/0x017b_change_shadow_actor_flag.h"
#include "protocol/game/support/group_wire.h"
#include "protocol/opcodes.h"
#include "retainer_meeting.h"

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::ParamAs;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

bool AlmostEqual(double left, double right)
{
    return std::fabs(left - right) < 0.0001;
}

std::uint8_t ReadUInt8At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    return packet.payload[offset];
}

std::uint32_t ReadUInt32At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    bahamut::protocol::ByteReader reader(
        std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadUInt32().value_or(0);
}

std::uint64_t ReadUInt64At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    bahamut::protocol::ByteReader reader(
        std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadUInt64().value_or(0);
}

bool PayloadMatchesString(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset,
    std::string_view                    value)
{
    if (packet.payload.size() < offset + value.size())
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

struct PropertyView
{
    std::uint8_t size        = 0;
    std::size_t  valueOffset = 0;
};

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
            return std::nullopt;
        }

        if (offset + 1 + sizeof(std::uint32_t) + size > packet.payload.size())
        {
            return std::nullopt;
        }

        const std::uint32_t actualPropertyId = ReadUInt32At(packet, offset + 1);
        if (actualPropertyId == propertyId)
        {
            return PropertyView{ size, offset + 1 + sizeof(std::uint32_t) };
        }

        offset += 1 + sizeof(std::uint32_t) + size;
    }

    return std::nullopt;
}

bahamut::map::RetainerMeetingRetainerState MakeRetainerPresentationState()
{
    bahamut::map::RetainerMeetingRetainerState retainer;
    retainer.retainerId          = 700;
    retainer.actorId             = bahamut::map::MakeNpcActorId(23001, 0);
    retainer.actorClassId        = 3001101;
    retainer.customDisplayName   = "Bellkeep";
    retainer.actorClassPath      = "/Chara/Npc/Retainer/OrdinaryRetainer";
    retainer.displayNameId       = 1900066;
    retainer.propertyFlags       = 19;
    retainer.eventConditionsJson = "{}";
    retainer.modelId             = 1;
    retainer.appearanceIds[0]    = 2;
    retainer.appearanceIds[13]   = 0xBEEF;
    retainer.position            = bahamut::map::CharacterPosition{ -1.000, 5.000, 0.000, 1.571 };
    return retainer;
}

bool PayloadRangeIsZero(const bahamut::protocol::SubPacket& packet, std::size_t start, std::size_t end)
{
    if (end > packet.payload.size())
    {
        return false;
    }

    for (std::size_t index = start; index < end; ++index)
    {
        if (packet.payload[index] != 0)
        {
            return false;
        }
    }

    return true;
}

TEST_CASE("Retainer meeting placement follows the bell and player position formula", "[map][map-retainer-meeting]")
{
    bahamut::map::CharacterPosition player;
    player.x = 10.000;
    player.y = 5.000;
    player.z = 0.000;

    bahamut::map::CharacterPosition bell;
    bell.x = 0.000;
    bell.y = 2.000;
    bell.z = 0.000;

    bahamut::map::RetainerMeetingPlacementResult placement =
        bahamut::map::BuildRetainerMeetingPlacement(player, bell);

    BAHAMUT_REQUIRE(placement.Succeeded(), "retainer placement should succeed");
    BAHAMUT_REQUIRE(AlmostEqual(placement.position.x, -1.0), "retainer placement should put retainer one unit beyond bell X");
    BAHAMUT_REQUIRE(AlmostEqual(placement.position.y, 5.0), "retainer placement should use player Y");
    BAHAMUT_REQUIRE(AlmostEqual(placement.position.z, 0.0), "retainer placement should preserve bell Z on this axis");
    BAHAMUT_REQUIRE(AlmostEqual(placement.position.rotation, std::atan2(11.0, 0.0)), "retainer placement should face the player with atan2 order");
}

TEST_CASE("Retainer meeting zero distance placement fails with a named error", "[map][map-retainer-meeting]")
{
    bahamut::map::CharacterPosition player;
    player.x = 3.000;
    player.y = 4.000;
    player.z = 5.000;

    bahamut::map::RetainerMeetingPlacementResult placement =
        bahamut::map::BuildRetainerMeetingPlacement(player, player);

    BAHAMUT_REQUIRE(!placement.Succeeded(), "zero-distance placement should fail");
    BAHAMUT_REQUIRE(placement.error == bahamut::map::RetainerMeetingPlacementError::ZeroDistance, "zero-distance placement should use a named failure");
}

TEST_CASE("Retainer meeting packets use the relation shape", "[map][map-retainer-meeting]")
{
    const std::uint32_t                playerActorId   = 0x100;
    const std::uint32_t                retainerActorId = bahamut::map::MakeNpcActorId(23001, 0);
    bahamut::map::RetainerMeetingCache cache =
        bahamut::map::BuildRetainerMeetingCache(
            playerActorId,
            "Aldric",
            retainerActorId,
            "Bellkeep",
            23001,
            77);

    std::optional<std::vector<bahamut::protocol::SubPacket>> packets =
        bahamut::map::BuildRetainerMeetingGroupPackets(cache, 88);
    std::optional<bahamut::protocol::SubPacket> init =
        bahamut::map::BuildRetainerMeetingInitWorkPacket(cache, 89);
    std::optional<bahamut::protocol::SubPacket> deleteGroup =
        bahamut::map::BuildRetainerMeetingDeletePacket(playerActorId, cache.state.groupId, 90);

    BAHAMUT_REQUIRE((packets.has_value() && packets->size() == 4 && init.has_value() && deleteGroup.has_value()), "retainer meeting packet set should build");

    const bahamut::protocol::SubPacket& header  = (*packets)[0];
    const bahamut::protocol::SubPacket& begin   = (*packets)[1];
    const bahamut::protocol::SubPacket& members = (*packets)[2];
    const bahamut::protocol::SubPacket& end     = (*packets)[3];

    BAHAMUT_REQUIRE(HasOpcode(header, bahamut::protocol::MapServerOpcode::GroupHeader), "retainer meeting should start with group header");
    BAHAMUT_REQUIRE(HasOpcode(begin, bahamut::protocol::MapServerOpcode::GroupMembersBegin), "retainer meeting should send group members begin");
    BAHAMUT_REQUIRE(HasOpcode(members, bahamut::protocol::MapServerOpcode::GroupMembersX08), "retainer meeting should send small member row packet");
    BAHAMUT_REQUIRE(HasOpcode(end, bahamut::protocol::MapServerOpcode::GroupMembersEnd), "retainer meeting should end member stream");
    BAHAMUT_REQUIRE(ReadUInt64At(header, 0x18) == bahamut::map::kRetainerMeetingRelationGroupId, "retainer meeting header should write group id");
    BAHAMUT_REQUIRE(ReadUInt32At(header, 0x30) == bahamut::protocol::game::support::GROUP_TYPE_RETAINER_MEETING_RELATION, "retainer meeting header should write group type");
    BAHAMUT_REQUIRE(ReadUInt32At(header, 0x74) == 2, "retainer meeting header should write two members");
    BAHAMUT_REQUIRE(ReadUInt32At(begin, 0x18) == 2, "retainer meeting begin should write two members");
    BAHAMUT_REQUIRE(ReadUInt32At(members, 0x10) == playerActorId, "retainer meeting should write player member actor");
    BAHAMUT_REQUIRE(ReadUInt32At(members, 0x18) == bahamut::map::kRetainerMeetingRelationMemberFlags, "retainer meeting player member should write flags");
    BAHAMUT_REQUIRE(ReadUInt32At(members, 0x40) == retainerActorId, "retainer meeting should write retainer member actor");
    BAHAMUT_REQUIRE(ReadUInt32At(members, 0x48) == bahamut::map::kRetainerMeetingRelationMemberFlags, "retainer meeting retainer member should write flags");
    BAHAMUT_REQUIRE(PayloadMatchesString(members, 0x1E, "Aldric"), "retainer meeting should write player name");
    BAHAMUT_REQUIRE(PayloadMatchesString(members, 0x4E, "Bellkeep"), "retainer meeting should write retainer name");
    BAHAMUT_REQUIRE(ReadUInt64At(end, 0x10) == bahamut::map::kRetainerMeetingRelationGroupId, "retainer meeting end should write group id");
    BAHAMUT_REQUIRE(HasOpcode(*init, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues), "retainer meeting init should use group work packet");
    BAHAMUT_REQUIRE(ReadUInt64At(*init, 0x00) == bahamut::map::kRetainerMeetingRelationGroupId, "retainer meeting init should write group id");
    BAHAMUT_REQUIRE((ReadUInt8At(*init, 0x08) == 7 && ReadUInt8At(*init, 0x09) == 0x88), "retainer meeting init should write empty /_init target payload");
    BAHAMUT_REQUIRE(PayloadMatchesString(*init, 0x0A, "/_init"), "retainer meeting init should target /_init");
    BAHAMUT_REQUIRE(HasOpcode(*deleteGroup, bahamut::protocol::MapServerOpcode::DeleteGroup), "retainer meeting delete should use DeleteGroup");
    BAHAMUT_REQUIRE(ReadUInt64At(*deleteGroup, 0x08) == bahamut::map::kRetainerMeetingRelationGroupId, "retainer meeting delete should write group id");
}

TEST_CASE("Retainer actor spawn contract keeps packet order and blockers", "[map][map-retainer-meeting]")
{
    bahamut::map::RetainerActorSpawnSourceContract contract =
        bahamut::map::BuildRetainerActorSpawnSourceContract();
    const std::vector<bahamut::map::RetainerActorSpawnStepKind> expectedOrder = {
        bahamut::map::RetainerActorSpawnStepKind::AddActorPacket,
        bahamut::map::RetainerActorSpawnStepKind::EventConditionPackets,
        bahamut::map::RetainerActorSpawnStepKind::SetActorSpeedPacket,
        bahamut::map::RetainerActorSpawnStepKind::SetActorPositionPacket,
        bahamut::map::RetainerActorSpawnStepKind::SetActorAppearancePacket,
        bahamut::map::RetainerActorSpawnStepKind::SetDisplayNamePacket,
        bahamut::map::RetainerActorSpawnStepKind::SetActorStatePacket,
        bahamut::map::RetainerActorSpawnStepKind::SetActorSubStatPacket,
        bahamut::map::RetainerActorSpawnStepKind::SetActorStatusAllPacket,
        bahamut::map::RetainerActorSpawnStepKind::SetActorIconPacket,
        bahamut::map::RetainerActorSpawnStepKind::SetActorIsZoningPacket,
        bahamut::map::RetainerActorSpawnStepKind::ActorInstantiatePacket,
        bahamut::map::RetainerActorSpawnStepKind::SetActorPropertyInitPackets,
        bahamut::map::RetainerActorSpawnStepKind::EventStatusPackets
    };

    BAHAMUT_REQUIRE(contract.packetOrder == expectedOrder, "retainer actor presentation contract should keep packet order");
    BAHAMUT_REQUIRE(contract.actorClassPathAvailable, "retainer actor presentation should source actor class path");
    BAHAMUT_REQUIRE(contract.appearanceAvailable, "retainer actor presentation should source appearance data");
    BAHAMUT_REQUIRE(contract.eventConditionsAvailable, "retainer actor presentation should source empty retainer event conditions");
    BAHAMUT_REQUIRE(contract.propertyFlagsAvailable, "retainer actor presentation should source property flags");
    BAHAMUT_REQUIRE(contract.npcInitPropertiesAvailable, "retainer actor presentation should source NPC init properties");
    BAHAMUT_REQUIRE(!contract.marketPacketsAllowed, "retainer actor presentation should not allow market packets");
}

TEST_CASE("Retainer actor name uses the lowercase hex format", "[map][map-retainer-meeting]")
{
    BAHAMUT_REQUIRE(bahamut::map::BuildRetainerActorName(0x4ABC) == "_rtnre0004abc", "retainer actor name should use lower hex x7 format");
}

TEST_CASE("Retainer actor script path follows the NPC constructor rules", "[map][map-retainer-meeting]")
{
    std::optional<std::string> className =
        bahamut::map::BuildNpcClassName("/Chara/Npc/Retainer/OrdinaryRetainer");
    std::optional<std::string> scriptPath =
        bahamut::map::BuildNpcScriptPath("/Chara/Npc/Retainer/OrdinaryRetainer");

    BAHAMUT_REQUIRE((className.has_value() && *className == "OrdinaryRetainer"), "retainer script bind should use final actor class path component");
    BAHAMUT_REQUIRE((scriptPath.has_value() && *scriptPath == "/chara/npc/retainer/OrdinaryRetainer"), "retainer script bind should lowercase parent path only");
}

TEST_CASE("Retainer actor spawn fixed packets match snapshots", "[map][map-retainer-meeting]")
{
    const std::uint32_t                        retainerActorId = bahamut::map::MakeNpcActorId(23001, 0);
    bahamut::map::RetainerMeetingRetainerState retainer;
    retainer.actorId           = retainerActorId;
    retainer.customDisplayName = "Bellkeep";
    retainer.position          = bahamut::map::CharacterPosition{ -1.000, 5.000, 0.000, 1.571 };

    const std::array<std::uint16_t, bahamut::protocol::map::kSetActorStatusAllCount> statusIds = {};
    const bahamut::protocol::map::ActorSubStat                                       subStat;

    std::optional<bahamut::protocol::SubPacket> addActor =
        bahamut::protocol::map::BuildAddActorPacket(
            retainer.actorId,
            bahamut::protocol::map::kAddActorSpawnValue);
    std::optional<bahamut::protocol::SubPacket> speed =
        bahamut::protocol::map::BuildSetActorSpeedPacket(retainer.actorId);
    std::optional<bahamut::protocol::SubPacket> position =
        bahamut::protocol::map::BuildSetActorPositionPacket(
            retainer.actorId,
            retainer.actorId,
            static_cast<float>(retainer.position.x),
            static_cast<float>(retainer.position.y),
            static_cast<float>(retainer.position.z),
            static_cast<float>(retainer.position.rotation),
            bahamut::map::kRetainerActorSpawnType,
            false);
    std::optional<bahamut::protocol::SubPacket> name =
        bahamut::protocol::map::BuildSetDisplayNamePacket(
            retainer.actorId,
            bahamut::protocol::map::kSetDisplayNameCustomNameId,
            retainer.customDisplayName);
    std::optional<bahamut::protocol::SubPacket> state =
        bahamut::protocol::map::BuildSetActorStatePacket(
            retainer.actorId,
            bahamut::protocol::map::kSetActorStatePassive,
            bahamut::protocol::map::kSetActorSubStateNone);
    std::optional<bahamut::protocol::SubPacket> subStatPacket =
        bahamut::protocol::map::BuildSetActorSubStatPacket(retainer.actorId, subStat);
    std::optional<bahamut::protocol::SubPacket> statuses =
        bahamut::protocol::map::BuildSetActorStatusAllPacket(retainer.actorId, statusIds);
    std::optional<bahamut::protocol::SubPacket> icon =
        bahamut::protocol::map::BuildSetActorIconPacket(retainer.actorId);
    std::optional<bahamut::protocol::SubPacket> isZoning =
        bahamut::protocol::map::BuildChangeShadowActorFlagPacket(retainer.actorId, false);

    BAHAMUT_REQUIRE((addActor.has_value() && speed.has_value() && position.has_value() && name.has_value() && state.has_value() && subStatPacket.has_value() && statuses.has_value() && icon.has_value() && isZoning.has_value()), "retainer fixed presentation packets should build");

    BAHAMUT_REQUIRE(HasOpcode(*addActor, bahamut::protocol::MapServerOpcode::AddActor), "retainer presentation should start from AddActor");
    BAHAMUT_REQUIRE(addActor->payload[0] == bahamut::protocol::map::kAddActorSpawnValue, "retainer AddActor should use value 8");
    BAHAMUT_REQUIRE(HasOpcode(*speed, bahamut::protocol::MapServerOpcode::SetActorSpeed), "retainer presentation should send speed packet");
    BAHAMUT_REQUIRE(ReadUInt32At(*speed, 0x80) == 4, "retainer speed should use four-entry footer");
    BAHAMUT_REQUIRE(HasOpcode(*position, bahamut::protocol::MapServerOpcode::SetActorPosition), "retainer presentation should send position packet");
    BAHAMUT_REQUIRE(ReadUInt32At(*position, 0x04) == retainer.actorId, "retainer position should target the retainer actor id");
    BAHAMUT_REQUIRE(ReadUInt8At(*position, 0x24) == bahamut::map::kRetainerActorSpawnType, "retainer position should use Npc override spawn type zero");
    BAHAMUT_REQUIRE(ReadUInt8At(*position, 0x26) == 0, "retainer position should not mark the actor as zoning");
    BAHAMUT_REQUIRE(HasOpcode(*name, bahamut::protocol::MapServerOpcode::SetDisplayName), "retainer presentation should send custom name packet");
    BAHAMUT_REQUIRE(ReadUInt32At(*name, 0x00) == bahamut::protocol::map::kSetDisplayNameCustomNameId, "retainer name should use custom display-name id");
    BAHAMUT_REQUIRE(PayloadMatchesString(*name, 0x04, "Bellkeep"), "retainer name should write selected retainer name");
    BAHAMUT_REQUIRE(HasOpcode(*state, bahamut::protocol::MapServerOpcode::SetActorState), "retainer presentation should send passive state");
    BAHAMUT_REQUIRE(ReadUInt64At(*state, 0x00) == bahamut::protocol::map::kSetActorStatePassive, "retainer state should use passive state with no substate");
    BAHAMUT_REQUIRE(HasOpcode(*subStatPacket, bahamut::protocol::MapServerOpcode::SetActorSubStat), "retainer presentation should send substat packet");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*subStatPacket, 0, subStatPacket->payload.size()), "retainer default substat should be zeroed");
    BAHAMUT_REQUIRE(HasOpcode(*statuses, bahamut::protocol::MapServerOpcode::SetActorStatusAll), "retainer presentation should send all-status packet");
    BAHAMUT_REQUIRE(PayloadRangeIsZero(*statuses, 0, statuses->payload.size()), "retainer default statuses should be zeroed");
    BAHAMUT_REQUIRE(HasOpcode(*icon, bahamut::protocol::MapServerOpcode::SetActorIcon), "retainer presentation should send icon packet");
    BAHAMUT_REQUIRE(ReadUInt32At(*icon, 0x00) == bahamut::protocol::map::kSetActorIconNone, "retainer icon should default to none");
    BAHAMUT_REQUIRE(HasOpcode(*isZoning, bahamut::protocol::MapServerOpcode::ChangeShadowActorFlag), "retainer presentation should send zoning dim packet");
    BAHAMUT_REQUIRE(isZoning->payload[0] == 0, "retainer zoning dim packet should be false");
}

TEST_CASE("Retainer actor spawn builds the packet set", "[map][map-retainer-meeting]")
{
    bahamut::map::RetainerMeetingRetainerState retainer = MakeRetainerPresentationState();
    bahamut::map::RetainerActorSpawnResult     result =
        bahamut::map::BuildRetainerActorSpawnPackets(retainer);

    BAHAMUT_REQUIRE(result.Succeeded(), "retainer actor presentation should build");

    const std::vector<bahamut::protocol::SubPacket>& packets = result.packets;
    BAHAMUT_REQUIRE(packets.size() == 12, "retainer actor presentation should omit empty event condition/status packets");

    const bahamut::protocol::SubPacket& addActor            = packets[0];
    const bahamut::protocol::SubPacket& appearance          = packets[3];
    const bahamut::protocol::SubPacket& name                = packets[4];
    const bahamut::protocol::SubPacket& instantiate         = packets[10];
    const bahamut::protocol::SubPacket& initProperties      = packets[11];
    constexpr std::string_view          kExpectedScriptPath = "/chara/npc/retainer/OrdinaryRetainer";
    const std::size_t                   firstFalseOffset    = 0x45 + kExpectedScriptPath.size() + 1;
    const std::vector<std::uint8_t>     expectedTail        = {
        0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x00, 0x2D, 0xCB, 0x0D, 0x04, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0F
    };
    BAHAMUT_REQUIRE((instantiate.payload.size() >= firstFalseOffset + expectedTail.size() && std::equal(expectedTail.begin(), expectedTail.end(), instantiate.payload.begin() + firstFalseOffset)), "retainer constructor must preserve its complete typed-Lua tail");
    std::optional<PropertyView> potential =
        FindProperty(initProperties, "charaWork.battleSave.potencial");
    std::optional<PropertyView> property0 =
        FindProperty(initProperties, "charaWork.property[0]");
    std::optional<PropertyView> property4 =
        FindProperty(initProperties, "charaWork.property[4]");
    std::optional<PropertyView> stateMainSkill =
        FindProperty(initProperties, "charaWork.parameterSave.state_mainSkill[0]");
    std::optional<PropertyView> hateType =
        FindProperty(initProperties, "npcWork.hateType");

    BAHAMUT_REQUIRE(HasOpcode(addActor, bahamut::protocol::MapServerOpcode::AddActor), "retainer presentation should start with AddActor");
    BAHAMUT_REQUIRE(HasOpcode(appearance, bahamut::protocol::MapServerOpcode::SetActorAppearance), "retainer presentation should send sourced appearance");
    BAHAMUT_REQUIRE(ReadUInt32At(appearance, 0x00) == retainer.modelId, "retainer presentation should write sourced model id");
    BAHAMUT_REQUIRE(ReadUInt32At(appearance, 0x04 + (13 * 8)) == 13, "retainer presentation should write body appearance slot index");
    BAHAMUT_REQUIRE(ReadUInt32At(appearance, 0x08 + (13 * 8)) == 0xBEEF, "retainer presentation should write body appearance value");
    BAHAMUT_REQUIRE(HasOpcode(name, bahamut::protocol::MapServerOpcode::SetDisplayName), "retainer presentation should send custom display name");
    BAHAMUT_REQUIRE(ReadUInt32At(name, 0x00) == bahamut::protocol::map::kSetDisplayNameCustomNameId, "retainer custom name should override sourced display id");
    BAHAMUT_REQUIRE(HasOpcode(instantiate, bahamut::protocol::MapServerOpcode::ActorInstantiate), "retainer presentation should bind actor script");
    BAHAMUT_REQUIRE(PayloadMatchesString(instantiate, 0x04, "_rtnre"), "retainer instantiate should use retainer actor name");
    BAHAMUT_REQUIRE(PayloadMatchesString(instantiate, 0x24, "OrdinaryRetainer"), "retainer instantiate should use actor class name");
    BAHAMUT_REQUIRE((instantiate.payload[0x44] == 0x02 && PayloadMatchesString(instantiate, 0x45, kExpectedScriptPath)), "retainer instantiate should write script path param");
    BAHAMUT_REQUIRE(instantiate.payload[firstFalseOffset] == 0x04, "retainer instantiate should write first false script-bind param");
    BAHAMUT_REQUIRE(HasOpcode(initProperties, bahamut::protocol::MapServerOpcode::SetActorProperty), "retainer presentation should send NPC init properties");
    BAHAMUT_REQUIRE(PayloadMatchesString(initProperties, initProperties.payload[0] - 5, "/_init"), "retainer init properties should target /_init");
    BAHAMUT_REQUIRE((potential.has_value() && potential->size == 4), "retainer init should include potential float");
    BAHAMUT_REQUIRE((property0.has_value() && initProperties.payload[property0->valueOffset] == 1), "retainer init should include property flag zero");
    BAHAMUT_REQUIRE((property4.has_value() && initProperties.payload[property4->valueOffset] == 1), "retainer init should include property flag four");
    BAHAMUT_REQUIRE((stateMainSkill.has_value() && initProperties.payload[stateMainSkill->valueOffset] == 3), "retainer init should include source-shaped main skill");
    BAHAMUT_REQUIRE((hateType.has_value() && initProperties.payload[hateType->valueOffset] == 1), "retainer init should include default NPC enmity type");
}

TEST_CASE("Retainer actor spawn rejects unsupported event conditions", "[map][map-retainer-meeting]")
{
    bahamut::map::RetainerMeetingRetainerState retainer = MakeRetainerPresentationState();
    retainer.eventConditionsJson                        = "{\"talkEventConditions\":[{\"conditionName\":";

    bahamut::map::RetainerActorSpawnResult result =
        bahamut::map::BuildRetainerActorSpawnPackets(retainer);

    BAHAMUT_REQUIRE(!result.Succeeded(), "retainer presentation should reject unparseable event conditions");
    BAHAMUT_REQUIRE(result.error == bahamut::map::RetainerActorSpawnError::UnsupportedEventConditions, "retainer presentation should preserve unsupported event-condition error");
    BAHAMUT_REQUIRE(result.packets.empty(), "retainer presentation should not emit partial packets on unsupported conditions");
}

TEST_CASE("Retainer actor spawn sends event conditions", "[map][map-retainer-meeting]")
{
    bahamut::map::RetainerMeetingRetainerState retainer = MakeRetainerPresentationState();
    const auto                                 plain    = bahamut::map::BuildRetainerActorSpawnPackets(retainer);
    retainer.eventConditionsJson                        = "{\"talkEventConditions\":[{\"unknown1\":4,\"unknown2\":0,\"conditionName\":\"talkDefault\"}]}";
    const auto result                                   = bahamut::map::BuildRetainerActorSpawnPackets(retainer);
    const auto conditions                               = bahamut::map::ParseActorEventConditions(retainer.eventConditionsJson);
    BAHAMUT_REQUIRE((plain.Succeeded() && result.Succeeded() && conditions.has_value()), "retainer presentation should accept parseable event conditions");
    const auto definitions = bahamut::map::BuildActorEventConditionPacketPlan(retainer.actorId, *conditions);
    const auto statuses    = bahamut::map::BuildActorEventStatusPacketPlan(retainer.actorId, *conditions);
    BAHAMUT_REQUIRE((result.packets.size() == plain.packets.size() + definitions.entries.size() + statuses.entries.size() && !definitions.entries.empty() && !statuses.entries.empty()), "retainer presentation should add one packet per condition definition and status");
    // Definitions follow the add-actor packet; statuses close the presentation.
    bool ok = true;
    for (std::size_t index = 0; index < definitions.entries.size(); ++index)
    {
        ok = ok && result.packets[1 + index].payload == definitions.entries[index].packet->payload;
    }
    for (std::size_t index = 0; index < statuses.entries.size(); ++index)
    {
        ok = ok && result.packets[result.packets.size() - statuses.entries.size() + index].payload == statuses.entries[index].packet->payload;
    }
    BAHAMUT_REQUIRE(ok, "retainer presentation should send the normal NPC condition packets");
}

const std::vector<std::string> kRetainerColumns = {
    "id", "name", "actor_class_id", "class_path", "display_name_id", "property_flags", "event_conditions", "push_command", "push_command_sub", "push_command_priority", "base", "size", "hair_style", "hair_highlight_color", "hair_variation", "face_type", "characteristics", "characteristics_color", "face_eyebrows", "face_iris_size", "face_eye_shape", "face_nose", "face_features", "face_mouth", "ears", "hair_color", "skin_color", "eye_color", "voice", "main_hand", "off_hand", "sp_main_hand", "sp_off_hand", "throwing", "pack", "pouch", "head", "body", "legs", "hands", "feet", "waist", "neck", "left_ear", "right_ear", "left_index", "right_index", "left_finger", "right_finger"
};

void AppendAppearanceColumns(Row& row, bool missingAppearance)
{
    if (missingAppearance)
    {
        for (std::size_t index = 0; index < 39; ++index)
        {
            row.push_back(Cell{});
        }
        return;
    }

    const std::int64_t values[39] = {
        1, 2, 6, 4, 5, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 1, 3, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28
    };
    for (std::int64_t value : values)
    {
        row.push_back(value);
    }
}

Row MakeRetainerRow(
    std::uint32_t              id,
    std::string                name,
    std::uint32_t              actorClassId,
    std::optional<std::string> actorClassPath =
        std::string("/Chara/Npc/Retainer/OrdinaryRetainer"),
    std::optional<std::string> eventConditions   = std::string("{}"),
    bool                       missingAppearance = false)
{
    Row row;
    row.push_back(static_cast<std::int64_t>(id));
    row.push_back(std::move(name));
    row.push_back(static_cast<std::int64_t>(actorClassId));
    row.push_back(actorClassPath.has_value() ? Cell(std::move(*actorClassPath)) : Cell{});
    row.push_back(static_cast<std::int64_t>(1900066));
    row.push_back(static_cast<std::int64_t>(19));
    row.push_back(eventConditions.has_value() ? Cell(std::move(*eventConditions)) : Cell{});
    row.push_back(static_cast<std::int64_t>(0));
    row.push_back(static_cast<std::int64_t>(0));
    row.push_back(static_cast<std::int64_t>(0));
    AppendAppearanceColumns(row, missingAppearance);
    return row;
}

TEST_CASE("Loading a player retainer binds the index offset and maps the row", "[map][map-retainer-meeting]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kRetainerColumns, { MakeRetainerRow(0x200, "Bellkeep", 3001101) });

    bahamut::map::RetainerLoadResult result = bahamut::map::LoadPlayerRetainer(100, 2);

    BAHAMUT_REQUIRE(result.Succeeded(), "retainer lookup should succeed");
    BAHAMUT_REQUIRE(result.retainer.has_value(), "retainer lookup should return retainer");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "retainer lookup should execute one query");

    const auto&                         params   = fake.db.calls[0].params;
    const bahamut::map::PlayerRetainer& retainer = *result.retainer;

    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::map::kGetPlayerRetainerSql, "retainer lookup should use LoadRetainer join");
    BAHAMUT_REQUIRE(params.size() == 2, "retainer lookup should bind character id and offset");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(params[0]) == 100, "retainer lookup should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(params[1]) == 1, "retainer lookup should preserve one-based index offset");
    BAHAMUT_REQUIRE(retainer.id == 0x200, "retainer lookup should map retainer id");
    BAHAMUT_REQUIRE(retainer.name == "Bellkeep", "retainer lookup should map name");
    BAHAMUT_REQUIRE(retainer.actorClassId == 3001101, "retainer lookup should map actor class id");
    BAHAMUT_REQUIRE(retainer.actorClassPath == "/Chara/Npc/Retainer/OrdinaryRetainer", "retainer lookup should map actor class path");
    BAHAMUT_REQUIRE(retainer.displayNameId == 1900066, "retainer lookup should map actor class display name");
    BAHAMUT_REQUIRE(retainer.propertyFlags == 19, "retainer lookup should map actor class property flags");
    BAHAMUT_REQUIRE(retainer.eventConditionsJson == "{}", "retainer lookup should map event-condition placeholder");
    BAHAMUT_REQUIRE(retainer.modelId == 1, "retainer lookup should map appearance base");
    BAHAMUT_REQUIRE(retainer.appearanceIds[0] == 2, "retainer lookup should map appearance size");
    BAHAMUT_REQUIRE(retainer.appearanceIds[1] == (1U | (2U << 10) | (3U << 20)), "retainer lookup should pack color info");
    BAHAMUT_REQUIRE(retainer.appearanceIds[2] == (7U << 8), "retainer lookup should pack face info");
    BAHAMUT_REQUIRE(retainer.appearanceIds[3] == (4U | (5U << 5) | (6U << 10)), "retainer lookup should pack highlight hair");
    BAHAMUT_REQUIRE(retainer.appearanceIds[19] == 23, "retainer lookup should map left ear");
    BAHAMUT_REQUIRE(retainer.appearanceIds[20] == 24, "retainer lookup should map right ear");
    BAHAMUT_REQUIRE(retainer.appearanceIds[25] == 25, "retainer lookup should keep left-index source in right-index slot");
    BAHAMUT_REQUIRE(retainer.appearanceIds[26] == 26, "retainer lookup should keep right-index source in left-index slot");
}

TEST_CASE("A missing player retainer maps to NotFound", "[map][map-retainer-meeting]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kRetainerColumns, {});

    bahamut::map::RetainerLoadResult result = bahamut::map::LoadPlayerRetainer(100, 1);

    BAHAMUT_REQUIRE(!result.Succeeded(), "missing retainer lookup should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::RetainerRepositoryError::NotFound, "missing retainer lookup should report not found");
    BAHAMUT_REQUIRE(result.dbStatus.Succeeded(), "missing retainer lookup should preserve successful db status");
    BAHAMUT_REQUIRE(!result.retainer.has_value(), "missing retainer lookup should not return retainer");
}

TEST_CASE("A missing retainer actor class maps to an invalid row", "[map][map-retainer-meeting]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kRetainerColumns, { MakeRetainerRow(0x200, "Bellkeep", 3001101, std::nullopt) });

    bahamut::map::RetainerLoadResult result = bahamut::map::LoadPlayerRetainer(100, 1);

    BAHAMUT_REQUIRE(!result.Succeeded(), "missing actor class lookup should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::RetainerRepositoryError::InvalidRow, "missing actor class lookup should report invalid row");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "missing actor class lookup should report db query failed status");
}

TEST_CASE("A missing retainer appearance maps to an invalid row", "[map][map-retainer-meeting]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kRetainerColumns, { MakeRetainerRow(0x200, "Bellkeep", 3001101, std::string("/Chara/Npc/Retainer/OrdinaryRetainer"), std::string("{}"), true) });

    bahamut::map::RetainerLoadResult result = bahamut::map::LoadPlayerRetainer(100, 1);

    BAHAMUT_REQUIRE(!result.Succeeded(), "missing appearance lookup should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::RetainerRepositoryError::InvalidRow, "missing appearance lookup should report invalid row");
}

TEST_CASE("A zero retainer index maps to an invalid row before the query", "[map][map-retainer-meeting]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kRetainerColumns, { MakeRetainerRow(0x200, "Bellkeep", 3001101) });

    bahamut::map::RetainerLoadResult result = bahamut::map::LoadPlayerRetainer(100, 0);

    BAHAMUT_REQUIRE(!result.Succeeded(), "zero retainer index should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::RetainerRepositoryError::InvalidRow, "zero retainer index should report invalid row");
    BAHAMUT_REQUIRE(fake.db.calls.empty(), "zero retainer index should not execute query");
}

TEST_CASE("A retainer query failure maps to QueryFailed", "[map][map-retainer-meeting]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::RetainerLoadResult result = bahamut::map::LoadPlayerRetainer(100, 1);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed retainer lookup should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::RetainerRepositoryError::QueryFailed, "failed retainer lookup should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed retainer lookup should preserve db status");
}

} // namespace
