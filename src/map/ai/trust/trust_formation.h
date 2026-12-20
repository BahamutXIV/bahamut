#pragma once

#include "ai/trust/trust_brain.h"

#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

// Follow formation of one leader's trusts: leader motion, breadcrumb trail, walkable
// width and the slot each trust follows. Pure: the runtime feeds it leader samples, the trusts'
// positions and terrain queries, and reads back each trust's goal.
namespace bahamut::map::trust
{

// Spacing between stopped party members: a member closer than Min steps away to Want.
inline constexpr double kSeparationMin  = 1.1;
inline constexpr double kSeparationWant = 1.7;

// How a leader's trusts line up, by the walkable width around the leader.
enum class FormationMode : std::uint8_t
{
    SingleFile, // corridors, doorways, bridges: one column on the leader's footsteps
    TwoWide,    // paths and streets: pairs
    Fan,        // open ground: a loose wedge behind the leader, an arc when stopped
};

struct LeaderSample
{
    Vec3   position;
    double rotation = 0.0;
};

// One of the leader's trusts, in summon order.
struct RosterTrust
{
    std::uint32_t actorId = 0U;
    Role          role    = Role::Melee;
};

// A trust to steer this tick.
struct FollowTrust
{
    std::uint32_t actorId = 0U;
    Vec3          position;
    double        rotation = 0.0;
    bool          engaged  = false; // fighting: it heads back to its place without the start delays
};

// A living party member in the leader's area; trusts yield to the trust with the lower actor id and
// to anyone who is not a trust.
struct FormationPeer
{
    std::uint32_t actorId = 0U;
    bool          isTrust = false;
    Vec3          position;
};

class Formation
{
public:
    // Once per tick, before Follow: leader motion, trail, rank order, width sampling and the
    // layout blend. hasNavmesh false treats the width as open ground and fans out.
    void Update(
        std::uint64_t                   nowMillis,
        const LeaderSample&             leader,
        const std::vector<RosterTrust>& roster,
        bool                            hasNavmesh,
        const Terrain&                  terrain);

    // Computes and stores the trust's goal for this tick (see GoalOf). The goal is empty when the
    // trust is past the warp distance, which the brain handles.
    void Follow(
        std::uint64_t                     nowMillis,
        const FollowTrust&                trust,
        const std::vector<FormationPeer>& peers,
        const Terrain&                    terrain);

    // Drops the stored goal and follow state of a trust that is not steered this tick.
    void Forget(std::uint32_t actorId);

    [[nodiscard]] std::optional<MoveGoal> GoalOf(std::uint32_t actorId) const;
    // Role-ordered rank; a trust not on the roster ranks after everyone.
    [[nodiscard]] std::uint32_t RankOf(std::uint32_t actorId) const;
    [[nodiscard]] std::uint32_t Count() const noexcept;
    // Idle arc slot (0-1 flanks, 2-6 behind) or -1.
    [[nodiscard]] int IdleSlotOf(std::uint32_t actorId) const;

    [[nodiscard]] bool          LeaderMoving(std::uint64_t nowMillis) const noexcept;
    [[nodiscard]] bool          LeaderWalking(std::uint64_t nowMillis) const noexcept;
    [[nodiscard]] FormationMode Mode() const noexcept;
    [[nodiscard]] double        Spread() const noexcept;
    [[nodiscard]] double        Width() const noexcept;
    [[nodiscard]] double        LeaderSpeed() const noexcept;
    [[nodiscard]] std::size_t   TrailSize() const noexcept;

