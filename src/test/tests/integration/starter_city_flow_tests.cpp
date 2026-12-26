#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "actor/script/script_actor_spawn.h"
#include "character/character_creator_utils.h"
#include "data/lobby_data.h"
#include "data/lobby_data_response.h"
#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "harness/starter_actions.h"
#include "harness/test_application.h"
#include "hash/murmur2.h"
#include "inventory/item_package.h"
#include "ipc.h"
#include "map/map_runtime_social.h"
#include "map_runtime.h"
#include "packets/support/chara_info.h"
#include "protocol/base_packet.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/s2c/0x0003_send_message.h"
#include "protocol/game/s2c/0x0005_set_map.h"
#include "protocol/game/s2c/0x000c_set_music.h"
#include "protocol/game/s2c/0x000d_set_weather.h"
#include "protocol/game/s2c/0x0010_set_dalamud.h"
#include "protocol/game/s2c/0x00ca_add_actor.h"
#include "protocol/game/s2c/0x00ce_set_actor_position.h"
#include "protocol/game/s2c/0x00d0_set_actor_speed.h"
#include "protocol/game/s2c/0x00d6_set_actor_appearance.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/game/s2c/0x013d_set_display_name.h"
#include "protocol/game/s2c/0x017c_group_header.h"
#include "protocol/game/s2c/0x0196_set_special_event_work.h"
#include "protocol/game/s2c/0x019a_set_completed_achievements.h"
#include "protocol/game/support/group_wire.h"
#include "protocol/opcodes.h"
#include "protocol/packet_route.h"
#include "protocol/sub_packet.h"
#include "route/route_table.h"
#include "settings.h"
#include "world_packet_processor.h"
#include "zone/zone_record.h"

namespace
{

inline constexpr std::uint32_t kSessionId           = 0x100;
inline constexpr std::uint8_t  kGridaniaInitialTown = 2;
inline constexpr std::uint32_t kGridaniaZoneId      = 166;

struct PropertyView
{
    std::uint8_t size        = 0;
    std::size_t  valueOffset = 0;
};

std::string Hex(std::uint16_t value)
{
    constexpr char kDigits[] = "0123456789ABCDEF";
    std::string    text      = "0x0000";
    for (int shift = 12, index = 2; shift >= 0; shift -= 4, ++index)
    {
        text[static_cast<std::size_t>(index)] = kDigits[(value >> shift) & 0x0F];
    }

    return text;
}

std::optional<std::uint16_t> Opcode(const bahamut::protocol::SubPacket& packet)
{
    return packet.GameOpcode().value_or(packet.header.type);
}

std::string FamilyName(const bahamut::protocol::SubPacket& packet)
{
    std::optional<std::uint16_t> opcode = Opcode(packet);
    return opcode.has_value() ? Hex(*opcode) : "none";
}

std::optional<std::uint8_t> ReadUInt8At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset >= packet.payload.size())
    {
        return std::nullopt;
    }

    return packet.payload[offset];
}

std::optional<std::uint16_t> ReadUInt16At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset > packet.payload.size() || sizeof(std::uint16_t) > packet.payload.size() - offset)
    {
        return std::nullopt;
    }

    std::uint16_t value = 0;
    for (std::size_t index = 0; index < sizeof(std::uint16_t); ++index)
    {
        value |= static_cast<std::uint16_t>(packet.payload[offset + index]) << (8 * index);
    }

    return value;
}

std::optional<std::uint32_t> ReadUInt32At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset > packet.payload.size() || sizeof(std::uint32_t) > packet.payload.size() - offset)
    {
        return std::nullopt;
    }

    std::uint32_t value = 0;
    for (std::size_t index = 0; index < sizeof(std::uint32_t); ++index)
    {
        value |= static_cast<std::uint32_t>(packet.payload[offset + index]) << (8 * index);
    }

    return value;
}

std::optional<float> ReadFloat32At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    std::optional<std::uint32_t> encoded = ReadUInt32At(packet, offset);
    if (!encoded.has_value())
    {
        return std::nullopt;
    }

    float value = 0.0F;
    std::memcpy(&value, &*encoded, sizeof(value));
    return value;
}

std::optional<std::uint64_t> ReadUInt64At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset > packet.payload.size() || sizeof(std::uint64_t) > packet.payload.size() - offset)
    {
        return std::nullopt;
    }

    std::uint64_t value = 0;
    for (std::size_t index = 0; index < sizeof(std::uint64_t); ++index)
    {
        value |= static_cast<std::uint64_t>(packet.payload[offset + index]) << (8 * index);
    }

    return value;
}

bool PayloadRangeIsZero(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         begin,
    std::size_t                         end)
{
    if (begin > packet.payload.size() || end > packet.payload.size() || begin > end)
    {
        return false;
    }

    return std::all_of(
        packet.payload.begin() + static_cast<std::ptrdiff_t>(begin),
        packet.payload.begin() + static_cast<std::ptrdiff_t>(end),
        [](std::uint8_t value)
        {
            return value == 0;
        });
}

bool FloatMatches(std::optional<float> actual, double expected)
{
    return actual.has_value() && std::fabs(static_cast<double>(*actual) - expected) < 0.0001;
}

bool PayloadMatchesString(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset,
    std::string_view                    value)
{
    if (offset > packet.payload.size() || value.size() > packet.payload.size() - offset)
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

bool PayloadMatchesBytes(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset,
    std::span<const std::uint8_t>       value)
{
    if (offset > packet.payload.size() || value.size() > packet.payload.size() - offset)
    {
        return false;
    }

    return std::equal(value.begin(), value.end(), packet.payload.begin() + offset);
}

std::size_t CountOpcode(
    std::span<const bahamut::protocol::SubPacket> packets,
    bahamut::protocol::MapServerOpcode            opcode)
{
    const std::uint16_t rawOpcode = static_cast<std::uint16_t>(opcode);
    return static_cast<std::size_t>(std::count_if(
        packets.begin(),
        packets.end(),
        [rawOpcode](const bahamut::protocol::SubPacket& packet)
        {
            return packet.GameOpcode() == rawOpcode;
        }));
}

std::size_t CountOpcodeInRange(
    std::span<const bahamut::protocol::SubPacket> packets,
    bahamut::protocol::MapServerOpcode            opcode,
    std::size_t                                   begin,
    std::size_t                                   end)
{
    const std::size_t boundedBegin = std::min(begin, packets.size());
    const std::size_t boundedEnd   = std::min(std::max(end, boundedBegin), packets.size());
    return CountOpcode(packets.subspan(boundedBegin, boundedEnd - boundedBegin), opcode);
}

std::optional<std::size_t> FindOpcodeIndex(
    std::span<const bahamut::protocol::SubPacket> packets,
    bahamut::protocol::MapServerOpcode            opcode,
    std::size_t                                   begin)
{
    for (std::size_t index = begin; index < packets.size(); ++index)
    {
        if (HasOpcode(packets[index], opcode))
        {
            return index;
        }
    }

    return std::nullopt;
}

std::optional<PropertyView> FindSetActorProperty(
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
        std::optional<std::uint32_t> actualPropertyId = ReadUInt32At(packet, offset);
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

const bahamut::protocol::SubPacket* FindSetActorPropertyPacket(
    std::span<const bahamut::protocol::SubPacket> packets,
    std::string_view                              name,
    std::optional<PropertyView>&                  property)
{
    property = std::nullopt;

    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        property = FindSetActorProperty(packet, name);
        if (property.has_value())
        {
            return &packet;
        }
    }

    return nullptr;
}

std::optional<std::size_t> FindOpcodeSourceIndex(
    std::span<const bahamut::protocol::SubPacket> packets,
    bahamut::protocol::MapServerOpcode            opcode,
    std::uint32_t                                 sourceId,
    std::size_t                                   begin,
    std::size_t                                   end)
{
    const std::size_t boundedEnd = std::min(end, packets.size());
    for (std::size_t index = begin; index < boundedEnd; ++index)
    {
        if (HasOpcode(packets[index], opcode) && packets[index].header.sourceId == sourceId)
        {
            return index;
        }
    }

    return std::nullopt;
}

std::size_t CountWorldClientOpcode(
    std::span<const bahamut::world::WorldClientPacketSend> sends,
    bahamut::protocol::MapServerOpcode                     opcode)
{
    const std::uint16_t rawOpcode = static_cast<std::uint16_t>(opcode);
    return static_cast<std::size_t>(std::count_if(
        sends.begin(),
        sends.end(),
        [rawOpcode](const bahamut::world::WorldClientPacketSend& send)
        {
            return send.packet.GameOpcode() == rawOpcode;
        }));
}

struct FlowSequenceReport
{
    std::vector<std::string> missing;
    std::vector<std::string> extra;
    std::vector<std::string> misordered;

    [[nodiscard]] bool Succeeded() const
    {
        return missing.empty() && extra.empty() && misordered.empty();
    }

    [[nodiscard]] std::string Text() const
    {
        std::ostringstream output;
        auto               writeList =
            [&output](std::string_view label, const std::vector<std::string>& values)
        {
            output << label << '=';
            if (values.empty())
            {
                output << "none";
            }
            else
            {
                for (std::size_t index = 0; index < values.size(); ++index)
                {
                    if (index != 0)
                    {
                        output << ',';
                    }

                    output << values[index];
                }
            }
        };

        writeList("missing", missing);
        output << ' ';
        writeList("extra", extra);
        output << ' ';
        writeList("misordered", misordered);
        return output.str();
    }
};

FlowSequenceReport CompareFamilies(
    std::span<const std::string> actual,
    std::span<const std::string> expected)
{
    FlowSequenceReport report;
    const std::size_t  shared = std::min(actual.size(), expected.size());
    for (std::size_t index = 0; index < shared; ++index)
    {
        if (actual[index] != expected[index])
        {
            report.misordered.push_back(
                std::to_string(index) + ":" + actual[index] + "!=" + expected[index]);
        }
    }

    for (std::size_t index = shared; index < expected.size(); ++index)
    {
        report.missing.push_back(expected[index]);
    }

    for (std::size_t index = shared; index < actual.size(); ++index)
    {
        report.extra.push_back(actual[index]);
    }

    return report;
}

std::vector<std::string> PacketFamilies(std::span<const bahamut::protocol::SubPacket> packets)
{
    std::vector<std::string> families;
    families.reserve(packets.size());
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        families.push_back(FamilyName(packet));
    }

    return families;
}

std::vector<std::string> WorldClientPacketFamilies(
    std::span<const bahamut::world::WorldClientPacketSend> sends)
{
    std::vector<std::string> families;
    families.reserve(sends.size());
    for (const bahamut::world::WorldClientPacketSend& send : sends)
    {
        families.push_back(FamilyName(send.packet));
    }

    return families;
}

bool WorldLoginMessagePacketMatches(
    const bahamut::world::WorldClientPacketSend& send,
    std::uint32_t                                sessionId,
    std::string_view                             message)
{
    const bahamut::protocol::SubPacket& packet = send.packet;
    return send.targetSessionId == sessionId && packet.header.sourceId == sessionId && HasOpcode(packet, bahamut::protocol::MapServerOpcode::SendMessage) && packet.payload.size() == bahamut::protocol::map::kSendMessagePayloadSize && PayloadRangeIsZero(packet, 0, bahamut::protocol::map::kSendMessageSenderSize) && ReadUInt32At(packet, bahamut::protocol::map::kSendMessageTypeOffset) == bahamut::protocol::map::kMessageTypeGeneralInfo && PayloadMatchesString(packet, bahamut::protocol::map::kSendMessageTextOffset, message) && PayloadRangeIsZero(packet, bahamut::protocol::map::kSendMessageTextOffset + message.size(), bahamut::protocol::map::kSendMessagePayloadSize);
}

