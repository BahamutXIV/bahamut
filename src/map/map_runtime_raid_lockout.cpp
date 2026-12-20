#include "map_runtime.h"

#include "actor/character_persistence.h"
#include "map_runtime_internal.h"
#include "protocol/game/s2c/0x0193_set_control_state.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace bahamut::map
{

using runtime_detail::AppendUniqueActorId;

namespace
{

constexpr std::string_view kRaidDirectorPrefix = "InstanceRaid/";
// xivl-decomp:docs/net/s2c-0193-native-state.md: sub-ops 0x00..0x0f store the
// content retry timers, indexed as CharacterTimerSlot is.
constexpr std::size_t kContentTimerCount = 16;

std::optional<std::uint32_t> lockoutArgument(const lua::LuaHandleValue& value)
{
    const auto* number = std::get_if<double>(&value.value);
    if (number == nullptr || !std::isfinite(*number) || *number < 0 || *number > 4294967295.0 ||
        std::floor(*number) != *number)
    {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(*number);
}

} // namespace

void MapRuntime::PublishContentTimers(MapSession& session, const std::uint64_t nowSeconds)
{
    if (!session.character)
    {
        return;
    }
    for (std::size_t slot = 0; slot < kContentTimerCount; ++slot)
    {
        const std::uint64_t endpoint = session.character->timers.values[slot];
        if (endpoint <= nowSeconds)
        {
            continue;
        }
        if (auto timer = protocol::map::BuildSetControlStatePacket(session.ActorId(), static_cast<std::uint8_t>(slot), static_cast<std::uint32_t>(endpoint - nowSeconds), static_cast<std::uint32_t>(nowSeconds)))
        {
            AppendPendingSessionSends(session.sessionId, { *timer });
        }
    }
}

bool MapRuntime::SaveRaidLockout(
    const std::uint32_t        ownerId,
    const MapContentAreaState& area,
    const std::uint8_t         slot,
    const std::uint32_t        endpoint,
    const std::uint64_t        nowSeconds)
{
    // The owner and every member ever admitted, so leaving early or going
    // offline escapes no outcome.
    std::vector<std::uint32_t> lockedIds{ ownerId };
    for (const std::uint32_t characterId : area.admittedCharacterIds)
    {
        static_cast<void>(AppendUniqueActorId(lockedIds, characterId));
    }
    bool settled = true;
    for (const std::uint32_t characterId : lockedIds)
    {
        // The timer column survives relog and restart and needs no live session.
        if (!SaveCharacterContentTimer(characterId, static_cast<CharacterTimerSlot>(slot), endpoint).Succeeded())
        {
            settled = false;
            continue;
        }
        // The session copy gates the next entry.
        if (MapSession* holder = sessions_.FindSessionByCharacterId(characterId); holder != nullptr && holder->character)
        {
            std::uint32_t& value = holder->character->timers.values[slot];
            value                = std::max(value, endpoint);
            PublishContentTimers(*holder, nowSeconds);
        }
    }
    return settled;
}

std::optional<std::pair<std::uint8_t, std::uint32_t>> MapRuntime::SettleAbandonedRaid(
    const std::uint32_t        ownerId,
    const MapContentAreaState& area)
{
    if (area.isFinished || !area.abandonLockout)
    {
        return std::nullopt;
    }
    const std::uint64_t now      = behestClock_ ? behestClock_() : CurrentMillisecondsUtc() / 1000;
    const std::uint8_t  slot     = area.abandonLockout->timerSlot;
    const auto          endpoint = static_cast<std::uint32_t>(now + area.abandonLockout->seconds);
    static_cast<void>(SaveRaidLockout(ownerId, area, slot, endpoint, now));
    return std::pair{ slot, endpoint };
}

void MapRuntime::FinishAbandonedRaids(MapRuntimeResult& result, const MapSession& session)
{
    std::vector<std::uint32_t> areaIds;
    for (const MapContentAreaState& area : session.contentAreas)
    {
        if (area.ownerLeft && !area.isFinished && area.abandonLockout)
        {
            areaIds.push_back(area.contentAreaId);
        }
    }
    MapLuaRuntimeStatus status;
    status.sessionId = session.sessionId;
    for (const std::uint32_t areaId : areaIds)
    {
        const MapContentAreaState* area = FindContentArea(*sessions_.GetSession(status.sessionId), areaId);
        if (area == nullptr)
        {
            continue;
        }
        static_cast<void>(SettleAbandonedRaid(session.ActorId(), *area));
        // Nobody returns to an abandoned run, and left running it would settle again.
        MapLuaRuntimeAction finish;
        finish.contentAreaId = areaId;
        static_cast<void>(ApplyLuaContentAreaContentFinished(result, status, finish));
    }
}

std::optional<lua::LuaHandleValue> MapRuntime::HandleRaidLockoutMethod(
    MapSession&                                session,
    const std::string_view                     method,
    const std::span<const lua::LuaHandleValue> arguments,
    const std::uint64_t                        nowSeconds)
{
    using Value = lua::LuaHandleValue;
    // Only the owner's content hook arms or settles, for the newest raid it holds.
    const auto area = std::find_if(session.contentAreas.rbegin(), session.contentAreas.rend(), [](const MapContentAreaState& candidate)
                                   {
                                       return !candidate.isFinished && candidate.directorPath.rfind(kRaidDirectorPrefix, 0) == 0;
                                   });
    if (!session.character || area == session.contentAreas.rend() || arguments.size() != 2)
    {
        return Value(false);
    }
    const auto slot           = lockoutArgument(arguments[0]);
    const auto lockoutSeconds = lockoutArgument(arguments[1]);
    if (!slot || !lockoutSeconds || *slot >= kContentTimerCount || nowSeconds + *lockoutSeconds > 0xfffffffeULL)
    {
        return Value(false);
    }
    if (method == "armRaidLockout")
    {
        area->abandonLockout = MapContentAreaState::RaidLockout{ static_cast<std::uint8_t>(*slot), *lockoutSeconds };
        return Value(true);
    }
    area->abandonLockout.reset();
    const auto endpoint = static_cast<std::uint32_t>(nowSeconds + *lockoutSeconds);
    return Value(SaveRaidLockout(session.ActorId(), *area, static_cast<std::uint8_t>(*slot), endpoint, nowSeconds));
}

} // namespace bahamut::map
