#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include "actor/quest_broadcast.h"
#include "actor/quest_enpc_registry.h"
#include "actor/script/script_actor_lookup.h"
#include "harness/require.h"
#include "lua/lua_command.h"
#include "lua/lua_runtime.h"
#include "session_lifecycle.h"

namespace
{

TEST_CASE("Lua command queue drains commands in push order", "[map][lua-command]")
{
    bahamut::map::LuaCommandQueue queue;
    queue.Push(bahamut::map::LuaCommandQuestSetEnpc{ 1001, 110001, 9001, 2, true, false, true });
    queue.Push(bahamut::map::LuaCommandQuestUpdateEnpcs{ 1001, 110001 });
    queue.Push(bahamut::map::LuaCommandQuestOnNotice{ 1001, 110001 });

    BAHAMUT_REQUIRE(queue.Size() == 3, "queue should hold 3 commands before drain");

    std::vector<bahamut::map::LuaCommand> drained = queue.Drain();

    BAHAMUT_REQUIRE(drained.size() == 3, "drain should return 3 commands");
    BAHAMUT_REQUIRE(queue.Empty(), "queue should empty after drain");

    const auto* setEnpc = std::get_if<bahamut::map::LuaCommandQuestSetEnpc>(&drained[0]);
    const auto* update  = std::get_if<bahamut::map::LuaCommandQuestUpdateEnpcs>(&drained[1]);
    const auto* notice  = std::get_if<bahamut::map::LuaCommandQuestOnNotice>(&drained[2]);

    BAHAMUT_REQUIRE((setEnpc != nullptr && setEnpc->actorClassId == 9001 && setEnpc->isPushEnabled), "first drained command should be SetEnpc with preserved fields");
    BAHAMUT_REQUIRE((update != nullptr && update->questId == 110001), "second drained command should be UpdateEnpcs");
    BAHAMUT_REQUIRE((notice != nullptr && notice->questId == 110001), "third drained command should be onNotice");
}

TEST_CASE("Lua command drain and apply empties the queue with a stub apply", "[map][lua-command]")
{
    bahamut::map::LuaCommandQueue queue;
    queue.Push(bahamut::map::LuaCommandQuestUpdateEnpcs{ 42, 110005 });
    queue.Push(bahamut::map::LuaCommandQuestOnNotice{ 42, 110005 });

    bahamut::map::LuaCommandApplyContext context;
    bahamut::map::DrainAndApplyLuaCommands(queue, context);

    BAHAMUT_REQUIRE(queue.Empty(), "drain-and-apply should empty the queue even when apply is a stub");
}

TEST_CASE("Lua command finds a content actor by unique id across slots", "[map][lua-command]")
{
    bahamut::map::MapSession          session;
    bahamut::map::MapContentAreaState area;

    bahamut::map::MapContentActorState lonsygg;
    lonsygg.actorId      = bahamut::map::MakeNpcActorId(155, 3);
    lonsygg.actorClassId = 1000951;
    lonsygg.uniqueId     = "Lonsygg";

    bahamut::map::MapContentActorState farrimond;
    farrimond.actorId      = bahamut::map::MakeNpcActorId(155, 5);
    farrimond.actorClassId = 1000017;
    farrimond.uniqueId     = "Farrimond";

    area.spawnedActors.push_back(lonsygg);
    area.spawnedActors.push_back(farrimond);
    session.contentAreas.push_back(std::move(area));

    const bahamut::map::MapContentActorState* found =
        bahamut::map::FindContentActorByUniqueId(session, "Farrimond");
    const bahamut::map::MapContentActorState* missing =
        bahamut::map::FindContentActorByUniqueId(session, "nobody");
    const bahamut::map::MapContentActorState* empty =
        bahamut::map::FindContentActorByUniqueId(session, "");

    BAHAMUT_REQUIRE((found != nullptr && found->actorId == bahamut::map::MakeNpcActorId(155, 5)), "should resolve farrimond to its live actorId regardless of slot order");
    BAHAMUT_REQUIRE(missing == nullptr, "an unspawned uniqueId should resolve to nullptr");
    BAHAMUT_REQUIRE(empty == nullptr, "an empty uniqueId should resolve to nullptr");
}

TEST_CASE("SetEnpc resolves the instance actor by unique id and skips a separate alias row", "[map][lua-command]")
{
    bahamut::map::QuestEnpcRegistry      registry;
    bahamut::map::QuestEnpcRegistryEntry entry;
    entry.actorClassId = 1000017;
    entry.actorId      = 0;
    entry.uniqueId     = "Farrimond";
    entry.flagGraphic  = bahamut::map::QuestFlagGraphic::Map;
    entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
    registry.Register(entry);

    auto makeSession = [](bool spawnFarrimond)
    {
        bahamut::map::MapSession session;
        bahamut::map::Quest      quest;
        quest.questId = 110005;
        quest.actorId = bahamut::map::QuestActorIdFromId(110005);
        session.activeQuests.emplace(110005, std::move(quest));
        if (spawnFarrimond)
        {
            bahamut::map::MapContentAreaState  area;
            bahamut::map::MapContentActorState farrimond;
            farrimond.actorId      = bahamut::map::MakeNpcActorId(155, 5);
            farrimond.actorClassId = 1000017;
            farrimond.uniqueId     = "Farrimond";
            area.spawnedActors.push_back(farrimond);
            session.contentAreas.push_back(std::move(area));
        }
        return session;
    };

    bahamut::map::MapSession             present = makeSession(true);
    bahamut::map::LuaCommandApplyContext presentCtx;
    presentCtx.session      = &present;
    presentCtx.enpcRegistry = &registry;
    bahamut::map::LuaCommandQueue presentQueue;
    presentQueue.Push(bahamut::map::LuaCommandQuestSetEnpc{
        0x100, 110005, 1000017, 1, true, false, false });
    bahamut::map::DrainAndApplyLuaCommands(presentQueue, presentCtx);
    BAHAMUT_REQUIRE((present.pendingClientSends.empty() && present.activeQuests.at(110005).state.HasEnpc(1000017)), "pre-acknowledgement SetEnpc should derive state without publishing to an unready client");
    present.zoneInComplete = true;
    presentQueue.Push(bahamut::map::LuaCommandQuestSetEnpc{
        0x100, 110005, 1000017, 1, true, false, false });
    bahamut::map::DrainAndApplyLuaCommands(presentQueue, presentCtx);

    bahamut::map::MapSession             absent = makeSession(false);
    bahamut::map::LuaCommandApplyContext absentCtx;
    absent.zoneInComplete  = true;
    absentCtx.session      = &absent;
    absentCtx.enpcRegistry = &registry;
    bahamut::map::LuaCommandQueue absentQueue;
    absentQueue.Push(bahamut::map::LuaCommandQuestSetEnpc{
        0x100, 110005, 1000017, 1, true, false, false });
    bahamut::map::DrainAndApplyLuaCommands(absentQueue, absentCtx);

    BAHAMUT_REQUIRE(!present.pendingClientSends.empty(), "SetEnpc should broadcast when the instance actor is spawned");
    BAHAMUT_REQUIRE(absent.pendingClientSends.empty(), "SetEnpc should be a no-op when the instance actor is absent "
                                                       "(no static actorId to fall back to)");
}

// A class-wide row must not overwrite an actor whose alias has its own row.
void TestClassWideSetEnpcSkipsOwnedAlias(
    bahamut::map::MapSession&              session,
    const bahamut::map::QuestEnpcRegistry& registry,
    std::uint32_t                          fenceId,
    std::uint32_t                          stairsId)
{
    session.pendingClientSends.clear();
    bahamut::map::LuaCommandApplyContext ctx;
    ctx.session      = &session;
    ctx.enpcRegistry = &registry;
    bahamut::map::LuaCommandQueue queue;
    queue.Push(bahamut::map::LuaCommandQuestSetEnpc{
        0x100, 110300, 1090008, 2, true, false, false });
    bahamut::map::DrainAndApplyLuaCommands(queue, ctx);

    bool touchedStairs = false;
    bool touchedFence  = false;
    for (const auto& packet : session.pendingClientSends)
    {
        touchedStairs = touchedStairs || packet.header.sourceId == stairsId;
        touchedFence  = touchedFence || packet.header.sourceId == fenceId;
    }
    const bahamut::map::QuestState& state = session.activeQuests.at(110300).state;
    BAHAMUT_REQUIRE((touchedFence && !touchedStairs), "a class-wide SetEnpc should skip the alias that holds its own row");
    BAHAMUT_REQUIRE((state.FindEnpcForActor(1090008, "Fsh306_Stairs") != nullptr && state.FindEnpcForActor(1090008, "Fsh306_Stairs")->uniqueId == "Fsh306_Stairs"), "the alias row should stay effective for its actor");
}

TEST_CASE("An alias SetEnpc publishes only to that alias actor", "[map][lua-command]")
{
    bahamut::map::QuestEnpcRegistry      registry;
    bahamut::map::QuestEnpcRegistryEntry entry;
    entry.actorClassId = 1090008;
    entry.actorId      = 0;
    entry.uniqueId     = "Arc200_Fence";
    entry.altUniqueIds = { "Fsh306_Stairs" };
    entry.flagGraphic  = bahamut::map::QuestFlagGraphic::Map;
    registry.Register(entry);

    const std::uint32_t fenceId  = bahamut::map::MakeNpcActorId(155, 7);
    const std::uint32_t stairsId = bahamut::map::MakeNpcActorId(155, 8);

    bahamut::map::MapSession session;
    session.zoneInComplete = true;
    bahamut::map::Quest quest;
    quest.questId = 110300;
    quest.actorId = bahamut::map::QuestActorIdFromId(110300);
    session.activeQuests.emplace(110300, std::move(quest));
    bahamut::map::MapContentAreaState  area;
    bahamut::map::MapContentActorState fence;
    fence.actorId      = fenceId;
    fence.actorClassId = 1090008;
    fence.uniqueId     = "Arc200_Fence";
    area.spawnedActors.push_back(fence);
    bahamut::map::MapContentActorState stairs;
    stairs.actorId      = stairsId;
    stairs.actorClassId = 1090008;
    stairs.uniqueId     = "Fsh306_Stairs";
    area.spawnedActors.push_back(stairs);
    session.contentAreas.push_back(std::move(area));

    bahamut::map::LuaCommandApplyContext ctx;
    ctx.session      = &session;
    ctx.enpcRegistry = &registry;
    bahamut::map::LuaCommandQueue queue;
    queue.Push(bahamut::map::LuaCommandQuestSetEnpc{
        0x100, 110300, 1090008, 1, false, true, false, "Fsh306_Stairs" });
    queue.Push(bahamut::map::LuaCommandQuestSetEnpc{
        0x100, 110300, 1090008, 1, false, true, false, "Unknown_Alias" });
    bahamut::map::DrainAndApplyLuaCommands(queue, ctx);

    bool touchedStairs = false;
    bool touchedFence  = false;
    for (const auto& packet : session.pendingClientSends)
    {
        touchedStairs = touchedStairs || packet.header.sourceId == stairsId;
        touchedFence  = touchedFence || packet.header.sourceId == fenceId;
    }
    const bahamut::map::QuestState& state = session.activeQuests.at(110300).state;
    BAHAMUT_REQUIRE((touchedStairs && !touchedFence), "an alias SetEnpc should publish only to that alias's actor");
    BAHAMUT_REQUIRE((state.HasEnpc(1090008, "Fsh306_Stairs") && !state.HasEnpc(1090008) && !state.HasEnpc(1090008, "Unknown_Alias")), "an alias SetEnpc should record one alias row and reject unknown aliases");
    TestClassWideSetEnpcSkipsOwnedAlias(session, registry, fenceId, stairsId);
}

class PaOnlyScriptActorRuntime final : public bahamut::map::IMapLuaRuntime
{
public:
    bahamut::map::MapLuaRuntimeStatus CallPlayerHook(
        bahamut::map::MapLuaHookKind /*hook*/,
        bahamut::map::MapSession& session,
        std::uint32_t /*zoneId*/,
        std::string_view /*zoneName*/) override
    {
        bahamut::map::MapLuaRuntimeStatus status;
        status.sessionId = session.sessionId;
        return status;
    }