std::vector<std::string> BackendPacketFamilies(
    std::span<const bahamut::world::BackendSend> sends)
{
    std::vector<std::string> families;
    families.reserve(sends.size());
    for (const bahamut::world::BackendSend& send : sends)
    {
        const bahamut::ipc::ClientPacketRelay* relay =
            std::get_if<bahamut::ipc::ClientPacketRelay>(&send.message);
        if (relay == nullptr)
        {
            families.push_back(std::string(bahamut::ipc::ToString(send.message)));
            continue;
        }

        bahamut::protocol::SubPacketStreamParseResult parsed =
            bahamut::protocol::ParseSubPacketStream(relay->stream);
        families.push_back(parsed.Succeeded() && !parsed.packets.empty() ? FamilyName(parsed.packets[0]) : "none");
    }

    return families;
}

std::optional<std::vector<std::uint8_t>> MakeSubPacketStream(
    std::span<const bahamut::protocol::SubPacket> packets)
{
    std::vector<std::uint8_t> bytes;
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        std::optional<std::vector<std::uint8_t>> serialized =
            bahamut::protocol::SerializeSubPacket(packet);
        if (!serialized.has_value())
        {
            return std::nullopt;
        }

        bytes.insert(bytes.end(), serialized->begin(), serialized->end());
    }

    return bytes;
}

std::optional<std::vector<std::uint8_t>> MakeBasePacketBytes(
    bahamut::protocol::ConnectionType             connectionType,
    std::span<const bahamut::protocol::SubPacket> packets)
{
    std::optional<bahamut::protocol::BasePacket> base =
        bahamut::protocol::MakeBasePacket(connectionType, true, packets, 11);
    if (!base.has_value())
    {
        return std::nullopt;
    }

    return bahamut::protocol::SerializeBasePacket(*base);
}

struct StarterCityCase
{
    std::string_view city;
    std::uint8_t     initialTown = 0;
    std::uint32_t    zoneId      = 0;
    std::string_view zoneName;
    std::size_t      actorSpawnActorCount      = 0;
    std::size_t      actorSpawnBurstActorCount = 0;
    std::size_t      actorSpawnPacketCount     = 0;
};

bahamut::protocol::lobby::CharaInfo MakeCharaInfo(std::uint8_t initialTown)
{
    bahamut::protocol::lobby::CharaInfo info;
    info.currentClass     = 2;
    info.initialTown      = initialTown;
    info.tribe            = 5;
    info.guardian         = 1;
    info.birthMonth       = 1;
    info.birthDay         = 1;
    info.appearance.size  = 2;
    info.appearance.voice = 1;
    return info;
}

const std::vector<StarterCityCase>& StarterCityCases()
{
    static const std::vector<StarterCityCase> cases = {
        { "Limsa",
          1,
          193,
          "ocn0Battle02",
          17,
          16,
          274 },
        { "Gridania",
          kGridaniaInitialTown,
          kGridaniaZoneId,
          "fst0Battle03",
          3,
          3,
          55 },
        { "Uldah",
          3,
          184,
          "wil0Battle01",
          26,
          12,
          200 }
    };

    return cases;
}

std::optional<std::size_t> ExpectedActorSpawnPacketCount(
    const std::vector<bahamut::map::ScriptActorSpawnDefinition>& actors,
    const bahamut::map::CharacterCore&                           character,
    std::uint32_t                                                zoneId)
{
    constexpr double kActorStreamRadiusYalms = 50.0;
    std::size_t      packetCount             = 0;
    const double     radiusSquared           = kActorStreamRadiusYalms * kActorStreamRadiusYalms;

    for (const bahamut::map::ScriptActorSpawnDefinition& actor : actors)
    {
        if (actor.zoneId != zoneId)
        {
            continue;
        }

        const std::string_view sessionPrivateAreaName = character.currentPrivateArea.has_value()
                                                            ? *character.currentPrivateArea
                                                            : std::string_view{};
        if (sessionPrivateAreaName.empty())
        {
            if (!actor.privateAreaName.empty())
            {
                continue;
            }
        }
        else if (actor.contentInstanceId != 0 &&
                 actor.contentInstanceId != character.currentContentInstanceId)
        {
            continue;
        }
        else if (actor.privateAreaName.empty() ||
                 actor.privateAreaName != sessionPrivateAreaName ||
                 actor.privateAreaLevel != character.currentPrivateAreaType)
        {
            continue;
        }

        if (!character.currentPrivateArea.has_value())
        {
            const double dx = actor.position.x - character.position.x;
            const double dz = actor.position.z - character.position.z;
            if ((dx * dx) + (dz * dz) > radiusSquared)
            {
                continue;
            }
        }

        const bahamut::map::ScriptActorSpawnPlan plan =
            bahamut::map::BuildScriptActorSpawnAndInitPlan(actor);
        if (!plan.Succeeded() ||
            std::any_of(plan.entries.begin(), plan.entries.end(), [](const auto& entry)
                        {
                            return !entry.packet.has_value();
                        }))
        {
            return std::nullopt;
        }
        packetCount += plan.entries.size();
    }

    return packetCount;
}

bahamut::world::RouteTable MakeRouteTable()
{
    std::vector<bahamut::ServerZoneRecord> records = {
        { 193, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } },
        { 166, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } },
        { 184, bahamut::ZoneEndpoint{ "127.0.0.2", 1989 } }
    };

    bahamut::world::RouteTableBuildResult result =
        bahamut::world::BuildRouteTable(records);
    return std::move(*result.table);
}

std::optional<bahamut::protocol::SubPacket> MakeSessionIdPacket()
{
    std::vector<std::uint8_t> payload(0x20, 0);
    std::string               digits = std::to_string(kSessionId);
    digits.insert(digits.begin(), 12 - digits.size(), '0');
    std::copy(digits.begin(), digits.end(), payload.begin() + 0x04);
    return bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId),
        0,
        payload);
}

std::optional<bahamut::protocol::SubPacket> MakeLoginPacket()
{
    bahamut::protocol::ByteWriter payload(8);
    if (!payload.WriteUInt32(0) || !payload.WriteUInt32(1))
    {
        return std::nullopt;
    }

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login),
            kSessionId,
            payload.Bytes());
    if (packet.has_value())
    {
        packet->header.targetId = kSessionId;
    }

    return packet;
}

std::optional<bahamut::protocol::SubPacket> MakeMapPingPacket(std::uint32_t pingTime)
{
    bahamut::protocol::ByteWriter payload(sizeof(std::uint32_t));
    if (!payload.WriteUInt32(pingTime))
    {
        return std::nullopt;
    }

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Ping),
            kSessionId,
            payload.Bytes());
    if (packet.has_value())
    {
        packet->header.targetId = kSessionId;
    }

    return packet;
}

std::optional<bahamut::protocol::SubPacket> MakeZoneInCompletePacket(
    std::uint32_t timestamp,
    std::uint32_t unknown)
{
    bahamut::protocol::ByteWriter payload(8);
    if (!payload.WriteUInt32(timestamp) || !payload.WriteUInt32(unknown))
    {
        return std::nullopt;
    }

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(
                bahamut::protocol::MapClientOpcode::ZoneInComplete),
            kSessionId,
            payload.Bytes());
    if (packet.has_value())
    {
        packet->header.targetId = kSessionId;
    }

    return packet;
}

std::optional<bahamut::protocol::SubPacket> MakeLockTargetPacket(
    std::uint32_t actorId,
    std::uint32_t otherValue)
{
    bahamut::protocol::ByteWriter payload(8);
    if (!payload.WriteUInt32(actorId) || !payload.WriteUInt32(otherValue))
    {
        return std::nullopt;
    }

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::LockTarget),
            kSessionId,
            payload.Bytes());
    if (packet.has_value())
    {
        packet->header.targetId = kSessionId;
    }

    return packet;
}

std::optional<bahamut::protocol::SubPacket> MakeDiagnosticEventStartPacket(
    std::uint32_t    diagnosticIndex,
    std::string_view tail)
{
    constexpr std::size_t kLiveDiagnosticPayloadSize = 0xC8;
    constexpr std::size_t kEventNameFieldSize        = 0x20;

    bahamut::protocol::ByteWriter payload(kLiveDiagnosticPayloadSize);
    std::vector<std::uint8_t>     tailBytes(tail.begin(), tail.end());
    if (!payload.WriteUInt32(diagnosticIndex) || !payload.WriteUInt32(3) || !payload.WriteUInt32(0x30400000) || !payload.WriteUInt32(0) || !payload.WriteUInt8(0x7F))
    {
        return std::nullopt;
    }

    for (std::size_t index = 0; index < kEventNameFieldSize; ++index)
    {
        if (!payload.WriteUInt8(0))
        {
            return std::nullopt;
        }
    }

    if (!payload.WriteBytes(tailBytes))
    {
        return std::nullopt;
    }

    while (payload.Size() < payload.Capacity())
    {
        if (!payload.WriteUInt8(0))
        {
            return std::nullopt;
        }
    }

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::EventStart),
            kSessionId,
            payload.Bytes());
    if (packet.has_value())
    {
        packet->header.targetId = kSessionId;
    }

    return packet;
}

std::optional<bahamut::protocol::SubPacket> MakeGroupWorkUpdatePacket(
    std::uint64_t    groupId,
    std::string_view workString)
{
    std::vector<std::uint8_t>     nameBytes(workString.begin(), workString.end());
    bahamut::protocol::ByteWriter payload(sizeof(std::uint64_t) + nameBytes.size() + 1);
    if (!payload.WriteUInt64(groupId) || !payload.WriteBytes(nameBytes) || !payload.WriteUInt8(0))
    {
        return std::nullopt;
    }

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::GroupWorkUpdate),
            kSessionId,
            payload.Bytes());
    if (packet.has_value())
    {
        packet->header.targetId = kSessionId;
    }

    return packet;
}

class FakeMapLuaRuntime final : public bahamut::map::IMapLuaRuntime
{
public:
    struct Call
    {
        bahamut::map::MapLuaHookKind hook        = bahamut::map::MapLuaHookKind::OnBeginLogin;
        std::uint32_t                sessionId   = 0;
        std::uint32_t                characterId = 0;
        std::uint32_t                zoneId      = 0;
    };

    bahamut::map::MapLuaRuntimeStatus CallPlayerHook(
        bahamut::map::MapLuaHookKind hook,
        bahamut::map::MapSession&    session,
        std::uint32_t                zoneId,
        std::string_view             zoneName) override
    {
        calls.push_back(Call{
            hook,
            session.sessionId,
            session.character.has_value() ? session.character->id : 0,
            zoneId });

        bahamut::map::MapLuaRuntimeStatus status;
        status.hook        = hook;
        status.sessionId   = session.sessionId;
        status.characterId = session.character.has_value() ? session.character->id : 0;
        status.zoneId      = zoneId;
        status.zoneName    = std::string(zoneName);
        status.executed    = true;

        if (hook == bahamut::map::MapLuaHookKind::OnBeginLogin || hook == bahamut::map::MapLuaHookKind::OnLogin)
        {
            bahamut::map::MapLuaRuntimeAction action;
            action.kind          = bahamut::map::MapLuaRuntimeActionKind::SendMessage;
            action.actorId       = session.sessionId;
            action.messageType   = bahamut::protocol::map::kMessageTypeGeneralInfo;
            action.messageSender = hook == bahamut::map::MapLuaHookKind::OnBeginLogin
                                       ? "begin"
                                       : "login";
            action.message       = hook == bahamut::map::MapLuaHookKind::OnBeginLogin
                                       ? "onBeginLogin"
                                       : "onLogin";
            status.runtimeActions.push_back(std::move(action));
        }

        return status;
    }

