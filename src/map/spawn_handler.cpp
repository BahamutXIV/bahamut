#include "spawn_handler.h"

#include <limits>

namespace bahamut::map
{

bool IsAmbientSpawnTimeEligible(
    const AmbientSpawnConditions& conditions,
    const EorzeaTime&             time) noexcept
{
    if (conditions.startHour > 23U || conditions.endHour > 23U)
    {
        return false;
    }

    if (conditions.startHour == conditions.endHour)
    {
        return true;
    }

    if (conditions.startHour < conditions.endHour)
    {
        return time.hour >= conditions.startHour && time.hour < conditions.endHour;
    }

    return time.hour >= conditions.startHour || time.hour < conditions.endHour;
}

bool IsAmbientSpawnEligible(
    const AmbientSpawnConditions& conditions,
    const EorzeaTime&             time,
    const std::uint16_t           weather) noexcept
{
    return IsAmbientSpawnTimeEligible(conditions, time) &&
           (conditions.weather == 0U || conditions.weather == weather);
}

bool SpawnHandler::PendingSpawnTimer::Arm(
    const std::uint64_t nowMillis,
    const std::uint32_t delaySeconds,
    const std::uint64_t registrationGeneration) noexcept
{
    constexpr std::uint64_t kMillisPerSecond = 1000U;
    const std::uint64_t     delayMillis =
        static_cast<std::uint64_t>(delaySeconds) * kMillisPerSecond;
    dueMillis_              = delayMillis > std::numeric_limits<std::uint64_t>::max() - nowMillis
                                  ? std::numeric_limits<std::uint64_t>::max()
                                  : nowMillis + delayMillis;
    registrationGeneration_ = registrationGeneration;
    return true;
}

void SpawnHandler::PendingSpawnTimer::Cancel() noexcept
{
    dueMillis_              = 0;
    registrationGeneration_ = 0;
}

bool SpawnHandler::PendingSpawnTimer::Pending() const noexcept
{
    return registrationGeneration_ != 0U;
}

bool SpawnHandler::PendingSpawnTimer::Ready(
    const std::uint64_t nowMillis,
    const std::uint64_t registrationGeneration) const noexcept
{
    return Pending() && registrationGeneration_ == registrationGeneration &&
           nowMillis >= dueMillis_;
}

bool SpawnHandler::ScheduleRespawn(
    const std::uint32_t sourceId,
    const std::uint64_t nowMillis,
    const std::uint32_t delaySeconds,
    const std::uint64_t registrationGeneration)
{
    if (sourceId == 0U)
    {
        return false;
    }
    if (delaySeconds == 0U || registrationGeneration == 0U)
    {
        CancelRespawn(sourceId);
        return false;
    }
    return pendingRespawns_[sourceId].Arm(
        nowMillis,
        delaySeconds,
        registrationGeneration);
}

bool SpawnHandler::ScheduleSlotRespawn(
    const std::string_view slotKey,
    const std::uint64_t    nowMillis,
    const std::uint32_t    delaySeconds,
    const std::uint64_t    registrationGeneration)
{
    if (slotKey.empty())
    {
        return false;
    }
    if (delaySeconds == 0U || registrationGeneration == 0U)
    {
        CancelSlotRespawn(slotKey);
        return false;
    }
    return pendingSlotRespawns_[std::string(slotKey)].Arm(
        nowMillis,
        delaySeconds,
        registrationGeneration);
}

void SpawnHandler::CancelRespawn(const std::uint32_t sourceId) noexcept
{
    const auto found = pendingRespawns_.find(sourceId);
    if (found == pendingRespawns_.end())
    {
        return;
    }
    found->second.Cancel();
    pendingRespawns_.erase(found);
}

void SpawnHandler::CancelSlotRespawn(const std::string_view slotKey) noexcept
{
    const auto found = pendingSlotRespawns_.find(std::string(slotKey));
    if (found == pendingSlotRespawns_.end())
    {
        return;
    }
    found->second.Cancel();
    pendingSlotRespawns_.erase(found);
}

void SpawnHandler::Clear() noexcept
{
    pendingRespawns_.clear();
    pendingSlotRespawns_.clear();
}

bool SpawnHandler::RespawnPending(const std::uint32_t sourceId) const noexcept
{
    const auto found = pendingRespawns_.find(sourceId);
    return found != pendingRespawns_.end() && found->second.Pending();
}

bool SpawnHandler::RespawnReady(
    const std::uint32_t sourceId,
    const std::uint64_t nowMillis,
    const std::uint64_t registrationGeneration) const noexcept
{
    const auto found = pendingRespawns_.find(sourceId);
    return found != pendingRespawns_.end() &&
           found->second.Ready(nowMillis, registrationGeneration);
}

bool SpawnHandler::SlotRespawnPending(const std::string_view slotKey) const noexcept
{
    const auto found = pendingSlotRespawns_.find(std::string(slotKey));
    return found != pendingSlotRespawns_.end() && found->second.Pending();
}

bool SpawnHandler::SlotRespawnReady(
    const std::string_view slotKey,
    const std::uint64_t    nowMillis,
    const std::uint64_t    registrationGeneration) const noexcept
{
    const auto found = pendingSlotRespawns_.find(std::string(slotKey));
    return found != pendingSlotRespawns_.end() &&
           found->second.Ready(nowMillis, registrationGeneration);
}

} // namespace bahamut::map