    std::uint32_t FindWorldScriptActorId(
        std::uint32_t    zoneId,
        std::string_view uniqueId,
        std::string_view privateAreaName,
        std::uint32_t    privateAreaType) const override
    {
        if (zoneId == 230 && uniqueId == "Man0l1_Fsh_Sisipu" &&
            privateAreaName == "PrivateAreaMasterPast" && privateAreaType == 5)
        {
            return bahamut::map::MakeNpcActorId(230, 42);
        }
        return 0;
    }
};

TEST_CASE("Quest SetEnpc records state for an unresolved PA-only class without broadcasting", "[map][lua-command]")
{
    bahamut::map::QuestEnpcRegistry      registry;
    bahamut::map::QuestEnpcRegistryEntry entry;
    entry.actorClassId = 1000155;
    entry.actorId      = 0; // no static curated-opener fallback
    entry.uniqueId     = "Man0l1_Fsh_Sisipu";
    entry.flagGraphic  = bahamut::map::QuestFlagGraphic::Map;
    registry.Register(entry);

    bahamut::map::MapSession session;
    session.sessionId      = 0x100;
    session.zoneInComplete = true;
    session.zoneId         = 230; // public zone; character.currentPrivateArea unset
    bahamut::map::Quest quest;
    quest.questId = 110002;
    quest.actorId = bahamut::map::QuestActorIdFromId(110002);
    session.activeQuests.emplace(110002, std::move(quest));

    PaOnlyScriptActorRuntime             runtime;
    bahamut::map::LuaCommandApplyContext ctx;
    ctx.session      = &session;
    ctx.enpcRegistry = &registry;
    ctx.runtime      = &runtime;

    bahamut::map::LuaCommandQueue queue;
    queue.Push(bahamut::map::LuaCommandQuestSetEnpc{
        0x100,
        110002,
        1000155,
        static_cast<std::uint8_t>(bahamut::map::QuestFlagGraphic::Map),
        true,
        true,
        false });
    bahamut::map::DrainAndApplyLuaCommands(queue, ctx);

    const bahamut::map::Quest* stored = bahamut::map::FindQuestById(session, 110002);
    BAHAMUT_REQUIRE((stored != nullptr && stored->state.HasEnpc(1000155)), "an unknown PA-only class should still be recorded in quest state");
    BAHAMUT_REQUIRE(session.pendingClientSends.empty(), "an unknown PA-only class must not broadcast (no live actor to target)");
}

// Fake for the interface-resolution suite below: FindWorldScriptActorId is wired
// to an optional same-zone row (used only by the ordering regression test),
// FindStreamedScriptActorIds mirrors the host implementation's membership +
// area-scope rules against a single configured streamed row, and
// CallQuestHookById optionally re-registers an ENpc to simulate a script
// that keeps it current across the derive (drives the reassert path).
class StreamedScriptActorRuntime final : public bahamut::map::IMapLuaRuntime
{
public:
    std::uint32_t sameZoneActorId = 0;
    std::uint32_t sameZoneZoneId  = 0;
    std::string   sameZoneUniqueId;