    std::vector<Call> calls;
};

std::vector<bahamut::protocol::SubPacket> OrderedMapClientSends(
    const bahamut::map::MapRuntimeResult& result)
{
    std::vector<bahamut::protocol::SubPacket> ordered;
    ordered.reserve(result.clientSends.size() + result.zoneInClientSends.size());

    std::size_t clientIndex = 0;
    std::size_t zoneIndex   = 0;
    for (const bahamut::map::ZoneInClientSendSegment& segment : result.zoneInClientSendSegments)
    {
        const std::size_t insertIndex =
            std::min(segment.clientSendInsertIndex, result.clientSends.size());
        ordered.insert(
            ordered.end(),
            result.clientSends.begin() + clientIndex,
            result.clientSends.begin() + insertIndex);
        clientIndex = insertIndex;

        const std::size_t zoneEnd = std::min(
            segment.zoneInClientSendOffset + segment.zoneInClientSendCount,
            result.zoneInClientSends.size());
        ordered.insert(
            ordered.end(),
            result.zoneInClientSends.begin() + zoneIndex,
            result.zoneInClientSends.begin() + zoneEnd);
        zoneIndex = zoneEnd;
    }

    ordered.insert(
        ordered.end(),
        result.clientSends.begin() + clientIndex,
        result.clientSends.end());
    ordered.insert(
        ordered.end(),
        result.zoneInClientSends.begin() + zoneIndex,
        result.zoneInClientSends.end());
    return ordered;
}

void AppendMapRuntimeResult(
    bahamut::map::MapRuntimeResult& result,
    bahamut::map::MapRuntimeResult  next)
{
    result.events.insert(
        result.events.end(),
        std::make_move_iterator(next.events.begin()),
        std::make_move_iterator(next.events.end()));
    result.backendSends.insert(
        result.backendSends.end(),
        std::make_move_iterator(next.backendSends.begin()),
        std::make_move_iterator(next.backendSends.end()));

    const std::size_t clientSendOffset       = result.clientSends.size();
    const std::size_t zoneInClientSendOffset = result.zoneInClientSends.size();

    result.clientSends.insert(
        result.clientSends.end(),
        std::make_move_iterator(next.clientSends.begin()),
        std::make_move_iterator(next.clientSends.end()));
    result.eventStates.insert(
        result.eventStates.end(),
        std::make_move_iterator(next.eventStates.begin()),
        std::make_move_iterator(next.eventStates.end()));
    for (bahamut::map::ZoneInClientSendSegment segment : next.zoneInClientSendSegments)
    {
        segment.clientSendInsertIndex += clientSendOffset;
        segment.zoneInClientSendOffset += zoneInClientSendOffset;
        result.zoneInClientSendSegments.push_back(segment);
    }
    result.zoneInClientSends.insert(
        result.zoneInClientSends.end(),
        std::make_move_iterator(next.zoneInClientSends.begin()),
        std::make_move_iterator(next.zoneInClientSends.end()));
    result.zoneInPlans.insert(
        result.zoneInPlans.end(),
        std::make_move_iterator(next.zoneInPlans.begin()),
        std::make_move_iterator(next.zoneInPlans.end()));
    result.zoneInDispatchIntents.insert(
        result.zoneInDispatchIntents.end(),
        std::make_move_iterator(next.zoneInDispatchIntents.begin()),
        std::make_move_iterator(next.zoneInDispatchIntents.end()));
    result.zoneInRuntimeActions.insert(
        result.zoneInRuntimeActions.end(),
        std::make_move_iterator(next.zoneInRuntimeActions.begin()),
        std::make_move_iterator(next.zoneInRuntimeActions.end()));
    result.deferredZoneInDispatchIntents.insert(
        result.deferredZoneInDispatchIntents.end(),
        std::make_move_iterator(next.deferredZoneInDispatchIntents.begin()),
        std::make_move_iterator(next.deferredZoneInDispatchIntents.end()));

    if (next.error != bahamut::map::MapRuntimeError::None)
    {
        result.error                      = next.error;
        result.packetError                = next.packetError;
        result.parseError                 = next.parseError;
        result.zoneInError                = next.zoneInError;
        result.playerRegistryError        = next.playerRegistryError;
        result.zoneInDispatchError        = next.zoneInDispatchError;
        result.zoneInApplyError           = next.zoneInApplyError;
        result.characterRepositoryError   = next.characterRepositoryError;
        result.achievementRepositoryError = next.achievementRepositoryError;
        result.luaRuntimeStatus           = std::move(next.luaRuntimeStatus);
    }

    result.bytesRead += next.bytesRead;
}

bahamut::map::MapRuntimeResult DispatchWorldBackendSendToMap(
    bahamut::map::MapRuntime&       mapRuntime,
    const bahamut::ipc::AnyMessage& message)
{
    if (std::holds_alternative<bahamut::ipc::SessionBegin>(message))
    {
        return mapRuntime.ProcessSessionBegin(std::get<bahamut::ipc::SessionBegin>(message));
    }
    if (std::holds_alternative<bahamut::ipc::SessionEnd>(message))
    {
        return mapRuntime.ProcessSessionEnd(std::get<bahamut::ipc::SessionEnd>(message));
    }
    if (std::holds_alternative<bahamut::ipc::PartySync>(message))
    {
        return mapRuntime.Social().ProcessPartySync(std::get<bahamut::ipc::PartySync>(message));
    }
    if (std::holds_alternative<bahamut::ipc::MapDrainPendingSends>(message))
    {
        return mapRuntime.ProcessDrainPendingSends(std::get<bahamut::ipc::MapDrainPendingSends>(message).sessionId);
    }
    if (std::holds_alternative<bahamut::ipc::ClientPacketRelay>(message))
    {
        return mapRuntime.ProcessClientPacketStream(std::get<bahamut::ipc::ClientPacketRelay>(message).stream);
    }

    return bahamut::map::MapRuntimeResult{};
}

TEST_CASE("Starter city flow runner reports missing extra and misordered families", "[core][integration][starter-city-flow]")
{
    bahamut::settings::Init(".");
    const std::vector<std::string> actual               = { "A", "C", "D" };
    const std::vector<std::string> expected             = { "A", "B", "C", "E" };
    FlowSequenceReport             report               = CompareFamilies(actual, expected);
    const std::vector<std::string> actualWithExtra      = { "A", "B", "C", "D" };
    const std::vector<std::string> expectedWithoutExtra = { "A", "B", "C" };
    FlowSequenceReport             extraReport          = CompareFamilies(actualWithExtra, expectedWithoutExtra);

    BAHAMUT_REQUIRE(!report.Succeeded(), "headless flow runner should report mismatches");
    BAHAMUT_REQUIRE(report.misordered.size() == 2, "headless flow runner should report misordered families");
    BAHAMUT_REQUIRE((report.missing.size() == 1 && report.missing[0] == "E"), "headless flow runner should report missing families");
    BAHAMUT_REQUIRE(report.extra.empty(), "headless flow runner should not invent extra families when expected is longer");
    BAHAMUT_REQUIRE((!extraReport.Succeeded() && extraReport.extra.size() == 1 && extraReport.extra[0] == "D"), "headless flow runner should report extra families");
    BAHAMUT_REQUIRE(report.Text().find("misordered=") != std::string::npos, "headless flow runner should produce a diagnostic report");
}

void TestWorldLoginPayloadAudit(
    const bahamut::world::WorldPacketProcessorResult& loginResult)
{
    const std::vector<std::string> worldExpected = {
        Hex(static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SendMessage)),
        Hex(static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::Unknown0x18A))
    };
    const std::vector<std::string> worldActual =
        WorldClientPacketFamilies(loginResult.clientPacketSends);
    FlowSequenceReport worldReport = CompareFamilies(worldActual, worldExpected);

    BAHAMUT_REQUIRE(worldReport.Succeeded(), worldReport.Text());
    BAHAMUT_REQUIRE(loginResult.clientPacketSends.size() == worldExpected.size(), "starter-city world login should emit the audited client packet count");

    const bahamut::protocol::SubPacket& activeLinkshell =
        loginResult.clientPacketSends[1].packet;

    BAHAMUT_REQUIRE(CountWorldClientOpcode(loginResult.clientPacketSends, bahamut::protocol::MapServerOpcode::SendMessage) == 1, "starter-city world login should send the configured login message");
    BAHAMUT_REQUIRE(WorldLoginMessagePacketMatches(loginResult.clientPacketSends[0], kSessionId, "Welcome to Bahamut!"), "starter-city world login message should contain the server greeting");
    BAHAMUT_REQUIRE(CountWorldClientOpcode(loginResult.clientPacketSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 0, "starter-city world singleton login should not send a party GroupHeader");
    BAHAMUT_REQUIRE((HasOpcode(activeLinkshell, bahamut::protocol::MapServerOpcode::Unknown0x18A) && ReadUInt64At(activeLinkshell, 0x00).has_value() && *ReadUInt64At(activeLinkshell, 0x00) == 0), "starter-city world login should end with inactive linkshell projection");
}

