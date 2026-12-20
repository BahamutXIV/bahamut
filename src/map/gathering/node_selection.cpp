#include "node_selection.h"

#include <algorithm>
#include <chrono>
#include <initializer_list>
#include <limits>
#include <random>
#include <string>
#include <tuple>

namespace bahamut::map::gathering
{
namespace
{

std::uint64_t newSeed()
{
    std::random_device random;
    return (static_cast<std::uint64_t>(random()) << 32U) ^ random();
}

std::uint64_t utcSeconds()
{
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::seconds>(
                                          std::chrono::system_clock::now().time_since_epoch())
                                          .count());
}

std::uint64_t mix(std::uint64_t value)
{
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

using GroupKey = std::tuple<std::uint32_t, std::uint8_t, std::uint8_t, std::string>;

std::uint64_t Rank(std::uint64_t seed, std::uint32_t playerId, std::uint32_t zoneId, const GroupKey& group, std::uint32_t pointId, std::uint64_t bucket)
{
    std::uint64_t rank = mix(seed);
    for (const std::uint64_t value : { std::uint64_t(playerId), std::uint64_t(zoneId), std::uint64_t(std::get<0>(group)), std::uint64_t(std::get<1>(group)), std::uint64_t(std::get<2>(group)), bucket, std::uint64_t(pointId) })
    {
        rank = mix(rank ^ value);
    }
    for (const unsigned char value : std::get<3>(group))
    {
        rank = mix(rank ^ value);
    }
    return rank;
}

struct RankedPoint
{
    const GatheringPoint* point;
    std::uint64_t         rank;
};

struct Group
{
    std::vector<RankedPoint> points;
    std::size_t              next     = 0;
    std::uint32_t            selected = 0;
};

} // namespace

NormalNodeSelector::NormalNodeSelector()
: NormalNodeSelector(newSeed(), utcSeconds)
{
}

NormalNodeSelector::NormalNodeSelector(std::uint64_t seed, Clock clock)
: seed_(seed)
, clock_(std::move(clock))
{
}

const std::vector<std::uint32_t>* NormalNodeSelector::Cached(
    std::uint32_t playerId, std::uint32_t zoneId) const
{
    const auto found = selections_.find({ playerId, zoneId });
    return found == selections_.end() ? nullptr : &found->second;
}

const std::vector<std::uint32_t>& NormalNodeSelector::Select(
    std::uint32_t playerId, std::uint32_t zoneId, const NodeSelectionPolicy& policy, std::span<const GatheringPoint* const> candidates) const
{
    if (const auto cached = Cached(playerId, zoneId))
    {
        return *cached;
    }

    // One bucket is captured for this initial zone selection, never during sorting.
    // Existing normal membership does not rotate when a later bucket begins.
    const std::uint64_t       bucket = clock_() / policy.truthSelectionBucketSeconds;
    std::map<GroupKey, Group> groups;
    for (const GatheringPoint* point : candidates)
    {
        if (point == nullptr || point->zoneId != zoneId || point->guildlevePrivateOnly || point->hidden || point->requiresTruth)
        {
            continue;
        }
        const GroupKey key{ point->placeId, point->grade, ClassIdValue<std::uint8_t>(point->classId), NormalizeGatheringType(point->gatheringType) };
        groups[key].points.push_back({ point, Rank(seed_, playerId, zoneId, key, point->id, bucket) });
    }
    for (auto& [key, group] : groups)
    {
        std::sort(group.points.begin(), group.points.end(), [](const RankedPoint& left, const RankedPoint& right)
                  {
                      return left.rank == right.rank ? left.point->id < right.point->id : left.rank < right.rank;
                  });
    }

    const double                       spacingSquared = policy.normalSpacing * policy.normalSpacing;
    std::vector<const GatheringPoint*> selected;
    bool                               accepted = true;
    while (accepted)
    {
        accepted = false;
        for (auto& [key, group] : groups)
        {
            if (group.selected >= policy.normalGroupLimit)
            {
                continue;
            }
            while (group.next < group.points.size())
            {
                const GatheringPoint* point = group.points[group.next++].point;
                if (std::any_of(selected.begin(), selected.end(), [&](const GatheringPoint* other)
                                {
                                    return point->DistanceSquared(other->posX, other->posZ) < spacingSquared;
                                }))
                {
                    continue;
                }
                selected.push_back(point);
                ++group.selected;
                accepted = true;
                break;
            }
        }
    }

    std::vector<std::uint32_t> ids;
    ids.reserve(selected.size());
    for (const GatheringPoint* point : selected)
    {
        ids.push_back(point->id);
    }
    std::sort(ids.begin(), ids.end());
    return selections_.emplace(std::pair{ playerId, zoneId }, std::move(ids)).first->second;
}

void NormalNodeSelector::Remove(std::uint32_t playerId, std::uint32_t zoneId, std::uint32_t pointId)
{
    const auto found = selections_.find({ playerId, zoneId });
    if (found != selections_.end() && std::erase(found->second, pointId) != 0)
    {
        depleted_[{ playerId, zoneId }].push_back(pointId);
    }
}

std::optional<std::uint32_t> NormalNodeSelector::ReplacementFor(
    std::uint32_t playerId, std::uint32_t zoneId, const GatheringPoint& spent, const NodeSelectionPolicy& policy, std::span<const GatheringPoint* const> candidates) const
{
    const auto active  = Cached(playerId, zoneId);
    const auto history = depleted_.find({ playerId, zoneId });
    if (!active || history == depleted_.end() || spent.zoneId != zoneId || spent.guildlevePrivateOnly || spent.hidden || spent.requiresTruth ||
        std::find(history->second.begin(), history->second.end(), spent.id) == history->second.end())
    {
        return std::nullopt;
    }
    const GroupKey group{ spent.placeId, spent.grade, ClassIdValue<std::uint8_t>(spent.classId), NormalizeGatheringType(spent.gatheringType) };
    const auto     pointById = [&](std::uint32_t id) -> const GatheringPoint*
    {
        const auto found = std::find_if(candidates.begin(), candidates.end(), [id](const auto point)
                                        {
                                            return point && point->id == id;
                                        });
        return found == candidates.end() ? nullptr : *found;
    };
    const auto sameGroup = [&](const GatheringPoint& point)
    {
        return point.zoneId == zoneId && !point.guildlevePrivateOnly && !point.hidden && !point.requiresTruth &&
               GroupKey{ point.placeId, point.grade, ClassIdValue<std::uint8_t>(point.classId), NormalizeGatheringType(point.gatheringType) } == group;
    };
    std::uint32_t groupCount = 0;
    for (const auto id : *active)
    {
        if (const auto point = pointById(id); point && sameGroup(*point))
        {
            ++groupCount;
        }
    }
    if (groupCount >= policy.normalGroupLimit)
    {
        return std::nullopt;
    }
    const double spacingSquared = policy.normalSpacing * policy.normalSpacing;
    const auto   eligible       = [&](const GatheringPoint& point)
    {
        if (!sameGroup(point) || std::binary_search(active->begin(), active->end(), point.id) ||
            (policy.excludeJustDepleted && point.id == spent.id))
        {
            return false;
        }
        return std::none_of(active->begin(), active->end(), [&](const auto id)
                            {
                                const auto other = pointById(id);
                                return !other || point.DistanceSquared(other->posX, other->posZ) < spacingSquared;
                            });
    };
    // A replacement captures new ranking inputs once; recycling uses depletion order.
    const std::uint64_t      bucket = clock_() / policy.truthSelectionBucketSeconds;
    std::vector<RankedPoint> fresh;
    for (const auto point : candidates)
    {
        if (point && eligible(*point) &&
            std::find(history->second.begin(), history->second.end(), point->id) == history->second.end())
        {
            fresh.push_back({ point, Rank(seed_, playerId, zoneId, group, point->id, bucket) });
        }
    }
    std::sort(fresh.begin(), fresh.end(), [](const auto& left, const auto& right)
              {
                  return left.rank == right.rank ? left.point->id < right.point->id : left.rank < right.rank;
              });
    if (!fresh.empty())
    {
        return fresh.front().point->id;
    }
    const auto distinct = static_cast<std::size_t>(std::count_if(history->second.begin(), history->second.end(), [&](const auto id)
                                                                 {
                                                                     const auto point = pointById(id);
                                                                     return point && sameGroup(*point);
                                                                 }));
    if (distinct < policy.normalReuseDistinctMinimum)
    {
        return std::nullopt;
    }
    for (const auto id : history->second)
    {
        if (const auto point = pointById(id); point && eligible(*point))
        {
            return id;
        }
    }
    return std::nullopt;
}

bool NormalNodeSelector::ActivateReplacement(std::uint32_t playerId, std::uint32_t zoneId, std::uint32_t pointId)
{
    const auto found = selections_.find({ playerId, zoneId });
    if (found == selections_.end() || std::binary_search(found->second.begin(), found->second.end(), pointId))
    {
        return false;
    }
    found->second.insert(std::lower_bound(found->second.begin(), found->second.end(), pointId), pointId);
    std::erase(depleted_[{ playerId, zoneId }], pointId);
    return true;
}

TruthNodeSelector::TruthNodeSelector()
: TruthNodeSelector(newSeed(), utcSeconds)
{
}

TruthNodeSelector::TruthNodeSelector(std::uint64_t seed, Clock clock)
: seed_(seed)
, clock_(std::move(clock))
{
}

const std::vector<std::uint32_t>& TruthNodeSelector::Select(
    std::uint32_t playerId, std::uint32_t zoneId, std::string_view searchType, int maxGrade, bool exactGrade, const NodeSelectionPolicy& policy, std::span<const GatheringPoint* const> candidates)
{
    const std::string   poolType = GatheringPoolType(NormalizeGatheringType(searchType));
    const SearchKey     key{ playerId, zoneId, poolType, maxGrade, exactGrade };
    const std::uint64_t bucket = clock_() / policy.truthSelectionBucketSeconds;
    const auto          found  = selections_.find(key);
    if (found != selections_.end() && found->second.bucket == bucket)
    {
        return found->second.ids;
    }
    const auto               depleted = depleted_.find({ playerId, zoneId });
    std::vector<RankedPoint> ranked;
    for (const auto point : candidates)
    {
        if (!point || point->zoneId != zoneId || point->guildlevePrivateOnly || (!point->hidden && !point->requiresTruth) ||
            GatheringPoolType(NormalizeGatheringType(point->gatheringType)) != poolType || maxGrade < 1 ||
            (exactGrade ? point->grade != maxGrade : point->grade > maxGrade) ||
            (depleted != depleted_.end() && depleted->second.bucket == bucket &&
             std::binary_search(depleted->second.ids.begin(), depleted->second.ids.end(), point->id)))
        {
            continue;
        }
        const GroupKey filter{ 0U, static_cast<std::uint8_t>(maxGrade), static_cast<std::uint8_t>(exactGrade), poolType };
        ranked.push_back({ point, Rank(seed_, playerId, zoneId, filter, point->id, bucket) });
    }
    std::sort(ranked.begin(), ranked.end(), [](const auto& left, const auto& right)
              {
                  return left.rank == right.rank ? left.point->id < right.point->id : left.rank < right.rank;
              });
    const double                       spacingSquared = policy.truthMinerSpacing * policy.truthMinerSpacing;
    std::vector<const GatheringPoint*> selected;
    for (const auto& candidate : ranked)
    {
        if (selected.size() >= policy.truthCandidateLimit)
        {
            break;
        }
        if (poolType == "miner" && std::any_of(selected.begin(), selected.end(), [&](const auto other)
                                               {
                                                   return candidate.point->DistanceSquared(other->posX, other->posZ) < spacingSquared;
                                               }))
        {
            continue;
        }
        selected.push_back(candidate.point);
    }
    std::vector<std::uint32_t> ids;
    for (const auto point : selected)
    {
        ids.push_back(point->id);
    }
    std::sort(ids.begin(), ids.end());
    return selections_.insert_or_assign(key, BucketSelection{ bucket, std::move(ids) }).first->second.ids;
}

const std::optional<TruthRevealLease>& TruthNodeSelector::Reveal() const
{
    return reveal_;
}

bool TruthNodeSelector::IsRevealed(std::uint32_t playerId, std::uint32_t zoneId, std::uint32_t pointId) const
{
    return reveal_ && reveal_->playerId == playerId && reveal_->zoneId == zoneId &&
           reveal_->pointId == pointId && clock_() < reveal_->expiresAt;
}

void TruthNodeSelector::Publish(std::uint32_t playerId, std::uint32_t zoneId, std::uint32_t pointId, std::uint32_t actorId, const NodeSelectionPolicy& policy)
{
    const auto now = clock_();
    if (reveal_ && reveal_->playerId == playerId && reveal_->zoneId == zoneId &&
        reveal_->pointId == pointId && reveal_->actorId == actorId && now < reveal_->expiresAt)
    {
        return;
    }
    const auto expiresAt = now > std::numeric_limits<std::uint64_t>::max() - policy.truthRevealLeaseSeconds
                               ? std::numeric_limits<std::uint64_t>::max()
                               : now + policy.truthRevealLeaseSeconds;
    reveal_              = TruthRevealLease{ playerId, zoneId, pointId, actorId, expiresAt };
}

void TruthNodeSelector::Deplete(std::uint32_t playerId, std::uint32_t zoneId, std::uint32_t pointId, const NodeSelectionPolicy& policy)
{
    const auto bucket      = clock_() / policy.truthSelectionBucketSeconds;
    auto [entry, inserted] = depleted_.try_emplace(std::pair{ playerId, zoneId }, BucketSelection{ bucket, {} });
    auto& depleted         = entry->second;
    if (depleted.bucket != bucket)
    {
        depleted = BucketSelection{ bucket, {} };
    }
    if (!std::binary_search(depleted.ids.begin(), depleted.ids.end(), pointId))
    {
        depleted.ids.insert(std::lower_bound(depleted.ids.begin(), depleted.ids.end(), pointId), pointId);
    }
    for (auto& [key, selection] : selections_)
    {
        if (std::get<0>(key) == playerId && std::get<1>(key) == zoneId && selection.bucket == bucket)
        {
            std::erase(selection.ids, pointId);
        }
    }
    if (reveal_ && reveal_->playerId == playerId && reveal_->zoneId == zoneId && reveal_->pointId == pointId)
    {
        ClearReveal();
    }
}

void TruthNodeSelector::ClearReveal()
{
    reveal_.reset();
}

} // namespace bahamut::map::gathering
