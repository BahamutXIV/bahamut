#pragma once

#include "actor/character_state.h"
#include "ai/helpers/target_find.h"
#include "navigation/navmesh_provider.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace bahamut::map
{

enum class BattleBoundaryKind
{
    None,
    Circle,
    Rectangle,
    Line
};

struct BattleMovementBoundary
{
    BattleBoundaryKind kind = BattleBoundaryKind::None;
    double             x    = 0.0;
    double             z    = 0.0;
    double             a    = 0.0;
    double             b    = 0.0;
};

struct BattleObjectCollision
{
    std::uint32_t     id = 0;
    std::string       uniqueId;
    std::uint32_t     zoneId = 0;
    std::string       privateAreaName;
    std::uint32_t     privateAreaLevel = 0;
    CharacterPosition position;
    bool              box     = false;
    double            radius  = 0.0;
    double            width   = 0.0;
    double            depth   = 0.0;
    double            height  = 0.0;
    bool              enabled = false;
};

// A move the client runs itself from the result row's effect id.
struct BattleForcedMove
{
    ActorHandle source;
    ActorHandle target;
    double      pushYalms = 0.0; // 0 draws the target in to the source
};

[[nodiscard]] bool                             IsFiniteBattlePosition(const CharacterPosition& position);
[[nodiscard]] std::optional<CharacterPosition> ClampBattleBoundary(
    const BattleMovementBoundary& boundary,
    const CharacterPosition&      start,
    const CharacterPosition&      requested);
[[nodiscard]] std::optional<CharacterPosition> ResolveBattleDrawInEndpoint(
    const CharacterPosition&               start,
    const CharacterPosition&               origin,
    const BattleMovementBoundary&          boundary,
    const NavmeshProvider&                 navmesh,
    std::span<const BattleObjectCollision> collisions);

// Missing optional source table is an explicit supported state. Any present
// table/query/row failure aborts init rather than discarding collisions.
[[nodiscard]] std::vector<BattleObjectCollision> LoadBattleObjectCollisions();

} // namespace bahamut::map
