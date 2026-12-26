#pragma once

#include "harness/lua_content_behavior_harness.h"
#include "harness/test_char.h"

#include "actor/character_state.h"
#include "actor/script/script_actor_lookup.h"
#include "actor/script/script_actor_spawn.h"
#include "map_engine.h"
#include "map_runtime.h"
#include "packets/support/chara_info.h"
#include "zone/zone_registry.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

struct MapStaticData;

}

namespace bahamut::test
{

struct TestQuestSpec
{
    std::uint32_t                questId      = 0;
    std::uint32_t                currentPhase = 0;
    std::uint32_t                questFlags   = 0;
    std::array<std::uint16_t, 4> counters{};
};

struct TestRegionalGuildleveSpec
{
    std::uint16_t               slot        = 0;
    std::uint16_t               guildleveId = 0;
    std::array<std::uint8_t, 4> aimTargets{};
};

struct PlayerSpec
{
    std::uint32_t                          sessionId = 0x100;
    std::uint32_t                          zoneId    = 131;
    bahamut::map::CharacterPosition        position{};
    std::string                            name        = "Aldric";
    std::uint8_t                           initialTown = 2;
    std::uint8_t                           mainSkill   = 22;
    std::uint16_t                          gmLevel     = 0;
    std::uint16_t                          mp          = 0;
    std::uint16_t                          mpMax       = 0;
    std::optional<std::uint16_t>           mainSkillLevel;
    std::vector<TestQuestSpec>             quests;
    std::vector<std::uint32_t>             completedQuests;
    std::vector<TestRegionalGuildleveSpec> regionalGuildleves;
    std::optional<std::string>             currentPrivateArea;
    std::uint32_t                          currentPrivateAreaType = 0;
};

struct MobSpec
{
    std::uint32_t                   actorId = 0;
    std::uint32_t                   classId = 0;
    std::uint32_t                   zoneId  = 131;
    std::optional<std::uint32_t>    allegiance;
    bahamut::map::CharacterPosition homePosition;
    double                          roamRadius    = 0.0;
    std::uint64_t                   combatDelayMs = 0;
    std::uint32_t                   hp            = 0;
    std::uint32_t                   hpMax         = 0;
};

struct ScriptActorSpec
{
    std::uint32_t                   actorClassId = 0;
    std::string                     uniqueId;
    std::uint32_t                   zoneId = 131;
    bahamut::map::CharacterPosition position;
};

class TestApplication
{
public:
    TestApplication();
    explicit TestApplication(std::shared_ptr<const bahamut::map::MapStaticData> staticData, const PlayerSpec& initialPlayer = {});
    ~TestApplication();

    void Reset();
    // An empty root restores the default scripts tree.
    void UseScriptsRoot(const std::string& root);
    // Reset rebuilds the host; this seed belongs only to its current test lifetime.
    void ReseedRandomForTesting(std::uint64_t seed);
    void SetAllSaintsWakeClock(bahamut::map::AllSaintsWakeClockSample sample);
    void TickWorld(std::uint64_t nowMillis);
    void RegisterPlayer(const PlayerSpec& spec);
    void RegisterCharacter(bahamut::map::CharacterCore character);
    // Capture generated instances before a later operation removes their links.
    void TrackRuntimeItemIdsForCleanup(std::uint32_t sessionId);
    void RegisterMob(const MobSpec& spec);
    // Rebuilds the runtime lookup from registered actor specs.
    void                      RegisterScriptActor(const ScriptActorSpec& spec);
    void                      AdvanceMobTick(std::uint64_t nowMillis);
    [[nodiscard]] std::size_t AdvanceMobTickAt(
        std::uint32_t mobActorId,
        std::uint64_t nowMillis);
    void DamageMob(
        std::uint32_t mobActorId,
        std::uint32_t attackerActorId,
        std::uint32_t amount);
    [[nodiscard]] std::optional<bahamut::map::CharacterPosition> GetMobPosition(
        std::uint32_t actorId) const;
    [[nodiscard]] std::optional<bahamut::map::MobAIState> GetMobAIState(
        std::uint32_t actorId) const;
    [[nodiscard]] std::optional<std::uint32_t> GetMobTarget(
        std::uint32_t actorId) const;

    [[nodiscard]] bahamut::map::MapRuntime& Runtime();
    [[nodiscard]] bahamut::map::MapEngine&  EngineForTest();
    [[nodiscard]] std::size_t               ActorSpawnCount();

    [[nodiscard]] std::optional<double>      LuaGlobalNumber(const std::string& name) const;
    [[nodiscard]] std::optional<std::string> LuaGlobalString(const std::string& name) const;

    // Callers must restore the process-global audit setting.
    [[nodiscard]] std::uint8_t AuditGmCmdThreshold() const;
    void                       SetAuditGmCmdThreshold(std::uint8_t threshold);

    [[nodiscard]] std::size_t AuditGmInsertCount() const;
    [[nodiscard]] std::string AuditGmInsertGmName(std::size_t index) const;
    [[nodiscard]] std::string AuditGmInsertCommand(std::size_t index) const;
    [[nodiscard]] std::string AuditGmInsertFullString(std::size_t index) const;

private:
    void RebuildEngine();
    void CleanupAuditGmRows() noexcept;

    std::shared_ptr<const bahamut::map::MapStaticData> staticData_;
    std::vector<TestChar>                              characters_;
    std::vector<std::string>                           auditGmNames_;
    std::unique_ptr<bahamut::map::MapEngine>           engine_;
    std::filesystem::path                              scriptsRootOverride_;
    std::vector<bahamut::map::ScriptActorSpawn>        scriptActorSpawns_;
    bahamut::map::ScriptActorLookup                    scriptActorLookup_;
};

[[nodiscard]] bahamut::map::CharacterCore MakeTestCharacter(const PlayerSpec& spec);
[[nodiscard]] bahamut::map::CharacterCore MakeTestCharacter(
    std::uint8_t     initialTown,
    std::uint32_t    characterId,
    std::string_view characterName);
[[nodiscard]] std::vector<bahamut::map::ScriptActorSpawnDefinition>
ProductionActorSpawnDefinitions(std::uint32_t zoneId);

// Actor id of a production spawn row, scoped like the runtime resolves it:
// (zone, unique id, private area name, private area level). 0 when absent.
[[nodiscard]] std::uint32_t ProductionScriptActorId(
    std::uint32_t      zoneId,
    const std::string& uniqueId,
    const std::string& privateAreaName  = std::string(),
    std::uint32_t      privateAreaLevel = 0);
// The harness preloads this baseline before any fixture changes its inputs.
[[nodiscard]] const std::shared_ptr<const bahamut::map::MapStaticData>& ProductionMapStaticData();
// The collect mode placements of leves 10863, 10864 and 11643 under src/test/tests/data/guildleves.
[[nodiscard]] std::string CollectGuildlevePlacementPath(std::uint16_t guildleveId);
// A copy of the production data with those three leves replaced by their collect fixtures.
[[nodiscard]] std::shared_ptr<const bahamut::map::MapStaticData> MapStaticDataWithCollectGuildleves();
// A copy of the production data with one placement marked `held_back: true`.
[[nodiscard]] std::shared_ptr<const bahamut::map::MapStaticData> MapStaticDataWithHeldBackGuildleve(std::uint16_t guildleveId);
[[nodiscard]] const bahamut::map::ZoneRegistry&                  ProductionZoneRegistry();
[[nodiscard]] const bahamut::map::MobSpawnPoints&                ProductionMobSpawnPoints();

} // namespace bahamut::test
