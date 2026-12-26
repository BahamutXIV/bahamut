#include "harness/test_application.h"

#include "actor/appearance_packing.h"
#include "actor/script/script_actor_lookup.h"
#include "actor/script/script_actors.h"
#include "actor/static_actors.h"
#include "character/character_creator_utils.h"
#include "data/datasets/guildleves/dataset.h"
#include "db/database.h"
#include "lua/lua_host.h"
#include "map/service_init.h"
#include "map_settings.h"
#include "map_static_data.h"
#include "quest_journal.h"
#include "service/service_descriptor.h"
#include "tests/fixtures/map_engine_test_access.h"

#include <sol/sol.hpp>

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <utility>

namespace bahamut::test
{
namespace
{

struct AuditGmRow
{
    std::string gmName;
    std::string command;
    std::string fullString;
};

bahamut::map::MapConfig ProductionMapConfig()
{
    const auto descriptor = bahamut::GetServiceDescriptor(bahamut::ServiceKind::Map);
    if (!descriptor.has_value())
    {
        throw std::runtime_error("test application could not resolve the map service descriptor");
    }

    bahamut::map::MapConfig config;
    config.descriptor       = *descriptor;
    config.staticActorsPath = bahamut::map::ResolveDefaultStaticActorsManifestPath();
    return config;
}

std::vector<AuditGmRow> ReadAuditGmRows(const std::vector<std::string>& fixtureNames)
{
    std::unique_ptr<bahamut::db::ResultSet> rows = bahamut::db::PreparedStmt(
        "SELECT gm_name, command, full_string FROM audit_gm ORDER BY date_time, gm_name");
    if (rows == nullptr)
    {
        throw std::runtime_error("test application could not read audit_gm rows");
    }

    std::vector<AuditGmRow> result;
    while (rows->Next())
    {
        std::string gmName = rows->Get<std::string>("gm_name");
        if (std::find(fixtureNames.begin(), fixtureNames.end(), gmName) == fixtureNames.end())
        {
            continue;
        }
        result.push_back({ std::move(gmName),
                           rows->Get<std::string>("command"),
                           rows->Get<std::string>("full_string") });
    }
    return result;
}

} // namespace

const std::shared_ptr<const bahamut::map::MapStaticData>& ProductionMapStaticData()
{
    static const auto data = []
    {
        const auto config = ProductionMapConfig();
        auto       init   = bahamut::map::InitMapRuntime(
            { std::string(config.descriptor.defaultEndpoint.address), config.descriptor.defaultEndpoint.port },
            *config.staticActorsPath);
        if (!init.Succeeded())
        {
            throw std::runtime_error("test baseline could not compose the production map data");
        }
        auto loaded = bahamut::map::LoadMapStaticData(
            *init.zoneRegistry.registry,
            init.zonePrivateAreas.privateAreas,
            *init.aetheryteSpawnRegistry.registry,
            "data/guildleves");
        if (loaded == nullptr)
        {
            throw std::runtime_error("test baseline could not load the production map data");
        }
        return loaded;
    }();
    return data;
}

std::shared_ptr<const bahamut::map::MapStaticData> MapStaticDataWithHeldBackGuildleve(const std::uint16_t guildleveId)
{
    auto data  = std::make_shared<bahamut::map::MapStaticData>(*ProductionMapStaticData());
    auto entry = std::find_if(data->guildleves.begin(), data->guildleves.end(), [guildleveId](const auto& row)
                              {
                                  return row.guildleveId == guildleveId && row.placement;
                              });
    if (entry == data->guildleves.end())
    {
        throw std::runtime_error("held back fixture found no placement for the guildleve");
    }
    auto placement      = std::make_shared<bahamut::map::data::guildleves::Placement>(*entry->placement);
    placement->heldBack = true;
    entry->placement    = std::move(placement);
    return data;
}

std::string CollectGuildlevePlacementPath(const std::uint16_t guildleveId)
{
    return "src/test/tests/data/guildleves/collect_" + std::to_string(guildleveId) + ".yaml";
}

std::shared_ptr<const bahamut::map::MapStaticData> MapStaticDataWithCollectGuildleves()
{
    auto data = std::make_shared<bahamut::map::MapStaticData>(*ProductionMapStaticData());
    for (const std::uint16_t guildleveId : { std::uint16_t{ 10863 }, std::uint16_t{ 10864 }, std::uint16_t{ 11643 } })
    {
        std::ifstream input(CollectGuildlevePlacementPath(guildleveId));
        const auto    entry = std::find_if(data->guildleves.begin(), data->guildleves.end(), [guildleveId](const auto& row)
                                           {
                                            return row.guildleveId == guildleveId;
                                           });
        if (!input || entry == data->guildleves.end())
        {
            throw std::runtime_error("collect fixture is missing for guildleve " + std::to_string(guildleveId));
        }
        const std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        entry->placement = std::make_shared<const bahamut::map::data::guildleves::Placement>(bahamut::map::data::guildleves::Decode(text));
    }
    return data;
}

bahamut::map::CharacterCore MakeTestCharacter(const PlayerSpec& spec)
{
    bahamut::map::CharacterCore character;
    character.id                        = spec.sessionId;
    character.name                      = spec.name;
    character.currentZoneId             = spec.zoneId;
    character.position                  = spec.position;
    character.currentPrivateArea        = spec.currentPrivateArea;
    character.currentPrivateAreaType    = spec.currentPrivateAreaType;
    character.initialTown               = spec.initialTown;
    character.playTime                  = 0;
    character.tribe                     = 2;
    character.parameters.mainSkill      = bahamut::ClassIdFromValue(spec.mainSkill);
    character.parameters.mainSkillLevel = spec.mainSkillLevel.value_or(17);
    character.parameters.hp             = 1000;
    character.parameters.hpMax          = 1000;
    character.parameters.mp             = spec.mp;
    character.parameters.mpMax          = spec.mpMax;
    // PlayerSpec describes a base class. Production uses currentJob == 0
    // until a Soul is activated; a class id is not a valid job id.
    character.currentJob      = bahamut::kNoClassId;
    character.gmLevel         = spec.gmLevel;
    character.completedQuests = spec.completedQuests;
    // RecalculatePlayerParameters re-derives mainSkillLevel from classLevels on
    // login, so the seeded level must land there too or it is clobbered.
    if (!character.classLevels.SetLevelForClassId(bahamut::ClassIdFromValue(spec.mainSkill), spec.mainSkillLevel.value_or(17)))
    {
        throw std::runtime_error("test player uses an unknown main skill");
    }

    for (std::uint16_t packageId : bahamut::map::kCharacterLoadedItemPackages)
    {
        bahamut::map::CharacterItemPackage itemPackage;
        itemPackage.packageId = packageId;
        character.itemPackages.push_back(std::move(itemPackage));
    }

    std::uint16_t slot = 0;
    for (const TestQuestSpec& quest : spec.quests)
    {
        bahamut::map::CharacterScenarioQuest row;
        row.slot         = slot++;
        row.questId      = quest.questId;
        row.questData    = "{}";
        row.questFlags   = quest.questFlags;
        row.currentPhase = quest.currentPhase;
        row.counters     = quest.counters;
        character.scenarioQuests.push_back(std::move(row));

        // Counters read through the named CharVar live, not the row; seed
        // both so a spec's `counters = {...}` seed matches what content
        // actually observes through getCounter.
        for (std::size_t index = 0; index < quest.counters.size(); ++index)
        {
            if (quest.counters[index] != 0)
            {
                character.vars.push_back(
                    { bahamut::map::BuildQuestCounterVarName(
                          quest.questId, static_cast<std::uint8_t>(index)),
                      static_cast<std::int32_t>(quest.counters[index]),
                      0U });
            }
        }
    }

    for (const TestRegionalGuildleveSpec& guildleve : spec.regionalGuildleves)
    {
        bahamut::map::CharacterRegionalGuildleve journal{ guildleve.slot, guildleve.guildleveId, false, false };
        journal.aimTargets = guildleve.aimTargets;
        character.regionalGuildleves.push_back(journal);
    }

    return character;
}

bahamut::map::CharacterCore MakeTestCharacter(
    std::uint8_t     initialTown,
    std::uint32_t    characterId,
    std::string_view characterName)
{
    bahamut::protocol::lobby::CharaInfo request;
    request.currentClass            = static_cast<std::uint8_t>(bahamut::ClassId::Pug);
    request.initialTown             = initialTown;
    request.tribe                   = 1;
    request.guardian                = 1;
    request.birthDay                = 1;
    request.birthMonth              = 1;
    request.appearance.size         = 2;
    request.appearance.voice        = 1;
    request.appearance.skinColor    = 1;
    request.appearance.hairStyle    = 1;
    request.appearance.hairColor    = 1;
    request.appearance.eyeColor     = 1;
    request.appearance.faceType     = 1;
    request.appearance.faceMouth    = 1;
    request.appearance.faceNose     = 1;
    request.appearance.faceEyeShape = 1;
    request.appearance.faceEyebrows = 1;

    std::optional<bahamut::protocol::lobby::CharaInfo> created =
        bahamut::lobby::ApplyInitialCharacterCreateState(request);
    if (!created.has_value())
    {
        throw std::runtime_error("test character uses an unsupported initial town");
    }

    bahamut::map::CharacterCore character;
    character.id            = characterId;
    character.name          = std::string(characterName);
    character.currentZoneId = created->zoneId;
    character.position      = { created->x, created->y, created->z, created->rot };
    character.initialTown   = static_cast<std::uint8_t>(created->initialTown);
    // Nonzero play time exercises production starter reload on session begin.
    character.playTime                  = 1;
    character.tribe                     = static_cast<std::uint8_t>(created->tribe);
    character.guardian                  = static_cast<std::uint8_t>(created->guardian);
    character.birthDay                  = static_cast<std::uint8_t>(created->birthDay);
    character.birthMonth                = static_cast<std::uint8_t>(created->birthMonth);
    character.parameters.hp             = 1900;
    character.parameters.hpMax          = 1000;
    character.parameters.mp             = 115;
    character.parameters.mpMax          = 115;
    character.parameters.mainSkill      = bahamut::ClassIdFromValue(static_cast<std::uint8_t>(created->currentClass));
    character.parameters.mainSkillLevel = 1;
    if (!character.classLevels.SetLevelForClassId(character.parameters.mainSkill, 1))
    {
        throw std::runtime_error("test character uses an unsupported initial class");
    }

    character.hotbar.classId       = character.parameters.mainSkill;
    character.hotbar.commandBorder = bahamut::map::kCharacterHotbarCommandBorder;
    const std::vector<std::uint32_t> actionIds =
        bahamut::lobby::GetLevelOneDefaultActionIdsForClass(created->currentClass);
    for (std::size_t index = 0; index < actionIds.size(); ++index)
    {
        character.hotbar.entries.push_back(
            { static_cast<std::uint16_t>(index), actionIds[index], 0 });
    }

    const bahamut::protocol::lobby::CharaInfoAppearance& source = created->appearance;
    bahamut::map::ActorAppearanceColumns                 columns;
    columns.base                 = bahamut::map::kCharacterAppearanceDefaultBaseId;
    columns.size                 = source.size;
    columns.hairStyle            = source.hairStyle;
    columns.hairHighlightColor   = source.hairHighlightColor;
    columns.hairVariation        = source.hairVariation;
    columns.faceType             = source.faceType;
    columns.characteristics      = source.characteristics;
    columns.characteristicsColor = source.characteristicsColor;
    columns.faceEyebrows         = source.faceEyebrows;
    columns.faceIrisSize         = source.faceIrisSize;
    columns.faceEyeShape         = source.faceEyeShape;
    columns.faceNose             = source.faceNose;
    columns.faceFeatures         = source.faceFeatures;
    columns.faceMouth            = source.faceMouth;
    columns.ears                 = source.ears;
    columns.hairColor            = source.hairColor;
    columns.skinColor            = source.skinColor;
    columns.eyeColor             = source.eyeColor;
    columns.voice                = source.voice;
    columns.mainHand             = source.mainHand;
    columns.offHand              = source.offHand;
    columns.head                 = source.head;
    columns.body                 = source.body;
    columns.legs                 = source.legs;
    columns.hands                = source.hands;
    columns.feet                 = source.feet;
    columns.waist                = source.waist;
    columns.neck                 = source.neck;
    columns.leftEar              = source.leftEar;
    columns.rightEar             = source.rightEar;
    columns.leftIndex            = source.leftIndex;
    columns.rightIndex           = source.rightIndex;
    columns.leftFinger           = source.leftFinger;
    columns.rightFinger          = source.rightFinger;
    character.appearance         = bahamut::map::MakeActorAppearance(columns);
    character.appearance.modelId = bahamut::protocol::lobby::GetTribeModel(character.tribe);

    for (std::uint16_t packageId : bahamut::map::kCharacterLoadedItemPackages)
    {
        character.itemPackages.push_back({ packageId, {} });
    }
    return character;
}

std::vector<bahamut::map::ScriptActorSpawnDefinition>
ProductionActorSpawnDefinitions(std::uint32_t zoneId)
{
    bahamut::map::QueryScriptActors           query;
    bahamut::map::ActorSpawnDefinitionsResult result =
        query.GetActorSpawnDefinitions(ProductionZoneRegistry(), zoneId);
    if (!result.Succeeded())
    {
        throw std::runtime_error(result.dbStatus.message);
    }
    return std::move(result.definitions);
}

std::uint32_t ProductionScriptActorId(
    std::uint32_t      zoneId,
    const std::string& uniqueId,
    const std::string& privateAreaName,
    std::uint32_t      privateAreaLevel)
{
    for (const bahamut::map::ScriptActorSpawnDefinition& actor : ProductionActorSpawnDefinitions(zoneId))
    {
        const bool scopeMatches = privateAreaName.empty()
                                      ? actor.privateAreaName.empty()
                                      : actor.privateAreaName == privateAreaName &&
                                            actor.privateAreaLevel == privateAreaLevel;
        if (scopeMatches && actor.uniqueId == uniqueId)
        {
            return actor.actorId;
        }
    }
    return 0;
}

TestApplication::TestApplication()
: TestApplication(ProductionMapStaticData())
{
}

TestApplication::TestApplication(std::shared_ptr<const bahamut::map::MapStaticData> staticData, const PlayerSpec& initialPlayer)
: staticData_(std::move(staticData))
{
    RebuildEngine();
    RegisterPlayer(initialPlayer);
}

TestApplication::~TestApplication()
{
    engine_.reset();
    CleanupAuditGmRows();
}

void TestApplication::Reset()
{
    engine_.reset();
    CleanupAuditGmRows();
    characters_.clear();
    scriptActorSpawns_.clear();
    scriptActorLookup_ = bahamut::map::ScriptActorLookup();
    RebuildEngine();
    RegisterPlayer(PlayerSpec{});
}

void TestApplication::UseScriptsRoot(const std::string& root)
{
    scriptsRootOverride_ = root;
    RebuildEngine();
}

void TestApplication::ReseedRandomForTesting(std::uint64_t seed)
{
    bahamut::lua::LuaHost* host = engine_ != nullptr ? bahamut::map::MapEngineTestAccess::LuaHost(*engine_) : nullptr;
    if (host == nullptr)
    {
        throw std::runtime_error("test application Lua host is not initialized");
    }
    host->ReseedRandomForTesting(seed);
}

void TestApplication::RegisterPlayer(const PlayerSpec& spec)
{
    RegisterCharacter(MakeTestCharacter(spec));
}

void TestApplication::SetAllSaintsWakeClock(bahamut::map::AllSaintsWakeClockSample sample)
{
    Runtime().SetAllSaintsWakeClock([sample]()
                                    {
                                        return sample;
                                    });
}

void TestApplication::TickWorld(std::uint64_t nowMillis)
{
    Runtime().TickWorld(nowMillis);
}

void TestApplication::RegisterCharacter(bahamut::map::CharacterCore character)
{
    const std::uint32_t characterId = character.id;
    const auto          existing    = std::find_if(
        characters_.begin(),
        characters_.end(),
        [characterId](const TestChar& fixture)
        {
            return fixture.CharacterId() == characterId;
        });
    if (existing != characters_.end())
    {
        characters_.erase(existing);
    }

    if (bahamut::db::PreparedStmt("DELETE FROM audit_gm WHERE gm_name = ?", character.name) == nullptr)
    {
        throw std::runtime_error("test application could not clear the GM audit identity");
    }
    if (std::find(auditGmNames_.begin(), auditGmNames_.end(), character.name) == auditGmNames_.end())
    {
        auditGmNames_.push_back(character.name);
    }

    TestChar fixture = TestChar::Create(std::move(character));
    characters_.push_back(std::move(fixture));
}

void TestApplication::TrackRuntimeItemIdsForCleanup(std::uint32_t sessionId)
{
    const auto* session = Runtime().Sessions().GetSession(sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        return;
    }

    const auto fixture = std::find_if(characters_.begin(), characters_.end(), [characterId = session->character->id](const TestChar& entry)
                                      {
                                          return entry.CharacterId() == characterId;
                                      });
    if (fixture == characters_.end())
    {
        return;
    }

    for (const auto& package : session->character->itemPackages)
    {
        for (const auto& item : package.items)
        {
            if (item.serverItemId != 0)
            {
                fixture->TrackServerItemIdForCleanup(item.serverItemId);
            }
        }
    }
}

void TestApplication::RegisterMob(const MobSpec& spec)
{
    bahamut::map::MobState& state = Runtime().Mobs().GetOrCreate(spec.actorId);
    state.classId                 = spec.classId;
    state.zoneId                  = spec.zoneId;
    state.homePosition            = spec.homePosition;
    state.position                = spec.homePosition;
    state.roamRadius              = spec.roamRadius;
    state.combatDelayMs           = spec.combatDelayMs;
    state.hp                      = spec.hp;
    state.hpMax                   = spec.hpMax;
    state.isHostile               = true;
    if (spec.allegiance.has_value())
    {
        state.allegiance = spec.allegiance;
    }
    state.currentAIState = bahamut::map::MobAIState::Idle;
}

void TestApplication::RegisterScriptActor(const ScriptActorSpec& spec)
{
    bahamut::map::ScriptActorSpawn spawn;
    spawn.spawnId      = static_cast<std::uint32_t>(scriptActorSpawns_.size()) + 1;
    spawn.actorClassId = spec.actorClassId;
    spawn.uniqueId     = spec.uniqueId;
    spawn.zoneId       = spec.zoneId;
    spawn.position     = spec.position;
    spawn.classPath    = "/Chara/Npc/Populace/PopulaceStandard";
    spawn.className    = "PopulaceStandard";
    scriptActorSpawns_.push_back(std::move(spawn));

    bahamut::map::ScriptActorLookupBuildResult build =
        bahamut::map::BuildScriptActorLookup(scriptActorSpawns_, Runtime().Zones());
    if (!build.Succeeded())
    {
        std::cerr << "TestApplication: RegisterScriptActor failed to build lookup\n";
        return;
    }
    scriptActorLookup_ = std::move(build.lookup);
    Runtime().SetRetainerRuntime(scriptActorLookup_);
}

void TestApplication::AdvanceMobTick(std::uint64_t nowMillis)
{
    Runtime().TickMobs(nowMillis);
}

std::size_t TestApplication::AdvanceMobTickAt(
    std::uint32_t mobActorId,
    std::uint64_t nowMillis)
{
    bahamut::map::MapMobTickResult result =
        Runtime().TickMobAt(mobActorId, nowMillis);
    return result.clientSends.size();
}

void TestApplication::DamageMob(
    std::uint32_t mobActorId,
    std::uint32_t attackerActorId,
    std::uint32_t amount)
{
    static_cast<void>(Runtime().DamageMob(mobActorId, attackerActorId, amount));
}

std::optional<bahamut::map::CharacterPosition> TestApplication::GetMobPosition(
    std::uint32_t actorId) const
{
    const bahamut::map::MobState* state = engine_->Runtime()->Mobs().Get(actorId);
    if (state == nullptr)
    {
        return std::nullopt;
    }
    return state->position;
}

std::optional<bahamut::map::MobAIState> TestApplication::GetMobAIState(
    std::uint32_t actorId) const
{
    const bahamut::map::MobState* state = engine_->Runtime()->Mobs().Get(actorId);
    if (state == nullptr)
    {
        return std::nullopt;
    }
    return state->currentAIState;
}

std::optional<std::uint32_t> TestApplication::GetMobTarget(std::uint32_t actorId) const
{
    const bahamut::map::MobState* state = engine_->Runtime()->Mobs().Get(actorId);
    if (state == nullptr)
    {
        return std::nullopt;
    }
    return state->enmity.TopTarget();
}

bahamut::map::MapRuntime& TestApplication::Runtime()
{
    return *engine_->Runtime();
}

bahamut::map::MapEngine& TestApplication::EngineForTest()
{
    return *engine_;
}

std::size_t TestApplication::ActorSpawnCount()
{
    return Runtime().ForcedInstanceActorSpawnCount();
}

const bahamut::map::MobSpawnPoints& ProductionMobSpawnPoints()
{
    return ProductionMapStaticData()->mobSpawnPoints;
}

const bahamut::map::ZoneRegistry& ProductionZoneRegistry()
{
    return ProductionMapStaticData()->zones;
}

void TestApplication::RebuildEngine()
{
    engine_ = std::make_unique<bahamut::map::MapEngine>(
        ProductionMapConfig(), staticData_);
    bahamut::map::MapEngineTestAccess::SetScriptsRoot(*engine_, scriptsRootOverride_);
    if (engine_->Initialize() != 0)
    {
        throw std::runtime_error("test application could not initialize the production map runtime");
    }
    if (!staticData_)
    {
        return;
    }
    // The shipped rows of the collect fixtures route to the hunt content.
    for (const auto& entry : staticData_->guildleves)
    {
        if (entry.placement && entry.placement->objectiveMode == bahamut::map::data::guildleves::ObjectiveMode::Collect)
        {
            sol::state_view state(bahamut::map::MapEngineTestAccess::LuaHost(*engine_)->RawState());
            state["bahamut"]["guildleve"]["_byId"][entry.guildleveId]["contentScript"] = "content/Stages";
        }
    }
}

std::optional<double> TestApplication::LuaGlobalNumber(const std::string& name) const
{
    const bahamut::lua::LuaHost* host = bahamut::map::MapEngineTestAccess::LuaHost(*engine_);
    if (host == nullptr)
    {
        return std::nullopt;
    }
    return host->GetGlobalNumber(name);
}

std::uint8_t TestApplication::AuditGmCmdThreshold() const
{
    return bahamut::map::ActiveMapSettings().auditGmCmd;
}

void TestApplication::SetAuditGmCmdThreshold(std::uint8_t threshold)
{
    bahamut::map::MapSettings settings = bahamut::map::ActiveMapSettings();
    settings.auditGmCmd                = threshold;
    bahamut::map::SetActiveMapSettings(settings);
}

std::size_t TestApplication::AuditGmInsertCount() const
{
    return ReadAuditGmRows(auditGmNames_).size();
}

std::string TestApplication::AuditGmInsertGmName(std::size_t index) const
{
    const std::vector<AuditGmRow> rows = ReadAuditGmRows(auditGmNames_);
    if (index >= rows.size())
    {
        return {};
    }
    return rows[index].gmName;
}

std::string TestApplication::AuditGmInsertCommand(std::size_t index) const
{
    const std::vector<AuditGmRow> rows = ReadAuditGmRows(auditGmNames_);
    if (index >= rows.size())
    {
        return {};
    }
    return rows[index].command;
}

std::string TestApplication::AuditGmInsertFullString(std::size_t index) const
{
    const std::vector<AuditGmRow> rows = ReadAuditGmRows(auditGmNames_);
    if (index >= rows.size())
    {
        return {};
    }
    return rows[index].fullString;
}

void TestApplication::CleanupAuditGmRows() noexcept
{
    for (const std::string& gmName : auditGmNames_)
    {
        if (bahamut::db::PreparedStmt("DELETE FROM audit_gm WHERE gm_name = ?", gmName) == nullptr)
        {
            std::cerr << "TestApplication: failed to clean GM audit rows\n";
        }
    }
    auditGmNames_.clear();
}

std::optional<std::string> TestApplication::LuaGlobalString(const std::string& name) const
{
    const bahamut::lua::LuaHost* host = bahamut::map::MapEngineTestAccess::LuaHost(*engine_);
    if (host == nullptr)
    {
        return std::nullopt;
    }
    return host->GetGlobalString(name);
}

} // namespace bahamut::test