void TestStarterCitySelfSpawnPayloadAudit(
    const bahamut::map::CharacterCore&               character,
    const std::vector<bahamut::protocol::SubPacket>& orderedMapSends,
    std::size_t                                      firstPostSetMapIndex)
{
    const std::array<bahamut::protocol::MapServerOpcode, 23> expectedSelfSpawn = {
        bahamut::protocol::MapServerOpcode::AddActor,
        bahamut::protocol::MapServerOpcode::Unknown0x132,
        bahamut::protocol::MapServerOpcode::Unknown0x132,
        bahamut::protocol::MapServerOpcode::Unknown0x132,
        bahamut::protocol::MapServerOpcode::Unknown0x132,
        bahamut::protocol::MapServerOpcode::Unknown0x132,
        bahamut::protocol::MapServerOpcode::Unknown0x132,
        bahamut::protocol::MapServerOpcode::Unknown0x132,
        bahamut::protocol::MapServerOpcode::Unknown0x132,
        bahamut::protocol::MapServerOpcode::SetActorSpeed,
        bahamut::protocol::MapServerOpcode::SetActorPosition,
        bahamut::protocol::MapServerOpcode::SetActorAppearance,
        bahamut::protocol::MapServerOpcode::SetDisplayName,
        bahamut::protocol::MapServerOpcode::Unknown0xF,
        bahamut::protocol::MapServerOpcode::SetActorState,
        bahamut::protocol::MapServerOpcode::SetActorSubStat,
        bahamut::protocol::MapServerOpcode::SetActorStatusAll,
        bahamut::protocol::MapServerOpcode::SetActorIcon,
        bahamut::protocol::MapServerOpcode::ChangeShadowActorFlag,
        bahamut::protocol::MapServerOpcode::SetSpecialEventWork,
        bahamut::protocol::MapServerOpcode::SetAchievementPoints,
        bahamut::protocol::MapServerOpcode::SetCompletedAchievements,
        bahamut::protocol::MapServerOpcode::ActorInstantiate
    };

    BAHAMUT_REQUIRE(orderedMapSends.size() >= firstPostSetMapIndex + expectedSelfSpawn.size(), "starter-city self spawn should have the full post-SetMap packet run");

    for (std::size_t offset = 0; offset < expectedSelfSpawn.size(); ++offset)
    {
        BAHAMUT_REQUIRE(HasOpcode(orderedMapSends[firstPostSetMapIndex + offset], expectedSelfSpawn[offset]), "starter-city self spawn packet family should match order");
    }

    const bahamut::protocol::SubPacket& addActor =
        orderedMapSends[firstPostSetMapIndex];
    const bahamut::protocol::SubPacket& commandForced =
        orderedMapSends[firstPostSetMapIndex + 1];
    const bahamut::protocol::SubPacket& macroRequest =
        orderedMapSends[firstPostSetMapIndex + 8];
    const bahamut::protocol::SubPacket& speed =
        orderedMapSends[firstPostSetMapIndex + 9];
    const bahamut::protocol::SubPacket& position =
        orderedMapSends[firstPostSetMapIndex + 10];
    const bahamut::protocol::SubPacket& appearance =
        orderedMapSends[firstPostSetMapIndex + 11];
    const bahamut::protocol::SubPacket& name =
        orderedMapSends[firstPostSetMapIndex + 12];
    const bahamut::protocol::SubPacket& unknown0xF =
        orderedMapSends[firstPostSetMapIndex + 13];
    const bahamut::protocol::SubPacket& state =
        orderedMapSends[firstPostSetMapIndex + 14];
    const bahamut::protocol::SubPacket& subStat =
        orderedMapSends[firstPostSetMapIndex + 15];
    const bahamut::protocol::SubPacket& statusAll =
        orderedMapSends[firstPostSetMapIndex + 16];
    const bahamut::protocol::SubPacket& icon =
        orderedMapSends[firstPostSetMapIndex + 17];
    const bahamut::protocol::SubPacket& zoning =
        orderedMapSends[firstPostSetMapIndex + 18];
    const bahamut::protocol::SubPacket& specialEvent =
        orderedMapSends[firstPostSetMapIndex + 19];
    const bahamut::protocol::SubPacket& achievementPoints =
        orderedMapSends[firstPostSetMapIndex + 20];
    const bahamut::protocol::SubPacket& completedAchievements =
        orderedMapSends[firstPostSetMapIndex + 21];
    const bahamut::protocol::SubPacket& instantiate =
        orderedMapSends[firstPostSetMapIndex + 22];

    BAHAMUT_REQUIRE((addActor.header.sourceId == character.id && addActor.header.targetId == character.id && addActor.payload.size() == 8 && ReadUInt8At(addActor, 0x00).has_value() && *ReadUInt8At(addActor, 0x00) == bahamut::protocol::map::kAddActorSpawnValue && PayloadRangeIsZero(addActor, 0x01, addActor.payload.size())), "starter-city self spawn AddActor should use the spawn payload");
    BAHAMUT_REQUIRE((commandForced.payload.size() == 0x28 && ReadUInt16At(commandForced, 0x00).has_value() && *ReadUInt16At(commandForced, 0x00) == 0x000B && PayloadMatchesString(commandForced, 0x02, "commandForced")), "starter-city self spawn should start the command palette with commandForced");
    BAHAMUT_REQUIRE((macroRequest.payload.size() == 0x28 && ReadUInt16At(macroRequest, 0x00).has_value() && *ReadUInt16At(macroRequest, 0x00) == 0x0100 && PayloadMatchesString(macroRequest, 0x02, "macroRequest")), "starter-city self spawn should end the command palette with macroRequest");
    BAHAMUT_REQUIRE((speed.header.sourceId == character.id && speed.payload.size() == 0x88 && FloatMatches(ReadFloat32At(speed, 0x00), bahamut::protocol::map::kSetActorSpeedDefaultStop) && ReadUInt32At(speed, 0x04) == 0 && FloatMatches(ReadFloat32At(speed, 0x08), bahamut::protocol::map::kSetActorSpeedDefaultWalk) && ReadUInt32At(speed, 0x0C) == 1 && FloatMatches(ReadFloat32At(speed, 0x10), bahamut::protocol::map::kSetActorSpeedDefaultRun) && ReadUInt32At(speed, 0x14) == 2 && FloatMatches(ReadFloat32At(speed, 0x18), bahamut::protocol::map::kSetActorSpeedDefaultActive) && ReadUInt32At(speed, 0x1C) == 3 && PayloadRangeIsZero(speed, 0x20, 0x80) && ReadUInt32At(speed, 0x80) == 4 && PayloadRangeIsZero(speed, 0x84, speed.payload.size())), "starter-city self spawn SetActorSpeed should use default speed table");
    BAHAMUT_REQUIRE((position.header.sourceId == character.id && position.payload.size() == 0x28 && ReadUInt32At(position, 0x00) == 0 && ReadUInt32At(position, 0x04) == 0xFFFFFFFF && FloatMatches(ReadFloat32At(position, 0x08), character.position.x) && FloatMatches(ReadFloat32At(position, 0x0C), character.position.y) && FloatMatches(ReadFloat32At(position, 0x10), character.position.z) && FloatMatches(ReadFloat32At(position, 0x14), character.position.rotation) && PayloadRangeIsZero(position, 0x18, 0x24) && ReadUInt16At(position, 0x24).has_value() && *ReadUInt16At(position, 0x24) == bahamut::protocol::map::kSetActorPositionSpawnTypePlayerWake && ReadUInt16At(position, 0x26) == 1), "starter-city self spawn SetActorPosition should write the starter position");
    BAHAMUT_REQUIRE((appearance.header.sourceId == character.id && appearance.payload.size() == 0x108 && ReadUInt32At(appearance, 0x00).has_value() && *ReadUInt32At(appearance, 0x00) == character.appearance.modelId && ReadUInt32At(appearance, 0x04) == 0 && ReadUInt32At(appearance, 0x08).has_value() && *ReadUInt32At(appearance, 0x08) == character.appearance.appearanceIds[0] && ReadUInt32At(appearance, 0xDC) == 27 && ReadUInt32At(appearance, 0xE0).has_value() && *ReadUInt32At(appearance, 0xE0) == character.appearance.appearanceIds[27] && PayloadRangeIsZero(appearance, 0xE4, 0x100) && ReadUInt32At(appearance, 0x100).has_value() && *ReadUInt32At(appearance, 0x100) == bahamut::protocol::map::kSetActorAppearanceIdCount), "starter-city self spawn SetActorAppearance should project model and appearance ids");
    BAHAMUT_REQUIRE((name.header.sourceId == character.id && name.payload.size() == 0x28 && ReadUInt32At(name, 0x00).has_value() && *ReadUInt32At(name, 0x00) == bahamut::protocol::map::kSetDisplayNameCustomNameId && PayloadMatchesString(name, 0x04, character.name)), "starter-city self spawn SetDisplayName should write the custom player name");
    BAHAMUT_REQUIRE((unknown0xF.header.sourceId == character.id && unknown0xF.payload.size() == 0x18 && PayloadRangeIsZero(unknown0xF, 0x00, unknown0xF.payload.size())), "starter-city self spawn Unknown0xF should keep the zero payload");
    BAHAMUT_REQUIRE((state.header.sourceId == character.id && state.payload.size() == 0x08 && ReadUInt64At(state, 0x00).has_value() && *ReadUInt64At(state, 0x00) == character.actorState), "starter-city self spawn SetActorState should write the character actor state");
    BAHAMUT_REQUIRE((subStat.header.sourceId == character.id && subStat.payload.size() == 0x08 && PayloadRangeIsZero(subStat, 0x00, subStat.payload.size())), "starter-city self spawn SetActorSubStat should keep the empty substat");
    BAHAMUT_REQUIRE((statusAll.header.sourceId == character.id && statusAll.payload.size() == 0x28 && PayloadRangeIsZero(statusAll, 0x00, statusAll.payload.size())), "starter-city self spawn SetActorStatusAll should keep empty statuses");
    BAHAMUT_REQUIRE((icon.header.sourceId == character.id && icon.payload.size() == 0x08 && ReadUInt32At(icon, 0x00) == 0 && PayloadRangeIsZero(icon, 0x04, icon.payload.size())), "starter-city self spawn ChangeActorExtraStat should keep the zero icon");
    BAHAMUT_REQUIRE((zoning.header.sourceId == character.id && zoning.payload.size() == 0x08 && ReadUInt8At(zoning, 0x00) == 0 && PayloadRangeIsZero(zoning, 0x01, zoning.payload.size())), "starter-city self spawn SetActorIsZoning should be false");
    BAHAMUT_REQUIRE((specialEvent.header.sourceId == character.id && specialEvent.payload.size() == 0x18 && ReadUInt16At(specialEvent, 0x00) == 0 && ReadUInt16At(specialEvent, 0x02).has_value() && *ReadUInt16At(specialEvent, 0x02) == bahamut::protocol::map::kSetSpecialEventWorkBombFestival && PayloadRangeIsZero(specialEvent, 0x04, specialEvent.payload.size())), "starter-city self spawn SetSpecialEventWork should preserve bomb festival work");
    BAHAMUT_REQUIRE((achievementPoints.header.sourceId == character.id && achievementPoints.payload.size() == 0x08 && ReadUInt64At(achievementPoints, 0x00).has_value() && *ReadUInt64At(achievementPoints, 0x00) == character.achievementPoints), "starter-city self spawn SetAchievementPoints should write the character total");
    BAHAMUT_REQUIRE((completedAchievements.header.sourceId == character.id && completedAchievements.payload.size() == bahamut::protocol::map::kSetCompletedAchievementsPayloadSize && PayloadRangeIsZero(completedAchievements, 0x00, completedAchievements.payload.size())), "starter-city self spawn SetCompletedAchievements should stay empty");
    BAHAMUT_REQUIRE((instantiate.header.sourceId == character.id && instantiate.payload.size() == 0x108 && ReadUInt16At(instantiate, 0x00) == 0 && ReadUInt16At(instantiate, 0x02) == 0x3040 && PayloadMatchesString(instantiate, 0x04, "_pc00000256") && PayloadMatchesString(instantiate, 0x24, "Player") && ReadUInt8At(instantiate, 0x44).has_value() && *ReadUInt8At(instantiate, 0x44) == 0x02 && PayloadMatchesString(instantiate, 0x45, "/Chara/Player/Player_work")), "starter-city self spawn ActorInstantiate should bind the player script");
}

