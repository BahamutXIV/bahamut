#pragma once

#include "ipc_structs.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::test
{

class TestApplication;

struct ClientSendView
{
    std::uint16_t             opcode   = 0;
    std::uint32_t             sourceId = 0;
    std::uint32_t             targetId = 0;
    std::vector<std::uint8_t> payload;
};

struct EventCallResult
{
    bool                        succeeded = false;
    std::string                 errorName;
    std::vector<ClientSendView> clientSends;
    std::vector<ClientSendView> zoneInClientSends;
};

struct LoginResult
{
    bool                        succeeded = false;
    std::string                 errorName;
    std::size_t                 bytesRead = 0;
    std::vector<ClientSendView> zoneInClientSends;
};

class TestPlayer
{
public:
    TestPlayer(TestApplication& application, std::uint32_t sessionId);

    [[nodiscard]] std::uint32_t SessionId() const
    {
        return sessionId_;
    }

    [[nodiscard]] LoginResult Login(const bahamut::ipc::AdmissionStatus& admissionStatus = {});
    [[nodiscard]] LoginResult FinishLogin();

    // trailingPadding follows the message NUL to model stale wire bytes.
    [[nodiscard]] EventCallResult SendChat(
        const std::string& message,
        const std::string& trailingPadding = {});

    [[nodiscard]] EventCallResult StartEvent(
        std::uint32_t                    triggerActorId,
        const std::string&               eventName,
        std::uint8_t                     eventType,
        std::uint32_t                    ownerActorId = 0,
        const std::vector<std::uint8_t>& luaParams    = {});

    // An unspecified type echoes the session's open event type, as the client does.
    [[nodiscard]] EventCallResult UpdateEvent(
        std::uint32_t                    triggerActorId = 0,
        std::optional<std::uint8_t>      eventType      = std::nullopt,
        const std::vector<std::uint8_t>& luaParams      = {});

    [[nodiscard]] bool          HasQuest(std::uint32_t questId) const;
    [[nodiscard]] std::uint32_t QuestPhase(std::uint32_t questId) const;
    [[nodiscard]] bool          QuestFlag(std::uint32_t questId, std::uint8_t bit) const;
    [[nodiscard]] std::uint32_t QuestCounter(
        std::uint32_t questId, std::uint8_t index) const;
    [[nodiscard]] std::int32_t QuestEnpcFlag(
        std::uint32_t questId, std::uint32_t actorClassId, std::string_view uniqueId = {}) const;
    [[nodiscard]] std::uint32_t CurrentZoneId() const;
    [[nodiscard]] bool          GotoZone(std::uint32_t zoneId);
    [[nodiscard]] bool          GotoZone(std::uint32_t zoneId, double x, double y, double z);
    [[nodiscard]] std::uint32_t CurrentPrivateAreaType() const;
    [[nodiscard]] std::string   CurrentPrivateAreaName() const;
    void                        SetContentGroupId(std::uint64_t value);
    // Bypasses packet dispatch to seed current-event state.
    void SeedCurrentEvent(
        std::uint32_t      ownerActorId,
        const std::string& eventName,
        std::uint8_t       eventType);
    void SeedStreamedActor(std::uint32_t actorId);

    [[nodiscard]] EventCallResult KickEvent(
        std::uint32_t                    ownerActorId,
        const std::string&               eventName,
        std::uint8_t                     eventType,
        const std::vector<std::uint8_t>& luaParams = {});

    [[nodiscard]] EventCallResult RunCurrentEventFunction(
        const std::string&               functionName,
        const std::vector<std::uint8_t>& luaParams = {});

    [[nodiscard]] EventCallResult AddStatusEffect(
        std::uint32_t storageStatusId,
        std::uint64_t magnitude,
        std::uint32_t durationSeconds,
        std::uint32_t tickIntervalSeconds,
        std::uint8_t  tier);

    [[nodiscard]] EventCallResult AdvanceStatusEffectTick(std::uint64_t deltaMs);

    [[nodiscard]] EventCallResult Engage(std::uint32_t targetActorId);
    [[nodiscard]] EventCallResult Disengage();
    [[nodiscard]] EventCallResult AdvanceActionTick(std::uint64_t deltaMs);

    std::uint32_t SeedDirector(const std::string& scriptPath);
    // Resolves a director the scripts already created, so a case can drive
    // the real one instead of seeding a stand-in beside it.
    [[nodiscard]] std::uint32_t   FindDirector(const std::string& scriptPath) const;
    std::uint32_t                 SeedContentArea(std::uint32_t      directorActorId,
                                                  const std::string& areaName);
    [[nodiscard]] EventCallResult DriveSignal(const std::string& signalName);
    [[nodiscard]] EventCallResult AdvanceEventTime(double elapsedSeconds);
    [[nodiscard]] EventCallResult AddTp(std::int32_t delta);
    [[nodiscard]] std::string     CoroutineWaitSignal() const;

    void                          TickEventCoroutines(std::uint64_t deltaMs);
    void                          TickContentUpdate();
    [[nodiscard]] bool            HasPendingSessionSends() const;
    [[nodiscard]] EventCallResult DrainPendingSessionSends();
    [[nodiscard]] double          CoroutineWaitTime() const;
    // The client's ZoneInComplete, which releases a warped content area's update gate.
    [[nodiscard]] EventCallResult CompleteZoneIn();

    void RegisterBattleCommand(
        std::uint32_t      commandId,
        std::uint8_t       commandType,
        const std::string& scriptName,
        std::uint16_t      basePotency = 0,
        std::uint16_t      mainTarget  = 0);
    [[nodiscard]] EventCallResult CastBattleCommand(
        std::uint16_t commandId,
        std::uint32_t targetActorId);
    [[nodiscard]] std::uint32_t   Tp() const;
    void                          SetTp(std::uint16_t value);
    void                          SeedCurrentTarget(std::uint32_t actorId);
    void                          SeedCharVar(const std::string& name, std::int32_t value);
    [[nodiscard]] std::int32_t    GetCharVar(const std::string& name) const;
    [[nodiscard]] std::uint32_t   ItemCount(std::uint16_t packageId, std::uint32_t itemId) const;
    [[nodiscard]] std::uint8_t    GetSNpcSkin() const;
    [[nodiscard]] std::uint8_t    GetSNpcPersonality() const;
    [[nodiscard]] std::string     GetSNpcNickname() const;
    void                          SeedLocalVar(const std::string& name, std::uint32_t value);
    [[nodiscard]] EventCallResult AdvanceWorldTick(std::uint64_t deltaMs);

    void InstallRegionWeatherPools(
        const std::vector<std::pair<std::uint16_t, std::vector<std::uint16_t>>>& pools);

    [[nodiscard]] std::uint32_t Hp() const;
    [[nodiscard]] std::uint32_t HpMax() const;
    [[nodiscard]] std::uint32_t Mp() const;
    void                        SetHp(std::uint32_t value);
    [[nodiscard]] float         SpeedMultiplier() const;

    [[nodiscard]] std::string     LifeState() const;
    [[nodiscard]] std::uint32_t   DeathTimerMs() const;
    [[nodiscard]] EventCallResult AdvancePlayerKOTick(std::uint64_t deltaMs);
    [[nodiscard]] EventCallResult Revive();
    // A killing blow through the production damage path, the way a mob's swing knocks out.
    [[nodiscard]] EventCallResult KnockOut();
    // Seeds an attuned home point so the main-menu Return has a destination.
    void SeedHomePoint(std::uint32_t aetheryteId);

private:
    TestApplication& application_;
    std::uint32_t    sessionId_;
    std::uint64_t    testClockMs_ = 0;
};

} // namespace bahamut::test
