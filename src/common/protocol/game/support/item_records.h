#pragma once

#include "protocol/byte_buffer.h"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace bahamut::protocol::map
{

struct InventoryItemPacketData;
struct LinkedItemPacketData;

} // namespace bahamut::protocol::map

namespace bahamut::protocol::game::support
{

struct InventoryItemModifierPacketData
{
    std::uint32_t               durability  = 0;
    std::uint16_t               use         = 0;
    std::uint32_t               materiaId   = 0;
    std::uint32_t               materiaLife = 0;
    std::uint8_t                mainQuality = 0;
    std::array<std::uint8_t, 3> subQuality{};
    std::uint32_t               polish     = 0;
    std::uint32_t               param1     = 0;
    std::uint32_t               param2     = 0;
    std::uint32_t               param3     = 0;
    std::uint16_t               spiritbind = 0;
    std::array<std::uint8_t, 5> materiaType{};
    std::array<std::uint8_t, 5> materiaGrade{};
};

[[nodiscard]] bool WriteInventoryItemModifier(
    protocol::ByteWriter&                  writer,
    const InventoryItemModifierPacketData& modifiers);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> EncodeInventoryItemRecord(
    const bahamut::protocol::map::InventoryItemPacketData& item);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> EncodeLinkedItemRecord(
    const bahamut::protocol::map::LinkedItemPacketData& item);

} // namespace bahamut::protocol::game::support