void TestStarterCityInventoryPayloadAudit(
    const std::vector<bahamut::protocol::SubPacket>& orderedMapSends,
    std::size_t                                      inventoryBeginIndex)
{
    const std::array<std::uint16_t, 7> expectedPackageOrder = {
        bahamut::map::kCharacterItemPackageNormal,
        bahamut::map::kCharacterItemPackageCurrencyCrystals,
        bahamut::map::kCharacterItemPackageKeyItems,
        bahamut::map::kCharacterItemPackageBazaar,
        bahamut::map::kCharacterItemPackageMeldRequest,
        bahamut::map::kCharacterItemPackageLoot,
        bahamut::map::kCharacterItemPackageEquipment
    };

    BAHAMUT_REQUIRE(orderedMapSends.size() > inventoryBeginIndex, "starter-city inventory audit should have an inventory begin packet");

    const bahamut::protocol::SubPacket& inventoryBegin =
        orderedMapSends[inventoryBeginIndex];
    std::optional<std::size_t> inventoryEndIndex = FindOpcodeIndex(
        orderedMapSends,
        bahamut::protocol::MapServerOpcode::InventoryEndChange,
        inventoryBeginIndex + 1);
    BAHAMUT_REQUIRE(inventoryEndIndex.has_value(), "starter-city inventory audit should have an inventory end packet");

    std::vector<std::size_t> packageBeginIndices;
    std::size_t              packageEndCount = 0;
    for (std::size_t index = inventoryBeginIndex + 1; index < *inventoryEndIndex; ++index)
    {
        if (HasOpcode(orderedMapSends[index], bahamut::protocol::MapServerOpcode::InventorySetBegin))
        {
            packageBeginIndices.push_back(index);
        }
        else if (HasOpcode(orderedMapSends[index], bahamut::protocol::MapServerOpcode::InventorySetEnd))
        {
            ++packageEndCount;
        }
    }

    BAHAMUT_REQUIRE((HasOpcode(inventoryBegin, bahamut::protocol::MapServerOpcode::InventoryBeginChange) && inventoryBegin.header.sourceId == kSessionId && inventoryBegin.payload.size() == 0x08 && ReadUInt8At(inventoryBegin, 0x00).has_value() && *ReadUInt8At(inventoryBegin, 0x00) == 2 && PayloadRangeIsZero(inventoryBegin, 0x01, inventoryBegin.payload.size())), "starter-city inventory begin should request clear item package mode");
    BAHAMUT_REQUIRE(packageBeginIndices.size() == expectedPackageOrder.size(), "starter-city inventory should emit loaded packages plus equipment");
    BAHAMUT_REQUIRE(packageEndCount == expectedPackageOrder.size(), "starter-city inventory should close each package envelope");

    for (std::size_t index = 0;
         index < packageBeginIndices.size() && index < expectedPackageOrder.size();
         ++index)
    {
        const bahamut::protocol::SubPacket& packet =
            orderedMapSends[packageBeginIndices[index]];
        const std::uint16_t                packageId = expectedPackageOrder[index];
        const std::optional<std::uint16_t> capacity =
            bahamut::map::GetCharacterItemPackageCapacity(packageId);
        BAHAMUT_REQUIRE(capacity.has_value(), "starter-city inventory expected package should have a capacity");
        BAHAMUT_REQUIRE((ReadUInt32At(packet, 0x00) == kSessionId && ReadUInt16At(packet, 0x04) == capacity && ReadUInt16At(packet, 0x06).has_value() && *ReadUInt16At(packet, 0x06) == packageId), "starter-city InventorySetBegin should preserve package order, capacity, and id");
    }

    const bahamut::protocol::SubPacket& inventoryEnd =
        orderedMapSends[*inventoryEndIndex];
    BAHAMUT_REQUIRE((inventoryEnd.header.sourceId == kSessionId && inventoryEnd.payload.size() == 0x08 && PayloadRangeIsZero(inventoryEnd, 0x00, inventoryEnd.payload.size())), "starter-city inventory end should use the empty envelope close payload");
}

void TestStarterCityPlayerInitPayloadAudit(
    const bahamut::map::CharacterCore&               character,
    const std::vector<bahamut::protocol::SubPacket>& orderedMapSends,
    std::size_t                                      inventoryBeginIndex)
{
    std::optional<std::size_t> inventoryEndIndex = FindOpcodeIndex(
        orderedMapSends,
        bahamut::protocol::MapServerOpcode::InventoryEndChange,
        inventoryBeginIndex + 1);
    BAHAMUT_REQUIRE(inventoryEndIndex.has_value(), "starter-city player init audit should have an inventory end boundary");

    const std::size_t initStartIndex = *inventoryEndIndex + 1;
    std::size_t       initCount      = 0;
    while (initStartIndex + initCount < orderedMapSends.size() && HasOpcode(
                                                                      orderedMapSends[initStartIndex + initCount],
                                                                      bahamut::protocol::MapServerOpcode::SetActorProperty))
    {
        ++initCount;
    }

    BAHAMUT_REQUIRE(initCount >= 2, "starter-city player init should include source-backed property packets");

    const bahamut::protocol::SubPacket& firstCore = orderedMapSends[initStartIndex];
    const bahamut::protocol::SubPacket& identity =
        orderedMapSends[initStartIndex + initCount - 1];
    const std::span<const bahamut::protocol::SubPacket> initPackets =
        std::span<const bahamut::protocol::SubPacket>(orderedMapSends)
            .subspan(initStartIndex, initCount);

    std::optional<PropertyView> hp =
        std::nullopt;
    const bahamut::protocol::SubPacket* hpPacket =
        FindSetActorPropertyPacket(initPackets, "charaWork.parameterSave.hp[0]", hp);
    std::optional<PropertyView> hpMax =
        std::nullopt;
    const bahamut::protocol::SubPacket* hpMaxPacket =
        FindSetActorPropertyPacket(initPackets, "charaWork.parameterSave.hpMax[0]", hpMax);
    std::optional<PropertyView> mainSkill =
        std::nullopt;
    const bahamut::protocol::SubPacket* mainSkillPacket =
        FindSetActorPropertyPacket(initPackets, "charaWork.parameterSave.state_mainSkill[0]", mainSkill);
    std::optional<PropertyView> mainSkillLevel =
        std::nullopt;
    const bahamut::protocol::SubPacket* mainSkillLevelPacket =
        FindSetActorPropertyPacket(initPackets, "charaWork.parameterSave.state_mainSkillLevel", mainSkillLevel);
    std::optional<PropertyView> generalParameter3 =
        std::nullopt;
    const bahamut::protocol::SubPacket* generalParameter3Packet =
        FindSetActorPropertyPacket(
            initPackets,
            "charaWork.battleTemp.generalParameter[3]",
            generalParameter3);
    std::optional<PropertyView> cast0 =
        std::nullopt;
    const bahamut::protocol::SubPacket* cast0Packet =
        FindSetActorPropertyPacket(initPackets, "charaWork.battleTemp.castGauge_speed[0]", cast0);
    std::optional<PropertyView> cast1 =
        std::nullopt;
    const bahamut::protocol::SubPacket* cast1Packet =
        FindSetActorPropertyPacket(initPackets, "charaWork.battleTemp.castGauge_speed[1]", cast1);
    std::optional<PropertyView> tribe =
        std::nullopt;
    const bahamut::protocol::SubPacket* tribePacket =
        FindSetActorPropertyPacket(initPackets, "playerWork.tribe", tribe);
    std::optional<PropertyView> initialTown =
        std::nullopt;
    const bahamut::protocol::SubPacket* initialTownPacket =
        FindSetActorPropertyPacket(initPackets, "playerWork.initialTown", initialTown);

    BAHAMUT_REQUIRE((firstCore.header.sourceId == character.id && firstCore.payload.size() == bahamut::protocol::map::kSetActorPropertyPayloadSize), "starter-city player init first core packet should use property payload shape");
    BAHAMUT_REQUIRE((identity.header.sourceId == character.id && identity.payload.size() == bahamut::protocol::map::kSetActorPropertyPayloadSize), "starter-city player init identity packet should use property payload shape");
    BAHAMUT_REQUIRE((hpPacket != nullptr && hp.has_value() && hp->size == sizeof(std::uint16_t) && ReadUInt16At(*hpPacket, hp->valueOffset).has_value() && *ReadUInt16At(*hpPacket, hp->valueOffset) == character.parameters.hp), "starter-city player init should write character HP");
    BAHAMUT_REQUIRE((hpMaxPacket != nullptr && hpMax.has_value() && hpMax->size == sizeof(std::uint16_t) && ReadUInt16At(*hpMaxPacket, hpMax->valueOffset).has_value() && *ReadUInt16At(*hpMaxPacket, hpMax->valueOffset) == character.parameters.hpMax), "starter-city player init should write character HP max");
    BAHAMUT_REQUIRE((mainSkillPacket != nullptr && mainSkill.has_value() && mainSkill->size == sizeof(std::uint8_t) && ReadUInt8At(*mainSkillPacket, mainSkill->valueOffset).has_value() && *ReadUInt8At(*mainSkillPacket, mainSkill->valueOffset) == bahamut::ClassIdValue<std::uint8_t>(character.parameters.mainSkill)), "starter-city player init should write main skill");
    BAHAMUT_REQUIRE((mainSkillLevelPacket != nullptr && mainSkillLevel.has_value() && mainSkillLevel->size == sizeof(std::uint16_t) && ReadUInt16At(*mainSkillLevelPacket, mainSkillLevel->valueOffset).has_value() && *ReadUInt16At(*mainSkillLevelPacket, mainSkillLevel->valueOffset) == character.parameters.mainSkillLevel), "starter-city player init should write main skill level");
    BAHAMUT_REQUIRE((generalParameter3Packet != nullptr && generalParameter3.has_value() && generalParameter3->size == sizeof(std::uint16_t) && ReadUInt16At(*generalParameter3Packet, generalParameter3->valueOffset) == character.parameters.strength), "starter-city player init should write the derived strength parameter");
    BAHAMUT_REQUIRE((cast0Packet != nullptr && cast0.has_value() && cast0->size == sizeof(float) && FloatMatches(ReadFloat32At(*cast0Packet, cast0->valueOffset), 1.0F)), "starter-city player init should write cast gauge speed zero");
    BAHAMUT_REQUIRE((cast1Packet != nullptr && cast1.has_value() && cast1->size == sizeof(float) && FloatMatches(ReadFloat32At(*cast1Packet, cast1->valueOffset), 0.25F)), "starter-city player init should write cast gauge speed one");
    BAHAMUT_REQUIRE((tribePacket != nullptr && tribe.has_value() && tribe->size == sizeof(std::uint8_t) && ReadUInt8At(*tribePacket, tribe->valueOffset).has_value() && *ReadUInt8At(*tribePacket, tribe->valueOffset) == character.tribe), "starter-city player init identity should write tribe");
    BAHAMUT_REQUIRE((initialTownPacket != nullptr && initialTown.has_value() && initialTown->size == sizeof(std::uint8_t) && ReadUInt8At(*initialTownPacket, initialTown->valueOffset).has_value() && *ReadUInt8At(*initialTownPacket, initialTown->valueOffset) == character.initialTown), "starter-city player init identity should write initial town");
}