    std::uint32_t streamedActorId = 0;
    std::string   streamedUniqueId;
    std::string   streamedPrivateAreaName;
    std::uint32_t streamedPrivateAreaType = 0;

    std::optional<std::uint32_t> reassertQuestId;
    bahamut::map::QuestEnpc      reassertEnpc;

    mutable int streamedCallCount = 0;

    bahamut::map::MapLuaRuntimeStatus CallPlayerHook(
        bahamut::map::MapLuaHookKind /*hook*/,
        bahamut::map::MapSession& session,
        std::uint32_t /*zoneId*/,
        std::string_view /*zoneName*/) override
    {
        bahamut::map::MapLuaRuntimeStatus status;
        status.sessionId = session.sessionId;
        return status;
    }

    std::uint32_t FindWorldScriptActorId(
        std::uint32_t    zoneId,
        std::string_view uniqueId,
        std::string_view /*privateAreaName*/,
        std::uint32_t /*privateAreaType*/) const override
    {
        if (sameZoneActorId != 0 && zoneId == sameZoneZoneId && uniqueId == sameZoneUniqueId)
        {
            return sameZoneActorId;
        }
        return 0;
    }

    std::vector<std::uint32_t> FindStreamedScriptActorIds(
        std::span<const std::uint32_t> streamedIds,
        std::string_view               uniqueId,
        std::string_view               privateAreaName,
        std::uint32_t                  privateAreaType) const override
    {
        ++streamedCallCount;
        if (streamedActorId == 0 || uniqueId != streamedUniqueId)
        {
            return {};
        }
        const bool scopeMatches = streamedPrivateAreaName.empty()
                                      ? privateAreaName.empty()
                                      : privateAreaName == streamedPrivateAreaName &&
                                            privateAreaType == streamedPrivateAreaType;
        if (!scopeMatches)
        {
            return {};
        }
        if (std::find(streamedIds.begin(), streamedIds.end(), streamedActorId) == streamedIds.end())
        {
            return {};
        }
        return { streamedActorId };
    }

