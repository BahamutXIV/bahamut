#pragma once

#include "gathering_point.h"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace bahamut::map::gathering
{

struct NodeSelectionPolicy
{
    std::uint32_t normalGroupLimit            = 0;
    double        normalSpacing               = 0.0;
    std::uint32_t normalReuseDistinctMinimum  = 0;
    bool          excludeJustDepleted         = false;
    std::uint32_t truthCandidateLimit         = 0;
    double        truthMinerSpacing           = 0.0;
    std::uint32_t truthSelectionBucketSeconds = 0;
    std::uint32_t truthRevealLeaseSeconds     = 0;
};

// Caches only point IDs. Catalog definitions and spawn actor IDs stay shared.
class NormalNodeSelector
{
public:
    using Clock = std::function<std::uint64_t()>;

    NormalNodeSelector();
    NormalNodeSelector(std::uint64_t seed, Clock clock);

    [[nodiscard]] const std::vector<std::uint32_t>* Cached(
        std::uint32_t playerId, std::uint32_t zoneId) const;
    [[nodiscard]] const std::vector<std::uint32_t>& Select(
        std::uint32_t playerId, std::uint32_t zoneId, const NodeSelectionPolicy& policy, std::span<const GatheringPoint* const> candidates) const;
    void                                       Remove(std::uint32_t playerId, std::uint32_t zoneId, std::uint32_t pointId);
    [[nodiscard]] std::optional<std::uint32_t> ReplacementFor(
        std::uint32_t playerId, std::uint32_t zoneId, const GatheringPoint& spent, const NodeSelectionPolicy& policy, std::span<const GatheringPoint* const> candidates) const;
    bool ActivateReplacement(std::uint32_t playerId, std::uint32_t zoneId, std::uint32_t pointId);

private:
    std::uint64_t                                                                         seed_;
    Clock                                                                                 clock_;
    mutable std::map<std::pair<std::uint32_t, std::uint32_t>, std::vector<std::uint32_t>> selections_;
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::vector<std::uint32_t>>         depleted_;
};

struct TruthRevealLease
{
    std::uint32_t playerId  = 0;
    std::uint32_t zoneId    = 0;
    std::uint32_t pointId   = 0;
    std::uint32_t actorId   = 0;
    std::uint64_t expiresAt = 0;
};

// Filtered bucket membership and the single live reveal have separate lifetimes.
class TruthNodeSelector
{
public:
    using Clock = NormalNodeSelector::Clock;
    TruthNodeSelector();
    TruthNodeSelector(std::uint64_t seed, Clock clock);
    [[nodiscard]] const std::vector<std::uint32_t>& Select(
        std::uint32_t playerId, std::uint32_t zoneId, std::string_view searchType, int maxGrade, bool exactGrade, const NodeSelectionPolicy& policy, std::span<const GatheringPoint* const> candidates);
    [[nodiscard]] const std::optional<TruthRevealLease>& Reveal() const;
    [[nodiscard]] bool                                   IsRevealed(std::uint32_t playerId, std::uint32_t zoneId, std::uint32_t pointId) const;
    void                                                 Publish(std::uint32_t playerId, std::uint32_t zoneId, std::uint32_t pointId, std::uint32_t actorId, const NodeSelectionPolicy& policy);
    void                                                 Deplete(std::uint32_t playerId, std::uint32_t zoneId, std::uint32_t pointId, const NodeSelectionPolicy& policy);
    void                                                 ClearReveal();

private:
    using SearchKey = std::tuple<std::uint32_t, std::uint32_t, std::string, int, bool>;

    struct BucketSelection
    {
        std::uint64_t              bucket;
        std::vector<std::uint32_t> ids;
    };

    std::uint64_t                                                      seed_;
    Clock                                                              clock_;
    std::map<SearchKey, BucketSelection>                               selections_;
    std::map<std::pair<std::uint32_t, std::uint32_t>, BucketSelection> depleted_;
    std::optional<TruthRevealLease>                                    reveal_;
};

} // namespace bahamut::map::gathering