void TestMapCurrentPartyPayloadAudit(
    const StarterCityCase&                                     testCase,
    [[maybe_unused]] const bahamut::world::WorldPartySnapshot& party,
    const std::vector<bahamut::protocol::SubPacket>&           orderedMapSends,
    std::size_t                                                firstPostSetMapIndex)
{
    std::optional<std::size_t> groupHeaderIndex = FindOpcodeIndex(
        orderedMapSends,
        bahamut::protocol::MapServerOpcode::GroupHeader,
        firstPostSetMapIndex);
    BAHAMUT_REQUIRE(groupHeaderIndex.has_value(), "starter-city map should echo current party from world PartySync during LoginReady");
    BAHAMUT_REQUIRE(orderedMapSends.size() >= *groupHeaderIndex + 6, "starter-city map current party should include the full group, marker, and layout packet run");

    const bahamut::protocol::SubPacket& partyHeader =
        orderedMapSends[*groupHeaderIndex];
    const bahamut::protocol::SubPacket& partyBegin =
        orderedMapSends[*groupHeaderIndex + 1];
    const bahamut::protocol::SubPacket& partyMembers =
        orderedMapSends[*groupHeaderIndex + 2];
    const bahamut::protocol::SubPacket& partyEnd =
        orderedMapSends[*groupHeaderIndex + 3];
    const bahamut::protocol::SubPacket& partyMarker =
        orderedMapSends[*groupHeaderIndex + 4];
    const bahamut::protocol::SubPacket& partyLayout =
        orderedMapSends[*groupHeaderIndex + 5];
    std::optional<std::uint64_t> sequenceId = ReadUInt64At(partyHeader, 0x08);

    const std::uint64_t expectedWireGroupId =
        bahamut::protocol::game::support::kPlayerWorkGroupFlag | static_cast<std::uint64_t>(kSessionId);

    BAHAMUT_REQUIRE(CountOpcode(orderedMapSends, bahamut::protocol::MapServerOpcode::GroupHeader) == 1, "starter-city map LoginReady should only emit the current party group header");
    BAHAMUT_REQUIRE(CountOpcode(orderedMapSends, bahamut::protocol::MapServerOpcode::ContentMembersX08) == 0, "starter-city map current party echo should not masquerade as a content group");
    BAHAMUT_REQUIRE((HasOpcode(partyHeader, bahamut::protocol::MapServerOpcode::GroupHeader) && HasOpcode(partyBegin, bahamut::protocol::MapServerOpcode::GroupMembersBegin) && HasOpcode(partyMembers, bahamut::protocol::MapServerOpcode::GroupMembersX08) && HasOpcode(partyEnd, bahamut::protocol::MapServerOpcode::GroupMembersEnd) && HasOpcode(partyMarker, bahamut::protocol::MapServerOpcode::PartyMapMarkerUpdate) && HasOpcode(partyLayout, bahamut::protocol::MapServerOpcode::SetGroupLayoutId)), "starter-city map current party should preserve group, marker, and layout packet order");
    BAHAMUT_REQUIRE((sequenceId.has_value() && *sequenceId != 0), "starter-city map current party should use a nonzero sequence id");
    BAHAMUT_REQUIRE((ReadUInt64At(partyMembers, 0x08) == sequenceId && ReadUInt64At(partyEnd, 0x08) == sequenceId), "starter-city map current party packets should share one sequence id");
    BAHAMUT_REQUIRE((ReadUInt64At(partyHeader, 0x00).has_value() && *ReadUInt64At(partyHeader, 0x00) == testCase.zoneId), "starter-city map current party header should write the zone id");
    BAHAMUT_REQUIRE((ReadUInt64At(partyHeader, 0x18).has_value() && *ReadUInt64At(partyHeader, 0x18) == expectedWireGroupId), "starter-city map current party header should write the world group id");
    BAHAMUT_REQUIRE((ReadUInt32At(partyHeader, 0x30).has_value() && *ReadUInt32At(partyHeader, 0x30) == bahamut::protocol::game::support::GROUP_TYPE_PARTY), "starter-city map current party header should write party type");
    BAHAMUT_REQUIRE((ReadUInt32At(partyHeader, 0x74).has_value() && *ReadUInt32At(partyHeader, 0x74) == 1), "starter-city map current party header should write the singleton member count");
    BAHAMUT_REQUIRE((ReadUInt32At(partyMembers, 0x10).has_value() && *ReadUInt32At(partyMembers, 0x10) == kSessionId), "starter-city map current party member row should write the local actor");
    BAHAMUT_REQUIRE(PayloadMatchesString(partyMembers, 0x1E, "Test Player"), "starter-city map current party member row should write the local name");
    BAHAMUT_REQUIRE((ReadUInt32At(partyMembers, 0x190).has_value() && *ReadUInt32At(partyMembers, 0x190) == 1), "starter-city map current party body should write one projected member row");
    BAHAMUT_REQUIRE((ReadUInt64At(partyEnd, 0x10).has_value() && *ReadUInt64At(partyEnd, 0x10) == expectedWireGroupId), "starter-city map current party end should write the group id");
    BAHAMUT_REQUIRE((ReadUInt64At(partyMarker, 0x00).has_value() && *ReadUInt64At(partyMarker, 0x00) == expectedWireGroupId), "starter-city map current party marker should write the group id");
    BAHAMUT_REQUIRE((ReadUInt32At(partyMarker, 0x10).has_value() && *ReadUInt32At(partyMarker, 0x10) == kSessionId), "starter-city map current party marker should write the local actor");
    BAHAMUT_REQUIRE((ReadUInt32At(partyMarker, 0x290).has_value() && *ReadUInt32At(partyMarker, 0x290) == 1), "starter-city map current party marker should write one marker");
    BAHAMUT_REQUIRE((ReadUInt64At(partyLayout, 0x00).has_value() && *ReadUInt64At(partyLayout, 0x00) == expectedWireGroupId), "starter-city map current party layout should write the group id");
    BAHAMUT_REQUIRE((ReadUInt32At(partyLayout, 0x08).has_value() && *ReadUInt32At(partyLayout, 0x08) == kSessionId), "starter-city map current party layout should write the local actor");
    BAHAMUT_REQUIRE(PayloadMatchesString(partyLayout, 0x16, "Test Player"), "starter-city map current party layout should write the local name");
}

void TestStarterCityActorSpawnPayloadAudit(
    const StarterCityCase&                                       testCase,
    const std::vector<bahamut::protocol::SubPacket>&             orderedMapSends,
    std::size_t                                                  actorSpawnStartIndex,
    const std::vector<bahamut::map::ScriptActorSpawnDefinition>& expectedActors,
    std::size_t                                                  actorSpawnPacketCount)
{
    const std::size_t actorSpawnEndIndex =
        actorSpawnStartIndex + actorSpawnPacketCount;
    BAHAMUT_REQUIRE(!expectedActors.empty(), "starter-city actor spawn audit should have expected actors");
    BAHAMUT_REQUIRE(orderedMapSends.size() >= actorSpawnEndIndex, "starter-city actor spawn should fit in ordered LoginReady sends");

    std::optional<std::size_t> lastAddActorIndex;
    for (std::size_t index = actorSpawnStartIndex; index < actorSpawnEndIndex; ++index)
    {
        if (HasOpcode(orderedMapSends[index], bahamut::protocol::MapServerOpcode::AddActor))
        {
            lastAddActorIndex = index;
        }
    }

    const bahamut::map::ScriptActorSpawnDefinition& firstActor = expectedActors.front();

    const bahamut::map::ScriptActorSpawnDefinition* lastActor = nullptr;
    if (lastAddActorIndex.has_value())
    {
        const std::uint32_t lastBurstSourceId = orderedMapSends[*lastAddActorIndex].header.sourceId;
        for (const auto& def : expectedActors)
        {
            if (def.actorId == lastBurstSourceId)
            {
                lastActor = &def;
                break;
            }
        }
    }
    BAHAMUT_REQUIRE(lastActor != nullptr, "starter-city actor spawn's last burst AddActor should match a manifest actor");

    const std::string firstActorObjectName = bahamut::map::BuildScriptActorName(
        firstActor.className,
        firstActor.zoneName,
        firstActor.actorNumber,
        firstActor.zoneId);
    const std::string lastActorObjectName = bahamut::map::BuildScriptActorName(
        lastActor->className,
        lastActor->zoneName,
        lastActor->actorNumber,
        lastActor->zoneId);
    const std::optional<std::size_t> firstInstantiateIndex = FindOpcodeSourceIndex(
        orderedMapSends,
        bahamut::protocol::MapServerOpcode::ActorInstantiate,
        firstActor.actorId,
        actorSpawnStartIndex,
        actorSpawnEndIndex);
    const std::optional<std::size_t> lastInstantiateIndex = FindOpcodeSourceIndex(
        orderedMapSends,
        bahamut::protocol::MapServerOpcode::ActorInstantiate,
        lastActor->actorId,
        actorSpawnStartIndex,
        actorSpawnEndIndex);

    const bahamut::protocol::SubPacket& firstSpawnPacket =
        orderedMapSends[actorSpawnStartIndex];
    BAHAMUT_REQUIRE((HasOpcode(firstSpawnPacket, bahamut::protocol::MapServerOpcode::AddActor) && firstSpawnPacket.header.sourceId == firstActor.actorId && firstSpawnPacket.payload.size() == 0x08 && ReadUInt8At(firstSpawnPacket, 0x00).has_value() && *ReadUInt8At(firstSpawnPacket, 0x00) == bahamut::protocol::map::kAddActorSpawnValue), "starter-city actor spawn should begin with the first manifest AddActor");
    BAHAMUT_REQUIRE(CountOpcodeInRange(orderedMapSends, bahamut::protocol::MapServerOpcode::AddActor, actorSpawnStartIndex, actorSpawnEndIndex) == testCase.actorSpawnBurstActorCount, std::string(testCase.city) + " actor spawn AddActor count: observed " + std::to_string(CountOpcodeInRange(orderedMapSends, bahamut::protocol::MapServerOpcode::AddActor, actorSpawnStartIndex, actorSpawnEndIndex)) + ", expected " + std::to_string(testCase.actorSpawnBurstActorCount));
    BAHAMUT_REQUIRE((firstInstantiateIndex.has_value() && PayloadMatchesString(orderedMapSends[*firstInstantiateIndex], 0x04, firstActorObjectName) && PayloadMatchesString(orderedMapSends[*firstInstantiateIndex], 0x24, firstActor.className) && PayloadMatchesBytes(orderedMapSends[*firstInstantiateIndex], 0x44, firstActor.encodedInitParams)), "starter-city actor spawn should preserve first actor name/class/init params");
    BAHAMUT_REQUIRE((lastInstantiateIndex.has_value() && PayloadMatchesString(orderedMapSends[*lastInstantiateIndex], 0x04, lastActorObjectName) && PayloadMatchesString(orderedMapSends[*lastInstantiateIndex], 0x24, lastActor->className) && PayloadMatchesBytes(orderedMapSends[*lastInstantiateIndex], 0x44, lastActor->encodedInitParams)), "starter-city actor spawn should preserve last burst actor name/class/init params");
}