    // Layout place of a rank at the current Spread: yalms behind the leader along the trail and
    // sideways of it (positive: right of the direction of travel).
    void Layout(std::uint32_t rank, double& back, double& lateral) const;
    // Where a rank belongs in the moving formation, on the ground, with its distance from the
    // leader in the layout.
    [[nodiscard]] Vec3 MovingSlot(std::uint32_t rank, const Terrain& terrain, double& radius) const;
    // The point `arc` yalms behind the leader along its trail and the direction of travel there.
    [[nodiscard]] Vec3 At(double arc, double& headingX, double& headingZ) const;

private:
    struct TrustState
    {
        bool                    following    = false;
        bool                    catchingUp   = false;
        bool                    faceOnArrive = false;
        bool                    pending      = false; // an idle slot is to be picked for the anchor
        bool                    hasAnchor    = false;
        bool                    hasFace      = false;
        Vec3                    anchor;
        double                  anchorRotation = 0.0;
        std::uint32_t           anchorSerial   = 0U;
        std::optional<Vec3>     adjustDest;
        std::uint64_t           adjustSinceMillis = 0U; // last time the trust made progress toward adjustDest
        Vec3                    adjustProgressAnchor;
        std::uint64_t           nextSeparateMillis = 0U;
        double                  faceYaw            = 0.0;
        std::optional<MoveGoal> goal;
    };

    void                 Track(std::uint64_t nowMillis, const Vec3& position);
    void                 AddTrail(const Vec3& position);
    void                 Rerank(std::uint64_t nowMillis);
    void                 SampleWidth(std::uint64_t nowMillis, bool moving, bool hasNavmesh, const Terrain& terrain);
    [[nodiscard]] double CrossWidth(const Terrain& terrain, const Vec3& point, double headingX, double headingZ) const;
    [[nodiscard]] double TrailLength() const;
    [[nodiscard]] Vec3   PointAt(double arc) const;
    void                 Heading(double arc, double& headingX, double& headingZ) const;
    void                 BackDirection(double& backX, double& backZ) const;
    [[nodiscard]] double SideRoom(const Terrain& terrain, const Vec3& point, double headingX, double headingZ, double lateral) const;

    [[nodiscard]] Vec3 IdlePoint(
        std::uint32_t actorId, const TrustState& state, const Vec3& columnSlot, const Terrain& terrain) const;
    [[nodiscard]] double          FaceYaw(std::uint32_t actorId, const TrustState& state, const Vec3& at) const;
    [[nodiscard]] static MoveGoal StandGoal(const FollowTrust& trust, const TrustState& state, bool leaderMoving);
    [[nodiscard]] bool            Settle(
        std::uint64_t                     nowMillis,
        const FollowTrust&                trust,
        TrustState&                       state,
        std::uint32_t                     rank,
        const Vec3&                       columnSlot,
        const std::vector<FormationPeer>& peers,
        const Terrain&                    terrain) const;
    [[nodiscard]] bool Separate(
        std::uint64_t                     nowMillis,
        const FollowTrust&                trust,
        TrustState&                       state,
        std::uint32_t                     rank,
        const std::vector<FormationPeer>& peers,
        const Terrain&                    terrain) const;

    LeaderSample leader_;

    // Leader motion, measured from positions: a client's move state is not kept up to date.
    bool          hasLastPosition_ = false;
    Vec3          lastPosition_;
    std::uint64_t lastPositionMillis_  = 0U;
    bool          hasMoved_            = false;
    std::uint64_t lastMovedMillis_     = 0U;
    std::uint64_t startedMovingMillis_ = 0U;
    bool          hasStopped_          = false;
    std::uint64_t stoppedSinceMillis_  = 0U;
    bool          wasMoving_           = false;
    double        speed_               = 0.0;

    std::vector<Vec3> trail_; // the leader's footsteps, oldest first
    double            extendClear_ = 12.0;

    FormationMode mode_             = FormationMode::TwoWide;
    double        spread_           = 0.5; // 0 single file, 0.5 two wide, 1 fan
    double        width_            = -1.0;
    std::uint64_t nextSampleMillis_ = 0U;
    int           widenVotes_       = 0;
    bool          hasUpdated_       = false;
    std::uint64_t lastUpdateMillis_ = 0U;

    std::vector<RosterTrust>                         roster_;
    std::unordered_map<std::uint32_t, std::uint32_t> ranks_;
    std::unordered_map<std::uint32_t, int>           idleSlots_;
    std::uint32_t                                    count_           = 0U;
    std::uint64_t                                    nextRanksMillis_ = 0U;

    std::unordered_map<std::uint32_t, TrustState> trusts_;
};

} // namespace bahamut::map::trust
