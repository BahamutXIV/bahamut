#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

// Event fields snapshot server ownership at ingress, not a wire invocation token.
struct MapSceneNotice
{
    std::optional<std::uint32_t> selector;
    std::string                  sceneName;
    std::vector<std::uint8_t>    operands;
    std::uint64_t                serial                 = 0;
    std::uint64_t                registrationGeneration = 0;
    std::uint32_t                eventOwner             = 0;
    std::uint8_t                 eventType              = 0;
    std::string                  eventName;
};

enum class MapCoroutineWaitKind
{
    Event,
    Signal,
    Time
};

[[nodiscard]] inline std::string_view CoroutineWaitKindName(MapCoroutineWaitKind kind)
{
    switch (kind)
    {
        case MapCoroutineWaitKind::Event:
            return "Event";
        case MapCoroutineWaitKind::Signal:
            return "Signal";
        case MapCoroutineWaitKind::Time:
            return "Time";
    }

    return "Unknown";
}

// Which of a session's park slots a wait lives in.
enum class MapCoroutineWaitSlot
{
    Foreground,
    Background,
    // A time wait that parks while a signal waiter holds the background slot.
    Timed
};

struct MapEventCoroutineWait
{
    struct EventStart
    {
        std::uint32_t eventOwner = 0;
        std::uint8_t  eventType  = 0;
        std::string   eventName;
    };

    std::uint64_t        coroutineId = 0;
    std::uint32_t        actorId     = 0;
    std::uint32_t        eventOwner  = 0;
    std::uint8_t         eventType   = 0;
    std::string          eventName;
    MapCoroutineWaitKind waitKind = MapCoroutineWaitKind::Event;
    std::string          signalName;
    std::string          alternateSignalName;
    // Numeric payload deferred with this exact waiter while a foreground
    // event owns the client event channel.
    std::optional<double> pendingSignalNumber;
    double                waitSeconds       = 0.0;
    std::uint32_t         eventTriggerActor = 0;
    std::uint32_t         eventServerCodes  = 0;
    std::uint32_t         eventUnknown      = 0;
    // The parked event's start arguments, restored when an unrelated event start is ended.
    std::vector<std::uint8_t> eventLuaParams;
    // Zero until the tick loop first observes a time-based wait.
    std::uint64_t parkedAtMillis = 0;
    // Kick waits accept their requested EventStart. Delegates await EventUpdate.
    std::optional<EventStart> expectedEventStart;
    // The content instance the owner stood in when this wait parked, zero
    // outside content. A late end of that instance clears the wait.
    std::uint64_t contentInstanceId = 0;
    // The Director whose paced Guildleve start this wait is, zero for any other wait.
    std::uint32_t pacedGuildleveDirectorActorId = 0;
};

} // namespace bahamut::map