void TestMapLoginReadyPayloadAudit(
    const StarterCityCase&                                       testCase,
    const bahamut::map::ZoneDefinition&                          zone,
    const bahamut::map::CharacterCore&                           character,
    const bahamut::world::WorldPartySnapshot&                    party,
    const bahamut::map::MapRuntimeResult&                        mapResult,
    const std::vector<bahamut::protocol::SubPacket>&             orderedMapSends,
    const std::vector<bahamut::map::ScriptActorSpawnDefinition>& actorSpawns,
    const FakeMapLuaRuntime&                                     luaRuntime)
{
    const std::vector<std::string> orderedMapFamilies = PacketFamilies(orderedMapSends);
    const std::string              groupHeaderFamily =
        Hex(static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GroupHeader));

    const std::vector<std::string> mapExpectedPrefix = {
        Hex(static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SendMessage)),
        Hex(static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::ChangeShadowActorFlag)),
        Hex(static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SetDalamud)),
        Hex(static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SetMusic)),
        Hex(static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SetWeather)),
        Hex(static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SetMap))
    };
    std::vector<std::string> mapActualPrefix;
    mapActualPrefix.insert(
        mapActualPrefix.end(),
        orderedMapFamilies.begin(),
        orderedMapFamilies.begin() + std::min(mapExpectedPrefix.size(), orderedMapFamilies.size()));
    FlowSequenceReport mapPrefixReport = CompareFamilies(mapActualPrefix, mapExpectedPrefix);

    const std::size_t                expectedCoreZoneInPackets = 90;
    const std::optional<std::size_t> actorSpawnPacketCount =
        ExpectedActorSpawnPacketCount(actorSpawns, character, testCase.zoneId);
    BAHAMUT_REQUIRE(actorSpawnPacketCount.has_value(), "starter-city actor spawn definitions should produce complete packet plans");
    BAHAMUT_REQUIRE(*actorSpawnPacketCount == testCase.actorSpawnPacketCount, std::string(testCase.city) + " actor spawn packets: observed " + std::to_string(*actorSpawnPacketCount) + ", expected " + std::to_string(testCase.actorSpawnPacketCount));
    const std::size_t expectedZoneInPackets =
        expectedCoreZoneInPackets + *actorSpawnPacketCount;
    const std::size_t expectedOrderedPackets = expectedZoneInPackets + 2;
    const std::size_t firstPostSetMapIndex   = mapExpectedPrefix.size();
    const std::size_t selfSpawnPacketCount   = 23;
    const std::size_t inventoryBeginIndex    = firstPostSetMapIndex + selfSpawnPacketCount;

    BAHAMUT_REQUIRE(orderedMapSends.size() >= mapExpectedPrefix.size(), "starter-city map should emit the audited LoginReady prefix");

    const std::uint32_t music =
        ReadUInt32At(orderedMapSends[3], 0x00).value_or(0);
    const std::uint32_t weather =
        ReadUInt32At(orderedMapSends[4], 0x00).value_or(0);
    const std::optional<std::size_t> mapPartyHeaderIndex = FindOpcodeIndex(
        orderedMapSends,
        bahamut::protocol::MapServerOpcode::GroupHeader,
        firstPostSetMapIndex);
    const std::size_t actorSpawnStartIndex = 1 + expectedCoreZoneInPackets;
    TestStarterCityActorSpawnPayloadAudit(
        testCase, orderedMapSends, actorSpawnStartIndex, actorSpawns, *actorSpawnPacketCount);

    BAHAMUT_REQUIRE(mapResult.Succeeded(), "starter-city map LoginReady should process");
    BAHAMUT_REQUIRE((mapResult.events.size() == 3 && mapResult.events[1].action == bahamut::map::MapSessionAction::PartySynced && mapResult.events[2].action == bahamut::map::MapSessionAction::LoginReady), "starter-city singleton map flow should sync party before LoginReady");
    BAHAMUT_REQUIRE((luaRuntime.calls.size() == 5 && luaRuntime.calls[0].hook == bahamut::map::MapLuaHookKind::OnBeginLogin && luaRuntime.calls[1].hook == bahamut::map::MapLuaHookKind::OnZoneIn && luaRuntime.calls[2].hook == bahamut::map::MapLuaHookKind::OnLogin && luaRuntime.calls[3].hook == bahamut::map::MapLuaHookKind::OnZoneIn && luaRuntime.calls[4].hook == bahamut::map::MapLuaHookKind::OnZoneInComplete), "starter-city map should call Lua hooks in order plus the client-ready re-establish and arrival hook");
    BAHAMUT_REQUIRE((luaRuntime.calls[0].zoneId == testCase.zoneId && luaRuntime.calls[1].zoneId == testCase.zoneId && luaRuntime.calls[2].zoneId == testCase.zoneId && luaRuntime.calls[3].zoneId == testCase.zoneId), "starter-city map Lua hooks should receive the starter zone");
    BAHAMUT_REQUIRE(mapResult.clientSends.size() == 2, "starter-city map should keep one onBeginLogin and one onLogin client send");
    BAHAMUT_REQUIRE(mapResult.zoneInClientSends.size() == expectedZoneInPackets, "starter-city map should keep core plus actor-spawn zone-in packet family");
    BAHAMUT_REQUIRE((mapResult.zoneInClientSendSegments.size() == 1 && mapResult.zoneInClientSendSegments[0].clientSendInsertIndex == 1), "starter-city map should insert zone-in sends between Lua sends");
    BAHAMUT_REQUIRE(orderedMapSends.size() == expectedOrderedPackets, "starter-city ordered map flow should include Lua sends around zone-in");
    BAHAMUT_REQUIRE(mapPrefixReport.Succeeded(), mapPrefixReport.Text());
    BAHAMUT_REQUIRE((!orderedMapFamilies.empty() && orderedMapFamilies[0] != groupHeaderFamily), "starter-city map zone-in flow should not be the first party group packet");
    BAHAMUT_REQUIRE(orderedMapSends.back().GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SendMessage), "starter-city ordered map flow should end with onLogin send");
    BAHAMUT_REQUIRE((HasOpcode(orderedMapSends[1], bahamut::protocol::MapServerOpcode::ChangeShadowActorFlag) && orderedMapSends[1].header.sourceId == kSessionId && ReadUInt8At(orderedMapSends[1], 0x00).has_value() && *ReadUInt8At(orderedMapSends[1], 0x00) == 0), "starter-city SetActorIsZoning should use the player actor and false dim flag");
    BAHAMUT_REQUIRE((HasOpcode(orderedMapSends[2], bahamut::protocol::MapServerOpcode::SetDalamud) && orderedMapSends[2].header.sourceId == kSessionId && ReadUInt32At(orderedMapSends[2], 0x00).has_value() && *ReadUInt32At(orderedMapSends[2], 0x00) == bahamut::protocol::map::kSetDalamudHiddenLevel), "starter-city setDalamud should hide the moon by default");
    BAHAMUT_REQUIRE((HasOpcode(orderedMapSends[3], bahamut::protocol::MapServerOpcode::SetMusic) && orderedMapSends[3].header.sourceId == 0 && (music & 0xFFFFU) == zone.dayMusic && ((music >> 16) & 0xFFFFU) == bahamut::protocol::map::kSetMusicEffectImmediate), "starter-city SetMusic should use zone day music and immediate mode");
    BAHAMUT_REQUIRE((HasOpcode(orderedMapSends[4], bahamut::protocol::MapServerOpcode::SetWeather) && orderedMapSends[4].header.sourceId == 0 && (weather & 0xFFFFU) == bahamut::protocol::map::kSetWeatherClear && ((weather >> 16) & 0xFFFFU) == bahamut::protocol::map::kSetWeatherTransitionImmediate), "starter-city SetWeather should use clear/immediate constants");
    BAHAMUT_REQUIRE((HasOpcode(orderedMapSends[5], bahamut::protocol::MapServerOpcode::SetMap) && orderedMapSends[5].header.sourceId == kSessionId && ReadUInt32At(orderedMapSends[5], 0x00).has_value() && *ReadUInt32At(orderedMapSends[5], 0x00) == zone.regionId && ReadUInt32At(orderedMapSends[5], 0x04).has_value() && *ReadUInt32At(orderedMapSends[5], 0x04) == testCase.zoneId && ReadUInt32At(orderedMapSends[5], 0x08).has_value() && *ReadUInt32At(orderedMapSends[5], 0x08) == bahamut::protocol::map::kSetMapFixedValue), "starter-city SetMap should write region, zone actor, and fixed value");
    BAHAMUT_REQUIRE((orderedMapSends.size() > firstPostSetMapIndex && HasOpcode(orderedMapSends[firstPostSetMapIndex], bahamut::protocol::MapServerOpcode::AddActor) && orderedMapSends[firstPostSetMapIndex].header.sourceId == kSessionId && orderedMapSends[firstPostSetMapIndex].header.targetId == kSessionId && orderedMapSends[firstPostSetMapIndex].payload.size() == 8 && ReadUInt8At(orderedMapSends[firstPostSetMapIndex], 0x00).has_value() && *ReadUInt8At(orderedMapSends[firstPostSetMapIndex], 0x00) == bahamut::protocol::map::kAddActorSpawnValue && std::all_of(orderedMapSends[firstPostSetMapIndex].payload.begin() + 1, orderedMapSends[firstPostSetMapIndex].payload.end(), [](std::uint8_t value)
                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   {
                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                       return value == 0;
                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                   })),
                    "starter-city first post-SetMap packet should be AddActor spawn value");
    TestStarterCitySelfSpawnPayloadAudit(character, orderedMapSends, firstPostSetMapIndex);
    TestStarterCityInventoryPayloadAudit(orderedMapSends, inventoryBeginIndex);
    TestStarterCityPlayerInitPayloadAudit(character, orderedMapSends, inventoryBeginIndex);
    BAHAMUT_REQUIRE(mapPartyHeaderIndex.has_value(), "starter-city singleton map LoginReady should echo backend-synced current party");
    TestMapCurrentPartyPayloadAudit(testCase, party, orderedMapSends, firstPostSetMapIndex);
    BAHAMUT_REQUIRE(CountOpcode(orderedMapSends, bahamut::protocol::MapServerOpcode::SetMap) == 1, "starter-city LoginReady should send one SetMap packet");
    BAHAMUT_REQUIRE(CountOpcode(orderedMapSends, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1, "starter-city LoginReady should send one inventory begin window");
    BAHAMUT_REQUIRE(CountOpcode(orderedMapSends, bahamut::protocol::MapServerOpcode::InventoryEndChange) == 1, "starter-city LoginReady should send one inventory end window");
}

