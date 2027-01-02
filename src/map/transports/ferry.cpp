#include "ferry.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace bahamut::map
{
namespace
{

bool validSchedule(const FerrySchedule& schedule)
{
    return schedule.cycleSeconds != 0 && schedule.departureSecond < schedule.cycleSeconds &&
           schedule.boardingCutoffSeconds < schedule.cycleSeconds && schedule.voyageSeconds != 0 &&
           schedule.voyageSeconds < schedule.cycleSeconds && schedule.arrivalNoticeSeconds < schedule.voyageSeconds &&
           schedule.departureSceneTimeoutSeconds != 0 && schedule.arrivalFadeTimeoutSeconds != 0;
}

bool finitePosition(const CharacterPosition& position)
{
    return std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z) &&
           std::isfinite(position.rotation);
}

// The start of the cycle that holds a departure at or before nowSeconds.
std::int64_t latestDeparture(const FerrySchedule& schedule, const std::int64_t nowSeconds)
{
    const std::int64_t cycle   = schedule.cycleSeconds;
    const std::int64_t shifted = nowSeconds - schedule.departureSecond;
    std::int64_t       index   = shifted / cycle;
    if (shifted % cycle < 0)
    {
        --index;
    }
    return index * cycle + schedule.departureSecond;
}

} // namespace

FerryCatalog::FerryCatalog(
    FerrySchedule                     schedule,
    FerryTextIds                      text,
    std::uint32_t                     steersmanActorClassId,
    std::uint32_t                     deckZoneId,
    std::vector<FerryRoute>           routes,
    std::vector<FerryVisualPlacement> visualPlacements)
: schedule_(schedule)
, text_(text)
, steersmanActorClassId_(steersmanActorClassId)
, deckZoneId_(deckZoneId)
, routes_(std::move(routes))
, visualPlacements_(std::move(visualPlacements))
{
    std::sort(routes_.begin(), routes_.end(), [](const auto& left, const auto& right)
              {
                  return left.attendantActorClassId < right.attendantActorClassId;
              });
}

bool FerryCatalog::Valid() const
{
    if (!validSchedule(schedule_) || text_.castingOff == 0 || text_.arrivingLimsa == 0 ||
        text_.arrivingVesperBay == 0 || steersmanActorClassId_ == 0 || deckZoneId_ == 0 || routes_.size() != 2)
    {
        return false;
    }
    // The deck half is chosen by the side of the centre line, so the two ships must differ in sign.
    if ((routes_[0].deck.z < 0) == (routes_[1].deck.z < 0))
    {
        return false;
    }
    for (std::size_t index = 0; index < routes_.size(); ++index)
    {
        const FerryRoute& route = routes_[index];
        if (route.attendantActorClassId == 0 || route.originZoneId == 0 || route.destinationZoneId == 0 ||
            route.originZoneId == route.destinationZoneId || route.originZoneId == deckZoneId_ ||
            route.destinationZoneId == deckZoneId_ || route.departureScene.empty() || route.arrivalTextId == 0 ||
            !finitePosition(route.waiting) || !finitePosition(route.deck) || !finitePosition(route.landing) ||
            (index != 0 && routes_[index - 1].attendantActorClassId == route.attendantActorClassId))
        {
            return false;
        }
    }
    for (std::size_t index = 0; index < visualPlacements_.size(); ++index)
    {
        const auto& placement = visualPlacements_[index];
        if (placement.uniqueId.empty() ||
            (placement.role != FerryVisualRole::DockPort &&
             placement.role != FerryVisualRole::DepartureCoast &&
             placement.role != FerryVisualRole::ArrivalCoast) ||
            std::any_of(visualPlacements_.begin(), visualPlacements_.begin() + index, [&placement](const FerryVisualPlacement& other)
                        {
                            return other.uniqueId == placement.uniqueId;
                        }))
        {
            return false;
        }
    }
    return true;
}

const FerrySchedule& FerryCatalog::Schedule() const noexcept
{
    return schedule_;
}

const FerryTextIds& FerryCatalog::Text() const noexcept
{
    return text_;
}

std::uint32_t FerryCatalog::SteersmanActorClassId() const noexcept
{
    return steersmanActorClassId_;
}

std::uint32_t FerryCatalog::DeckZoneId() const noexcept
{
    return deckZoneId_;
}

std::span<const FerryRoute> FerryCatalog::Routes() const noexcept
{
    return routes_;
}

const FerryRoute* FerryCatalog::Route(const std::uint32_t attendantActorClassId) const
{
    const auto found = std::find_if(routes_.begin(), routes_.end(), [attendantActorClassId](const FerryRoute& route)
                                    {
                                        return route.attendantActorClassId == attendantActorClassId;
                                    });
    return found == routes_.end() ? nullptr : &*found;
}

bool FerryCatalog::IsVisualPlacement(const std::string_view uniqueId) const
{
    return VisualRole(uniqueId).has_value();
}

std::optional<FerryVisualRole> FerryCatalog::VisualRole(const std::string_view uniqueId) const
{
    const auto found = std::find_if(visualPlacements_.begin(), visualPlacements_.end(), [uniqueId](const FerryVisualPlacement& placement)
                                    {
                                        return placement.uniqueId == uniqueId;
                                    });
    return found == visualPlacements_.end() ? std::nullopt : std::optional{ found->role };
}

// xivl-decomp:docs/resource/ferry-door-schedulers.md, "Scripted map-object selectors".
std::int64_t FerryVisualWindow(const FerryVisualRole role, const std::int64_t seconds)
{
    constexpr std::int64_t cycle    = 600;
    const std::int64_t     boundary = role == FerryVisualRole::DockPort ? 300 : role == FerryVisualRole::DepartureCoast ? 240
                                                                                                                        : 360;
    return (seconds / cycle) * 2 + (seconds % cycle >= boundary ? 1 : 0);
}

const FerryRoute* FerryCatalog::RouteForDeckSide(const double z) const
{
    const auto found = std::find_if(routes_.begin(), routes_.end(), [z](const FerryRoute& route)
                                    {
                                        return (route.deck.z < 0) == (z < 0);
                                    });
    return found == routes_.end() ? nullptr : &*found;
}

std::optional<std::int64_t> NextFerryDeparture(const FerrySchedule& schedule, const std::int64_t nowSeconds)
{
    if (!validSchedule(schedule))
    {
        return std::nullopt;
    }
    std::int64_t departure = latestDeparture(schedule, nowSeconds) + schedule.cycleSeconds;
    if (departure - nowSeconds < static_cast<std::int64_t>(schedule.boardingCutoffSeconds))
    {
        departure += schedule.cycleSeconds;
    }
    return departure;
}

std::optional<std::int64_t> CurrentFerryArrival(const FerrySchedule& schedule, const std::int64_t nowSeconds)
{
    if (!validSchedule(schedule))
    {
        return std::nullopt;
    }
    const std::int64_t arrival = latestDeparture(schedule, nowSeconds) + schedule.voyageSeconds;
    return arrival > nowSeconds ? std::optional(arrival) : std::nullopt;
}

} // namespace bahamut::map
