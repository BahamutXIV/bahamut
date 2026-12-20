#pragma once

#include "map_packet_processor.h"
#include "protocol/packet_diagnostics.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

enum class MapLuaRuntimeError;
enum class MapLuaHookKind;

// Shared with the ipc transport (src/map/ipc_client.cpp), which reuses these
// instead of duplicating them.

[[nodiscard]] std::string_view ToString(MapPacketProcessorError error);
[[nodiscard]] std::string_view ToString(MapLuaRuntimeError error);
[[nodiscard]] std::string_view ToString(MapLuaHookKind hook);

using bahamut::protocol::diagnostics::HexWord;

[[nodiscard]] std::string OneLine(std::string_view value);
[[nodiscard]] std::string ActionSummary(std::span<const MapPacketProcessorEvent> events);

} // namespace bahamut::map
