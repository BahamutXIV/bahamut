#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <span>
#include <vector>

namespace bahamut::map
{

struct ActionResult;
struct BattleCommandSpec;
struct MapSession;
class BattleCommandRegistry;
class MapRuntime;

void AppendComboProperties(
    std::uint32_t actorId, std::uint32_t first, std::uint32_t second, std::vector<protocol::SubPacket>& sends);
void ClearNativeCombo(MapRuntime& runtime, MapSession& session, std::vector<protocol::SubPacket>& sends);
void MarkNativeComboHit(
    const BattleCommandRegistry& registry, const MapSession& session, const BattleCommandSpec& spec, bool isCombo, std::span<ActionResult> rows);

} // namespace bahamut::map