    bahamut::map::MapLuaRuntimeStatus CallQuestHookById(
        bahamut::map::MapSession& session,
        std::uint32_t /*zoneId*/,
        std::string_view /*zoneName*/,
        std::uint32_t questId,
        std::string_view /*functionName*/,
        bool /*optional*/,
        bool /*settled*/) override
    {
        if (reassertQuestId.has_value() && *reassertQuestId == questId)
        {
            bahamut::map::Quest* quest = bahamut::map::FindQuestById(session, questId);
            if (quest != nullptr)
            {
                quest->state.AddEnpc(reassertEnpc);
            }
        }
        bahamut::map::MapLuaRuntimeStatus status;
        status.sessionId = session.sessionId;
        return status;
    }
};

[[nodiscard]] bool AnyPacketTargets(
    const std::vector<bahamut::protocol::SubPacket>& packets,
    std::uint32_t                                    actorId)
{
    return std::any_of(
        packets.begin(),
        packets.end(),
        [actorId](const bahamut::protocol::SubPacket& packet)
        {
            return packet.header.sourceId == actorId;
        });
}

TEST_CASE("UpdateEnpcs resolves a streamed actor across the zone seam", "[map][lua-command]")
{
    constexpr std::uint32_t kQuestId      = 110020;
    constexpr std::uint32_t kActorClassId = 9101;

    bahamut::map::QuestEnpcRegistry      registry;
    bahamut::map::QuestEnpcRegistryEntry entry;
    entry.actorClassId = kActorClassId;
    entry.actorId      = 0; // no static fallback: the streamed pass must resolve this alone
    entry.uniqueId     = "Willelda";
    entry.flagGraphic  = bahamut::map::QuestFlagGraphic::Map;
    registry.Register(entry);

    bahamut::map::MapSession session;
    session.sessionId               = 0x200;
    session.zoneInComplete          = true;
    session.zoneId                  = 155; // interface: session lags the client's zone-206 actor
    const std::uint32_t zoneActorId = bahamut::map::MakeNpcActorId(206, 7);
    session.streamedActorIds.push_back(zoneActorId);

    bahamut::map::Quest quest;
    quest.questId = kQuestId;
    quest.actorId = bahamut::map::QuestActorIdFromId(kQuestId);
    session.activeQuests.emplace(kQuestId, std::move(quest));

    StreamedScriptActorRuntime runtime;
    runtime.streamedActorId            = zoneActorId;
    runtime.streamedUniqueId           = "Willelda";
    runtime.reassertQuestId            = kQuestId;
    runtime.reassertEnpc.actorClassId  = kActorClassId;
    runtime.reassertEnpc.questFlagType = static_cast<std::uint8_t>(bahamut::map::QuestFlagGraphic::Map);
    runtime.reassertEnpc.isSpawned     = true;

    bahamut::map::LuaCommandApplyContext ctx;
    ctx.session      = &session;
    ctx.enpcRegistry = &registry;
    ctx.runtime      = &runtime;

    bahamut::map::LuaCommandQueue queue;
    queue.Push(bahamut::map::LuaCommandQuestUpdateEnpcs{ session.sessionId, kQuestId });
    bahamut::map::DrainAndApplyLuaCommands(queue, ctx);

    BAHAMUT_REQUIRE(AnyPacketTargets(session.pendingClientSends, zoneActorId), "a streamed zone-206 actor should receive the reasserted quest graphic "
                                                                               "even though session.zoneId is 155");
}

TEST_CASE("UpdateEnpcs ignores an unstreamed actor", "[map][lua-command]")
{
    constexpr std::uint32_t kQuestId      = 110021;
    constexpr std::uint32_t kActorClassId = 9102;

    bahamut::map::QuestEnpcRegistry      registry;
    bahamut::map::QuestEnpcRegistryEntry entry;
    entry.actorClassId = kActorClassId;
    entry.actorId      = 0;
    entry.uniqueId     = "Burchard";
    entry.flagGraphic  = bahamut::map::QuestFlagGraphic::Map;
    registry.Register(entry);

    bahamut::map::MapSession session;
    session.sessionId               = 0x201;
    session.zoneInComplete          = true;
    session.zoneId                  = 155;
    const std::uint32_t zoneActorId = bahamut::map::MakeNpcActorId(206, 8);
    const std::uint32_t unrelatedId = bahamut::map::MakeNpcActorId(206, 99);
    session.streamedActorIds.push_back(unrelatedId); // zoneActorId was never streamed

    bahamut::map::Quest quest;
    quest.questId = kQuestId;
    quest.actorId = bahamut::map::QuestActorIdFromId(kQuestId);
    session.activeQuests.emplace(kQuestId, std::move(quest));

    StreamedScriptActorRuntime runtime;
    runtime.streamedActorId            = zoneActorId;
    runtime.streamedUniqueId           = "Burchard";
    runtime.reassertQuestId            = kQuestId;
    runtime.reassertEnpc.actorClassId  = kActorClassId;
    runtime.reassertEnpc.questFlagType = static_cast<std::uint8_t>(bahamut::map::QuestFlagGraphic::Map);
    runtime.reassertEnpc.isSpawned     = true;

    bahamut::map::LuaCommandApplyContext ctx;
    ctx.session      = &session;
    ctx.enpcRegistry = &registry;
    ctx.runtime      = &runtime;

    bahamut::map::LuaCommandQueue queue;
    queue.Push(bahamut::map::LuaCommandQuestUpdateEnpcs{ session.sessionId, kQuestId });
    bahamut::map::DrainAndApplyLuaCommands(queue, ctx);

    BAHAMUT_REQUIRE(session.pendingClientSends.empty(), "an actor id absent from session.streamedActorIds must not be resolved "
                                                        "even when its uniqueId and scope otherwise match");
}

TEST_CASE("UpdateEnpcs streamed pass respects a foreign private area scope", "[map][lua-command]")
{
    constexpr std::uint32_t kQuestId      = 110022;
    constexpr std::uint32_t kActorClassId = 9103;

    bahamut::map::QuestEnpcRegistry      registry;
    bahamut::map::QuestEnpcRegistryEntry entry;
    entry.actorClassId = kActorClassId;
    entry.actorId      = 0;
    entry.uniqueId     = "Man0g1_Btn_Trig";
    entry.flagGraphic  = bahamut::map::QuestFlagGraphic::Map;
    registry.Register(entry);

    bahamut::map::MapSession session;
    session.sessionId      = 0x202;
    session.zoneInComplete = true;
    session.zoneId         = 155;
    session.character.emplace();
    session.character->currentPrivateArea     = "PrivateAreaMasterPast";
    session.character->currentPrivateAreaType = 2;
    const std::uint32_t zoneActorId           = bahamut::map::MakeNpcActorId(206, 9);
    session.streamedActorIds.push_back(zoneActorId);

    bahamut::map::Quest quest;
    quest.questId = kQuestId;
    quest.actorId = bahamut::map::QuestActorIdFromId(kQuestId);
    session.activeQuests.emplace(kQuestId, std::move(quest));

    StreamedScriptActorRuntime runtime;
    runtime.streamedActorId  = zoneActorId;
    runtime.streamedUniqueId = "Man0g1_Btn_Trig";
    // The streamed row belongs to a different private-area instance than the
    // session's own: scope must reject it, not silently cross instances.
    runtime.streamedPrivateAreaName    = "PrivateAreaOtherInstance";
    runtime.streamedPrivateAreaType    = 9;
    runtime.reassertQuestId            = kQuestId;
    runtime.reassertEnpc.actorClassId  = kActorClassId;
    runtime.reassertEnpc.questFlagType = static_cast<std::uint8_t>(bahamut::map::QuestFlagGraphic::Map);
    runtime.reassertEnpc.isSpawned     = true;

    bahamut::map::LuaCommandApplyContext ctx;
    ctx.session      = &session;
    ctx.enpcRegistry = &registry;
    ctx.runtime      = &runtime;

    bahamut::map::LuaCommandQueue queue;
    queue.Push(bahamut::map::LuaCommandQuestUpdateEnpcs{ session.sessionId, kQuestId });
    bahamut::map::DrainAndApplyLuaCommands(queue, ctx);

    BAHAMUT_REQUIRE(session.pendingClientSends.empty(), "a streamed actor scoped to a foreign private-area instance must not "
                                                        "resolve for a session in a different instance");
}

TEST_CASE("UpdateEnpcs stale drain clears a streamed actor", "[map][lua-command]")
{
    constexpr std::uint32_t kQuestId      = 110023;
    constexpr std::uint32_t kActorClassId = 9104;

    bahamut::map::QuestEnpcRegistry      registry;
    bahamut::map::QuestEnpcRegistryEntry entry;
    entry.actorClassId = kActorClassId;
    entry.actorId      = 0;
    entry.uniqueId     = "Willelda";
    entry.flagGraphic  = bahamut::map::QuestFlagGraphic::Map;
    registry.Register(entry);

    bahamut::map::MapSession session;
    session.sessionId               = 0x203;
    session.zoneInComplete          = true;
    session.zoneId                  = 155;
    const std::uint32_t zoneActorId = bahamut::map::MakeNpcActorId(206, 7);
    session.streamedActorIds.push_back(zoneActorId);

    bahamut::map::Quest quest;
    quest.questId = kQuestId;
    quest.actorId = bahamut::map::QuestActorIdFromId(kQuestId);

    // Registered as already-current so applyQuestUpdateEnpcsCommand's
    // internal BeginSequenceSwap moves it into the stale set; the fake's
    // onStateChange never re-adds it, so it drains as leaving the phase.
    bahamut::map::QuestEnpc enpc;
    enpc.actorClassId  = kActorClassId;
    enpc.questFlagType = static_cast<std::uint8_t>(bahamut::map::QuestFlagGraphic::Map);
    enpc.isSpawned     = true;
    quest.state.AddEnpc(enpc);
    session.activeQuests.emplace(kQuestId, std::move(quest));

    StreamedScriptActorRuntime runtime;
    runtime.streamedActorId  = zoneActorId;
    runtime.streamedUniqueId = "Willelda";
    // No reassertQuestId: onStateChange leaves the ENpc unregistered this cycle.

    bahamut::map::LuaCommandApplyContext ctx;
    ctx.session      = &session;
    ctx.enpcRegistry = &registry;
    ctx.runtime      = &runtime;

    bahamut::map::LuaCommandQueue queue;
    queue.Push(bahamut::map::LuaCommandQuestUpdateEnpcs{ session.sessionId, kQuestId });
    bahamut::map::DrainAndApplyLuaCommands(queue, ctx);

    BAHAMUT_REQUIRE(AnyPacketTargets(session.pendingClientSends, zoneActorId), "a streamed zone-206 ENpc leaving the phase set should still receive "
                                                                               "its clear broadcast");
}

[[nodiscard]] bool PacketsContain(
    std::span<const bahamut::protocol::SubPacket> packets,
    const bahamut::protocol::SubPacket&           expected)
{
    return std::any_of(packets.begin(), packets.end(), [&](const auto& packet)
                       {
                           return packet.header.sourceId == expected.header.sourceId &&
                                  packet.GameOpcode() == expected.GameOpcode() &&
                                  packet.payload == expected.payload;
                       });
}

// Dropping an alias row hands its actor back to the class-wide row's values.
TEST_CASE("A dropped alias row hands back to the class-wide row", "[map][lua-command]")
{
    constexpr std::uint32_t kQuestId      = 110300;
    constexpr std::uint32_t kActorClassId = 1090008;

    bahamut::map::QuestEnpcRegistry      registry;
    bahamut::map::QuestEnpcRegistryEntry entry;
    entry.actorClassId = kActorClassId;
    entry.actorId      = 0;
    entry.uniqueId     = "Arc200_Fence";
    entry.altUniqueIds = { "Fsh306_Stairs" };
    entry.flagGraphic  = bahamut::map::QuestFlagGraphic::Map;
    entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
    bahamut::map::PushCircleEventCondition push;
    push.conditionName = "pushDefault";
    entry.conditions.pushWithCircleEventConditions.push_back(push);
    registry.Register(entry);

    const std::uint32_t fenceId  = bahamut::map::MakeNpcActorId(155, 7);
    const std::uint32_t stairsId = bahamut::map::MakeNpcActorId(155, 8);

    bahamut::map::MapSession session;
    session.sessionId      = 0x205;
    session.zoneInComplete = true;
    session.zoneId         = 155;
    bahamut::map::MapContentAreaState area;
    for (const auto& [actorId, uniqueId] :
         { std::pair{ fenceId, "Arc200_Fence" }, std::pair{ stairsId, "Fsh306_Stairs" } })
    {
        bahamut::map::MapContentActorState actor;
        actor.actorId      = actorId;
        actor.actorClassId = kActorClassId;
        actor.uniqueId     = uniqueId;
        area.spawnedActors.push_back(actor);
    }
    session.contentAreas.push_back(std::move(area));

    bahamut::map::QuestEnpc classWide;
    classWide.actorClassId        = kActorClassId;
    classWide.questFlagType       = static_cast<std::uint8_t>(bahamut::map::QuestFlagGraphic::Map);
    classWide.isSpawned           = true;
    classWide.isTalkEnabled       = true;
    classWide.isPushEnabled       = true;
    bahamut::map::QuestEnpc alias = classWide;
    alias.isPushEnabled           = false;
    alias.uniqueId                = "Fsh306_Stairs";

    bahamut::map::Quest quest;
    quest.questId = kQuestId;
    quest.actorId = bahamut::map::QuestActorIdFromId(kQuestId);
    quest.state.AddEnpc(classWide);
    quest.state.AddEnpc(alias);
    session.activeQuests.emplace(kQuestId, std::move(quest));

    // onStateChange keeps only the class-wide row, so the alias row drains.
    StreamedScriptActorRuntime runtime;
    runtime.reassertQuestId = kQuestId;
    runtime.reassertEnpc    = classWide;

    bahamut::map::LuaCommandApplyContext ctx;
    ctx.session      = &session;
    ctx.enpcRegistry = &registry;
    ctx.runtime      = &runtime;
    bahamut::map::LuaCommandQueue queue;
    queue.Push(bahamut::map::LuaCommandQuestUpdateEnpcs{ session.sessionId, kQuestId });
    bahamut::map::DrainAndApplyLuaCommands(queue, ctx);

    const auto handBack = bahamut::map::BuildQuestEnpcUpdateBroadcast(
        stairsId, entry.conditions, bahamut::map::QuestFlagGraphic::Map, bahamut::map::ActorEventConditionEnables{ true, true, false, true });
    const auto clear =
        bahamut::map::BuildQuestEnpcClearBroadcast(stairsId, entry.conditions, false);
    const auto& sent = session.pendingClientSends;
    const bool  handedBack =
        handBack.Succeeded() &&
        std::all_of(handBack.packets.begin(), handBack.packets.end(), [&](const auto& packet)
                    {
                        return PacketsContain(sent, packet);
                    });
    const bool cleared =
        clear.Succeeded() &&
        std::all_of(clear.packets.begin(), clear.packets.end(), [&](const auto& packet)
                    {
                        return PacketsContain(sent, packet);
                    });
    const auto& state = session.activeQuests.at(kQuestId).state;
    BAHAMUT_REQUIRE((handedBack && !cleared), "a dropped alias row should restore the class-wide row's conditions, not clear them");
    BAHAMUT_REQUIRE((!state.HasEnpc(kActorClassId, "Fsh306_Stairs") && state.HasEnpc(kActorClassId)), "only the class-wide row should stay current after the swap");
}

TEST_CASE("UpdateEnpcs same-zone resolution never consults the streamed pass", "[map][lua-command]")
{
    constexpr std::uint32_t kQuestId      = 110024;
    constexpr std::uint32_t kActorClassId = 9105;
    constexpr std::uint32_t kZoneId       = 133;

    bahamut::map::QuestEnpcRegistry      registry;
    bahamut::map::QuestEnpcRegistryEntry entry;
    entry.actorClassId = kActorClassId;
    entry.actorId      = 0;
    // The primary candidate resolves only through the streamed pass and the
    // alt only same-zone: a per-candidate interleave would take the streamed
    // primary before ever trying the alt, so this pins the two-pass order.
    entry.uniqueId     = "Man0g1_Gate_Trig";
    entry.altUniqueIds = { "Gate_Trig_Alt" };
    entry.flagGraphic  = bahamut::map::QuestFlagGraphic::Map;
    registry.Register(entry);

    bahamut::map::MapSession session;
    session.sessionId                   = 0x204;
    session.zoneInComplete              = true;
    session.zoneId                      = kZoneId;
    const std::uint32_t sameZoneActorId = bahamut::map::MakeNpcActorId(kZoneId, 5);
    const std::uint32_t poisonActorId   = bahamut::map::MakeNpcActorId(206, 7);
    session.streamedActorIds.push_back(poisonActorId);

    bahamut::map::Quest quest;
    quest.questId = kQuestId;
    quest.actorId = bahamut::map::QuestActorIdFromId(kQuestId);
    session.activeQuests.emplace(kQuestId, std::move(quest));

    StreamedScriptActorRuntime runtime;
    runtime.sameZoneActorId  = sameZoneActorId;
    runtime.sameZoneZoneId   = kZoneId;
    runtime.sameZoneUniqueId = "Gate_Trig_Alt";
    // Configured to match the primary candidate, so a wrongly-consulted
    // streamed pass would resolve it ahead of the alt's same-zone hit.
    runtime.streamedActorId            = poisonActorId;
    runtime.streamedUniqueId           = "Man0g1_Gate_Trig";
    runtime.reassertQuestId            = kQuestId;
    runtime.reassertEnpc.actorClassId  = kActorClassId;
    runtime.reassertEnpc.questFlagType = static_cast<std::uint8_t>(bahamut::map::QuestFlagGraphic::Map);
    runtime.reassertEnpc.isSpawned     = true;

    bahamut::map::LuaCommandApplyContext ctx;
    ctx.session      = &session;
    ctx.enpcRegistry = &registry;
    ctx.runtime      = &runtime;

    bahamut::map::LuaCommandQueue queue;
    queue.Push(bahamut::map::LuaCommandQuestUpdateEnpcs{ session.sessionId, kQuestId });
    bahamut::map::DrainAndApplyLuaCommands(queue, ctx);

    BAHAMUT_REQUIRE(AnyPacketTargets(session.pendingClientSends, sameZoneActorId), "a same-zone resolution should still broadcast to the same-zone actor");
    BAHAMUT_REQUIRE(!AnyPacketTargets(session.pendingClientSends, poisonActorId), "the streamed pass must never override a same-zone resolution");
    BAHAMUT_REQUIRE(runtime.streamedCallCount == 0, "the streamed pass must not even be consulted once the same-zone "
                                                    "pass over every candidate already resolved an actor");
}

} // namespace
