#pragma once

#include "environment/eorzea_time.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

namespace bahamut::map
{

struct AmbientSpawnConditions
{
    std::uint8_t  startHour = 0;
    std::uint8_t  endHour   = 0;
    std::uint16_t weather   = 0;
};

[[nodiscard]] bool IsAmbientSpawnTimeEligible(
    const AmbientSpawnConditions& conditions,
    const EorzeaTime&             time) noexcept;

[[nodiscard]] bool IsAmbientSpawnEligible(
    const AmbientSpawnConditions& conditions,
    const EorzeaTime&             time,
    std::uint16_t                 weather) noexcept;

// Schedules spawn deadlines only; it does not own spawn slots or perform
// spawning.
class SpawnHandler final
{
public:
    bool ScheduleRespawn(
        std::uint32_t sourceId,
        std::uint64_t nowMillis,
        std::uint32_t delaySeconds,
        std::uint64_t registrationGeneration);
    bool ScheduleSlotRespawn(
        std::string_view slotKey,
        std::uint64_t    nowMillis,
        std::uint32_t    delaySeconds,
        std::uint64_t    registrationGeneration);
    void CancelRespawn(std::uint32_t sourceId) noexcept;
    void CancelSlotRespawn(std::string_view slotKey) noexcept;
    void Clear() noexcept;

    [[nodiscard]] bool RespawnPending(std::uint32_t sourceId) const noexcept;
    [[nodiscard]] bool RespawnReady(
        std::uint32_t sourceId,
        std::uint64_t nowMillis,
        std::uint64_t registrationGeneration) const noexcept;
    [[nodiscard]] bool SlotRespawnPending(std::string_view slotKey) const noexcept;
    [[nodiscard]] bool SlotRespawnReady(
        std::string_view slotKey,
        std::uint64_t    nowMillis,
        std::uint64_t    registrationGeneration) const noexcept;

private:
    struct PendingSpawnTimer
    {
        bool Arm(
            std::uint64_t nowMillis,
            std::uint32_t delaySeconds,
            std::uint64_t registrationGeneration) noexcept;
        void Cancel() noexcept;

        [[nodiscard]] bool Pending() const noexcept;
        [[nodiscard]] bool Ready(
            std::uint64_t nowMillis,
            std::uint64_t registrationGeneration) const noexcept;

        std::uint64_t dueMillis_              = 0;
        std::uint64_t registrationGeneration_ = 0;
    };

    std::unordered_map<std::uint32_t, PendingSpawnTimer> pendingRespawns_;
    std::unordered_map<std::string, PendingSpawnTimer>   pendingSlotRespawns_;
};

} // namespace bahamut::map