void RunComposedStarterCityLoginHarness(const StarterCityCase& testCase)
{
    const bahamut::map::ZoneRegistry&                  registry = bahamut::test::ProductionZoneRegistry();
    const bahamut::map::ZoneDefinition*                zone     = registry.GetZone(testCase.zoneId);
    std::optional<bahamut::protocol::lobby::CharaInfo> created =
        bahamut::lobby::ApplyInitialCharacterCreateState(MakeCharaInfo(testCase.initialTown));
    bahamut::lobby::SelectedWorldEndpoint endpoint;
    endpoint.characterId = kSessionId;
    endpoint.serverId    = 1;
    endpoint.worldName   = "Bahamut";
    endpoint.address     = "127.0.0.1";
    endpoint.port        = 54994;

    bahamut::lobby::LobbyDataResponseBuildResult selectConfirm =
        bahamut::lobby::BuildSelectCharacterConfirmResponse(
            7,
            kSessionId,
            "session-token",
            endpoint,
            0x1122334455667788ULL,
            44);

    BAHAMUT_REQUIRE(zone != nullptr, "starter-city production zone should exist");
    BAHAMUT_REQUIRE(created.has_value(), "starter-city lobby character create state should build");
    BAHAMUT_REQUIRE((selectConfirm.Succeeded() && selectConfirm.packets.size() == 1), "starter-city lobby selected-character response should build");

    const bahamut::map::CharacterCore character =
        bahamut::test::MakeTestCharacter(testCase.initialTown, kSessionId, "Test Player");
    const bool lobbyOk = created->zoneId == testCase.zoneId && created->initialTown == testCase.initialTown && zone->zoneName == testCase.zoneName && character.currentZoneId == testCase.zoneId && selectConfirm.packets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::SelectCharacterConfirm);

    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  worldRegistry;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdPacket();
    std::optional<bahamut::protocol::SubPacket> login        = MakeLoginPacket();
    BAHAMUT_REQUIRE(lobbyOk, "starter-city lobby metadata should map to starter zone");
    BAHAMUT_REQUIRE((sessionFrame.has_value() && login.has_value()), "starter-city world packets should build");

    const std::vector<bahamut::protocol::SubPacket> sessionFramePackets = { *sessionFrame };
    const std::vector<bahamut::protocol::SubPacket> loginPackets        = { *login };
    std::optional<std::vector<std::uint8_t>>        sessionFrameBytes =
        MakeBasePacketBytes(bahamut::protocol::ConnectionType::Zone, sessionFramePackets);
    std::optional<std::vector<std::uint8_t>> loginBytes =
        MakeBasePacketBytes(bahamut::protocol::ConnectionType::Zone, loginPackets);
    BAHAMUT_REQUIRE((sessionFrameBytes.has_value() && loginBytes.has_value()), "starter-city world base packets should build");

    bahamut::world::WorldPacketProcessorResult sessionFrameResult =
        bahamut::world::ProcessWorldClientBasePacket(
            *sessionFrameBytes,
            worldRegistry,
            routeTable,
            testCase.zoneId,
            std::nullopt);
    worldRegistry.SetSessionName(kSessionId, "Test Player");
    bahamut::world::WorldPacketProcessorResult loginResult =
        bahamut::world::ProcessWorldClientBasePacket(
            *loginBytes,
            worldRegistry,
            routeTable,
            testCase.zoneId,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, kSessionId });
    std::optional<bahamut::world::WorldPartySnapshot> party =
        worldRegistry.GetPartySnapshot(kSessionId);

    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(character);
    bahamut::map::ZoneRegistry                            zoneRegistry = registry;
    FakeMapLuaRuntime                                     luaRuntime;
    bahamut::map::SeededMapRuntime                        mapRuntime(zoneRegistry, luaRuntime);
    std::vector<bahamut::map::ScriptActorSpawnDefinition> actorSpawns =
        bahamut::test::ProductionActorSpawnDefinitions(testCase.zoneId);
    BAHAMUT_REQUIRE(actorSpawns.size() == testCase.actorSpawnActorCount, "starter-city actor spawn should preserve source-backed actor count");

    const std::vector<bahamut::map::ScriptActorSpawnDefinition> expectedActorSpawns = actorSpawns;
    mapRuntime.SetForcedInstanceActorSpawn(std::move(actorSpawns));

    BAHAMUT_REQUIRE(loginResult.backendSends.size() == 2, "starter-city world singleton login should sync party then forward map login");

    bahamut::map::MapRuntimeResult mapResult =
        mapRuntime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ kSessionId, true });
    AppendMapRuntimeResult(
        mapResult, DispatchWorldBackendSendToMap(mapRuntime, loginResult.backendSends[0].message));
    AppendMapRuntimeResult(
        mapResult, DispatchWorldBackendSendToMap(mapRuntime, loginResult.backendSends[1].message));
    std::vector<bahamut::protocol::SubPacket> orderedMapSends =
        OrderedMapClientSends(mapResult);

    std::optional<bahamut::protocol::SubPacket> zoneInComplete =
        MakeZoneInCompletePacket(0x6A0565BB, 0xFFFFFFFFU);
    std::optional<std::vector<std::uint8_t>> zoneCompleteBytes;
    if (zoneInComplete.has_value())
    {
        const std::vector<bahamut::protocol::SubPacket> zoneCompletePackets = { *zoneInComplete };
        zoneCompleteBytes                                                   = MakeSubPacketStream(zoneCompletePackets);
    }

    BAHAMUT_REQUIRE((zoneInComplete.has_value() && zoneCompleteBytes.has_value()), "starter-city post-LoginReady ZoneInComplete packet should build");

    bahamut::map::MapRuntimeResult zoneCompleteResult =
        mapRuntime.ProcessClientPacketStream(*zoneCompleteBytes);
    const bahamut::ipc::PartySync* partySync =
        std::get_if<bahamut::ipc::PartySync>(&loginResult.backendSends[0].message);
    const bahamut::ipc::ClientPacketRelay* loginRelay =
        std::get_if<bahamut::ipc::ClientPacketRelay>(&loginResult.backendSends[1].message);
    const bahamut::protocol::SubPacketStreamParseResult loginRelayParsed =
        loginRelay != nullptr ? bahamut::protocol::ParseSubPacketStream(loginRelay->stream)
                              : bahamut::protocol::SubPacketStreamParseResult{};
    const bahamut::map::MapSession* mapSession = mapRuntime.Sessions().GetSession(kSessionId);

    BAHAMUT_REQUIRE(sessionFrameResult.Succeeded(), "starter-city world session-ID frame should process");
    BAHAMUT_REQUIRE(loginResult.Succeeded(), "starter-city world login should process");
    BAHAMUT_REQUIRE(party.has_value(), "starter-city world login should create singleton party");
    BAHAMUT_REQUIRE((partySync != nullptr && partySync->partyGroupId == party->groupId && partySync->ownerActorId == kSessionId && partySync->memberActorIds == std::vector<std::uint32_t>{ kSessionId }), "starter-city world singleton login should sync party before map login");
    BAHAMUT_REQUIRE((loginRelay != nullptr && loginRelayParsed.Succeeded() && !loginRelayParsed.packets.empty() && loginRelayParsed.packets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login)), "starter-city world singleton login should forward map login");
    BAHAMUT_REQUIRE((mapSession != nullptr && mapSession->character.has_value()), "starter-city map login should retain the derived character state");
    TestWorldLoginPayloadAudit(loginResult);
    TestMapLoginReadyPayloadAudit(testCase, *zone, *mapSession->character, *party, mapResult, orderedMapSends, expectedActorSpawns, luaRuntime);
    BAHAMUT_REQUIRE(zoneCompleteResult.Succeeded(), "starter-city repeated ZoneInComplete after LoginReady should process");
    BAHAMUT_REQUIRE((zoneCompleteResult.clientSends.empty() && zoneCompleteResult.zoneInClientSends.empty()), "starter-city repeated ZoneInComplete after LoginReady should stay packet-silent");
}

TEST_CASE("Composed starter city login harness runs for every starter city", "[core][integration][starter-city-flow]")
{
    bahamut::settings::Init(".");

    for (const StarterCityCase& testCase : StarterCityCases())
    {
        RunComposedStarterCityLoginHarness(testCase);
    }
}

TEST_CASE("Starter city flow covers the party diagnostic sequence", "[core][integration][starter-city-flow]")
{
    bahamut::settings::Init(".");
    bahamut::world::RouteTable                  routeTable = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry  registry;
    std::optional<bahamut::protocol::SubPacket> sessionFrame = MakeSessionIdPacket();
    std::optional<bahamut::protocol::SubPacket> login        = MakeLoginPacket();
    BAHAMUT_REQUIRE((sessionFrame.has_value() && login.has_value()), "Gridania party diagnostic setup packets should build");

    const std::vector<bahamut::protocol::SubPacket> sessionFramePackets = { *sessionFrame };
    const std::vector<bahamut::protocol::SubPacket> loginPackets        = { *login };
    std::optional<std::vector<std::uint8_t>>        sessionFrameBytes =
        MakeBasePacketBytes(bahamut::protocol::ConnectionType::Zone, sessionFramePackets);
    std::optional<std::vector<std::uint8_t>> loginBytes =
        MakeBasePacketBytes(bahamut::protocol::ConnectionType::Zone, loginPackets);
    BAHAMUT_REQUIRE((sessionFrameBytes.has_value() && loginBytes.has_value()), "Gridania party diagnostic base packets should build");

    bahamut::world::WorldPacketProcessorResult sessionFrameResult =
        bahamut::world::ProcessWorldClientBasePacket(
            *sessionFrameBytes,
            registry,
            routeTable,
            kGridaniaZoneId,
            std::nullopt);
    bahamut::world::WorldPacketProcessorResult loginResult =
        bahamut::world::ProcessWorldClientBasePacket(
            *loginBytes,
            registry,
            routeTable,
            kGridaniaZoneId,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, kSessionId });
    std::optional<bahamut::world::WorldPartySnapshot> party =
        registry.GetPartySnapshot(kSessionId);
    BAHAMUT_REQUIRE((sessionFrameResult.Succeeded() && loginResult.Succeeded() && party.has_value()), "Gridania party diagnostic login setup should succeed");

    std::optional<bahamut::protocol::SubPacket> firstDiagnostic =
        MakeDiagnosticEventStartPacket(
            0,
            "#100 ***** Client Script ERROR ***** lpb version: 50463");
    std::optional<bahamut::protocol::SubPacket> secondDiagnostic =
        MakeDiagnosticEventStartPacket(
            1,
            "PlayerPartyGroup:initAsPartyGroup() [?:120]");
    std::optional<bahamut::protocol::SubPacket> thirdDiagnostic =
        MakeDiagnosticEventStartPacket(
            2,
            "GroupBaseClass:_onInit() [?:383]");
    std::optional<bahamut::protocol::SubPacket> groupCreated =
        MakeGroupWorkUpdatePacket(party->groupId, "/_init");
    std::optional<bahamut::protocol::SubPacket> lockTarget =
        MakeLockTargetPacket(0xC0000000, 0xFFFFFFFF);
    std::optional<bahamut::protocol::SubPacket> ping =
        MakeMapPingPacket(0x03AFC43E);
    BAHAMUT_REQUIRE((firstDiagnostic.has_value() && secondDiagnostic.has_value() && thirdDiagnostic.has_value() && groupCreated.has_value() && lockTarget.has_value() && ping.has_value()), "Gridania party diagnostic late packets should build");

    const std::vector<bahamut::protocol::SubPacket> latePackets = {
        *firstDiagnostic,
        *secondDiagnostic,
        *thirdDiagnostic,
        *groupCreated,
        *lockTarget,
        *ping
    };
    std::optional<std::vector<std::uint8_t>> lateBytes =
        MakeBasePacketBytes(bahamut::protocol::ConnectionType::Zone, latePackets);
    BAHAMUT_REQUIRE(lateBytes.has_value(), "Gridania party diagnostic late base packet should build");

    bahamut::world::WorldPacketProcessorResult lateResult =
        bahamut::world::ProcessWorldClientBasePacket(
            *lateBytes,
            registry,
            routeTable,
            kGridaniaZoneId,
            bahamut::world::WorldPeerChannel{ bahamut::world::WorldClientChannel::Zone, kSessionId });

    const std::vector<std::string> expectedBackend = {
        Hex(static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::EventStart)),
        Hex(static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::EventStart)),
        Hex(static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::EventStart)),
        Hex(static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::LockTarget)),
        Hex(static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Ping))
    };
    const std::vector<std::string> expectedClient = {
        Hex(static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SynchGroupWorkValues))
    };
    FlowSequenceReport backendReport =
        CompareFamilies(BackendPacketFamilies(lateResult.backendSends), expectedBackend);
    FlowSequenceReport clientReport =
        CompareFamilies(WorldClientPacketFamilies(lateResult.clientPacketSends), expectedClient);

    BAHAMUT_REQUIRE(lateResult.Succeeded(), "Gridania party diagnostic late sequence should process");
    BAHAMUT_REQUIRE(backendReport.Succeeded(), backendReport.Text());
    BAHAMUT_REQUIRE(clientReport.Succeeded(), clientReport.Text());
    BAHAMUT_REQUIRE(lateResult.clientPacketSends[0].targetSessionId == kSessionId, "Gridania party diagnostic init should target the fake client session");
    BAHAMUT_REQUIRE(lateResult.clientPacketSends[0].packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SynchGroupWorkValues), "Gridania party diagnostic should answer party GroupWorkUpdate from world");
}

} // namespace
