#pragma once

#include "actor/character_state.h"
#include "ai/helpers/cone_area.h"

#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

namespace bahamut::map
{

class MapSessionContainer;
class MobRegistry;

enum class TargetKind
{
    Player,
    Mob,
};

struct ActorHandle
{
    TargetKind    kind       = TargetKind::Player;
    std::uint32_t actorId    = 0;
    std::uint64_t generation = 0;
    // Content spawns can replace a roster actor while retaining its mob row.
    std::uint64_t ownerGeneration   = 0;
    std::uint64_t contentGeneration = 0;

    bool operator==(const ActorHandle&) const = default;
};

enum class TargetRelation
{
    Any,
    Self,
    Friendly,
    Hostile,
    // Every attackable actor but the caster, whatever its allegiance.
    AnyOther,
};

enum class TargetLife
{
    Alive,
    Dead,
};

struct TargetFilter
{
    TargetRelation relation = TargetRelation::Any;
    TargetLife     life     = TargetLife::Alive;
};

enum class TargetContext
{
    Zone,
    Mobs,
    Party,
};

enum class TargetOrigin
{
    Caster,
    Target,
};

// Queries run synchronously on the map thread. Results retain registry identity,
// not entity pointers; revalidate a handle before using it after a registry change.
class TargetFind
{
public:
    // The default query time is the wall clock at construction.
    TargetFind(const MapSessionContainer& sessions, const MobRegistry& mobs, std::uint32_t casterActorId);
    TargetFind(const MapSessionContainer& sessions, const MobRegistry& mobs, std::uint32_t casterActorId, std::uint64_t nowMs);

    [[nodiscard]] std::optional<ActorHandle> FindSingleTarget(
        std::uint32_t targetActorId, TargetFilter filter = {}) const;
    [[nodiscard]] bool IsValidTarget(ActorHandle target, TargetFilter filter = {}) const;

    // Party contexts use the primary target's roster.
    // Circles are XZ, reach a candidate's body surface, and take a separate
    // maximum absolute Y difference.
    [[nodiscard]] std::vector<ActorHandle> FindWithinArea(
        std::uint32_t targetActorId,
        TargetContext context,
        TargetOrigin  origin,
        double        radius,
        TargetFilter  filter = {},
        double        height = std::numeric_limits<double>::infinity()) const;

    // A sector from the apex that reaches a candidate's body surface, aimed by the
    // caster's facing. Widths of pi or more find nothing; height is a separate
    // maximum absolute Y difference.
    [[nodiscard]] std::vector<ActorHandle> FindWithinCone(
        std::uint32_t targetActorId, TargetContext context, const ConeArea& cone, double height, TargetFilter filter = {}) const;

    // Ground-telegraph resolution around an immutable snapshot captured at
    // queue time: the selected actor may move while the command is casting.
    // Candidates still pass the relation/life/zone gates against the caster.
    [[nodiscard]] std::vector<ActorHandle> FindWithinAreaAtPosition(
        const CharacterPosition& center,
        TargetContext            context,
        double                   radius,
        TargetFilter             filter = {},
        double                   height = std::numeric_limits<double>::infinity()) const;
    [[nodiscard]] std::vector<ActorHandle> FindWithinConeAtPosition(
        const CharacterPosition& origin, double facing, TargetContext context, const ConeArea& cone, double height, TargetFilter filter = {}) const;

    // Height is the full vertical span; zero leaves Y unrestricted.
    [[nodiscard]] std::vector<ActorHandle> FindWithinBoxAtPosition(
        const CharacterPosition& origin, TargetContext context, double minDistance, double maxDistance, double width, double height, TargetFilter filter = {}) const;

    // Keep the main target, when present, then the nearest actors to the centre.
    void LimitAreaTargets(std::vector<ActorHandle>& targets, const CharacterPosition& center, std::uint32_t primaryActorId) const;

private:
    struct Target;

    [[nodiscard]] std::optional<Target>      Resolve(std::uint32_t actorId) const;
    [[nodiscard]] bool                       Valid(const Target& caster, const Target& target, TargetFilter filter) const;
    [[nodiscard]] std::vector<std::uint32_t> Candidates(const Target& target, TargetContext context) const;

    const MapSessionContainer& sessions_;
    const MobRegistry&         mobs_;
    const std::uint64_t        nowMs_;
    std::optional<ActorHandle> caster_;
};

} // namespace bahamut::map
