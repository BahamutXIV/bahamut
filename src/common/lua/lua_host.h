#pragma once

#include "lua/lua_handles.h"
#include "lua/script_resolver.h"
#include "lua/wait_reason.h"

#include <sol/forward.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::lua
{

struct LuaCallbackTableFunction;
class LuaCache;

// Installs the LuaJIT bit global; false when the library is unavailable.
[[nodiscard]] bool InstallBitLibrary(sol::state& state);

enum class LuaCallbackArgumentType
{
    Nil,
    Boolean,
    Number,
    String,
    Table,
    ActorId,
    ItemRef,
    Handle
};

enum class LuaCallbackTableFieldKey
{
    Name,
    Integer
};

struct LuaCallbackTableField
{
    LuaCallbackTableFieldKey              key = LuaCallbackTableFieldKey::Name;
    std::string                           name;
    std::int32_t                          integerKey  = 0;
    LuaCallbackArgumentType               type        = LuaCallbackArgumentType::Nil;
    bool                                  boolValue   = false;
    double                                numberValue = 0.0;
    std::string                           stringValue;
    LuaHandleKey                          handleKey;
    std::vector<LuaHandlePathKey>         handlePath;
    std::vector<LuaCallbackTableField>    tableFields;
    std::vector<LuaCallbackTableFunction> tableFunctions;

    [[nodiscard]] static LuaCallbackTableField Nil(std::string name);
    [[nodiscard]] static LuaCallbackTableField Boolean(std::string name, bool value);
    [[nodiscard]] static LuaCallbackTableField Number(std::string name, double value);
    [[nodiscard]] static LuaCallbackTableField NumberIndex(std::int32_t key, double value);
    [[nodiscard]] static LuaCallbackTableField String(std::string name, std::string value);
    [[nodiscard]] static LuaCallbackTableField Table(
        std::string                        name,
        std::vector<LuaCallbackTableField> fields);
    [[nodiscard]] static LuaCallbackTableField Table(
        std::string                           name,
        std::vector<LuaCallbackTableFunction> functions);
    [[nodiscard]] static LuaCallbackTableField Table(
        std::string                           name,
        std::vector<LuaCallbackTableField>    fields,
        std::vector<LuaCallbackTableFunction> functions);
};

enum class LuaCallbackTableFunctionMode
{
    Constant,
    BooleanForNumberArgumentSet,
    NumberForNumberArgumentMap,
    NumberForStringArgumentMap,
    RecordCall,
    RecordCallAndAddQuestLookup,
    RecordCallWithLeadingNumber,
    RecordCallWithOwnerActorId,
    RecordCallWithLeadingNumberReturnGeneratedActor,
    RecordGlobalCallReturnActorLookupByNumberArgument,
    RecordCallReturnTable,
    ActorLookupByName,
    ActorLookupById,
    ActorLookupByLookupKey,
    BooleanForQuestLookupByNameOrId,
    QuestLookupByNameOrId,
    ItemPackageLookupById,
    ItemLookupById,
    GuildleveLookupById,
    StatusEffectLookupById,
    RecipeLookupById,
    RecipeLookupByMats,
    RecipeToMatIdTable,
    RecipesToItemIdTable,
    RecordGlobalCall,
    RecordGlobalCallWithLeadingNumber,
    HandleResolverCall
};

struct LuaCallbackActorLookupEntry
{
    std::string   name;
    std::uint32_t actorId      = 0;
    std::uint32_t actorClassId = 0;
    // Map-owned source identity; invisible to Lua and optional for catalog projections that carry none.
    std::uint64_t                               sourceIdentity = 0;
    std::int32_t                                lookupKey      = 0;
    bool                                        hasPosition    = false;
    double                                      positionX      = 0.000;
    double                                      positionY      = 0.000;
    double                                      positionZ      = 0.000;
    double                                      rotation       = 0.000;
    std::uint32_t                               zoneId         = 0;
    std::string                                 className;
    std::string                                 privateAreaName;
    std::uint32_t                               privateAreaType      = 0;
    std::uint32_t                               hp                   = 0;
    std::uint32_t                               hpMax                = 0;
    std::uint32_t                               mp                   = 0;
    std::uint32_t                               mpMax                = 0;
    std::uint32_t                               tp                   = 0;
    bool                                        isAlive              = true;
    bool                                        hasVariableAccessors = false;
    std::vector<std::pair<std::string, double>> characterVars;
    std::vector<std::pair<std::string, double>> localVars;
    std::vector<std::string>                    globalCallFunctionNamesWithActorId;
};

struct LuaCallbackQuestLookupEntry
{
    std::string                  name;
    std::uint32_t                actorId      = 0;
    std::uint32_t                questId      = 0;
    std::uint32_t                currentPhase = 0;
    std::uint32_t                questFlags   = 0;
    std::array<std::uint16_t, 4> counters{};
    std::uint32_t                npcLsFrom    = 0;
    std::uint32_t                npcLsMsgStep = 0;
    std::vector<std::string>     globalCallFunctionNamesWithActorId;
};

struct LuaCallbackStatusEffectLookupEntry
{
    std::uint32_t statusEffectId = 0;
    std::uint16_t statusId       = 0;
    std::uint32_t duration       = 0;
    std::uint64_t magnitude      = 0;
    std::uint32_t tick           = 0;
    std::uint8_t  tier           = 0;
    std::uint64_t extra          = 0;
};

struct LuaCallbackItemEntry
{
    std::uint32_t itemId = 0;
    std::string   name;
    std::string   category;
    std::uint32_t maxStack           = 0;
    std::int32_t  sellPrice          = 0;
    bool          isRare             = false;
    bool          isExclusive        = false;
    std::int32_t  mainSkill          = 0;
    std::uint32_t durability         = 0;
    std::int32_t  equipmentLevel     = -1;
    bool          isRepairable       = false;
    std::uint32_t npcRepairPrice     = 0;
    std::uint32_t repairItem         = 0;
    std::uint32_t repairItemQuantity = 0;
    std::int32_t  repairSkill        = 0;
    std::int32_t  repairLevel        = 0;
};

struct LuaCallbackGuildleveGatherSource
{
    std::uint32_t               catalogPointId = 0;
    std::uint32_t               actorClassId   = 0;
    std::uint8_t                aimSlot        = 0;
    double                      x = 0, y = 0, z = 0, radius = 0;
    std::array<std::uint8_t, 5> gradeByDifficulty{};
};

struct LuaCallbackGuildleveRunner
{
    std::uint32_t                      battleNpcId     = 0;
    std::uint16_t                      fleeAt          = 0;
    std::uint8_t                       hpAtMost        = 0;
    double                             speedMultiplier = 1.0;
    std::vector<std::array<double, 3>> path;
    std::uint16_t                      stage  = 0;
    std::uint8_t                       marker = 0;
};

struct LuaCallbackGuildleveRevealPair
{
    std::vector<std::uint32_t> decoys;
    std::vector<std::uint32_t> revealed;
};

// Trigger is 0 health, 1 kills, 2 aims, 3 aim, 4 point. aimSlot and point are 0-based, and countIds
// are that aim's members.
struct LuaCallbackGuildleveAdd
{
    std::vector<std::uint32_t> ids;
    std::vector<std::uint32_t> repeatIds;
    std::vector<std::uint32_t> countIds;
    std::uint8_t               trigger         = 0;
    std::uint32_t              watch           = 0;
    std::uint8_t               hpAtMost        = 0;
    std::uint8_t               aimSlot         = 0;
    std::uint16_t              atLeast         = 0;
    std::uint16_t              cooldown        = 0;
    bool                       onDeath         = false;
    bool                       holdsCompletion = false;
    std::uint8_t               point           = 0;
    // The 0-based aim this rule credits when its spawns fall, or 255 for none.
    std::uint8_t creditAim = 255;
};

// credit and after are 0-based, or 255 for none.
struct LuaCallbackGuildlevePoint
{
    std::array<double, 3>      position{};
    bool                       proximity = false;
    double                     radius    = 0;
    std::uint8_t               chance    = 100;
    std::uint8_t               credit    = 255;
    std::vector<std::uint32_t> ids;
    std::vector<std::uint32_t> trapIds;
    std::uint8_t               after       = 255;
    bool                       needsSupply = false;
    bool                       protect     = false;
};

// command is the content command variation, or 0 for none.
struct LuaCallbackGuildleveSupply
{
    std::vector<std::uint32_t> ids;
    std::uint8_t               maximum = 1;
    std::uint32_t              command = 0;
};

struct LuaCallbackGuildleveSurviveWave
{
    std::uint16_t                           at = 0;
    std::vector<std::vector<std::uint32_t>> choices;
};

struct LuaCallbackGuildleveSurvive
{
    std::uint16_t                                seconds = 0;
    double                                       radius  = 0;
    std::array<double, 3>                        position{};
    std::vector<LuaCallbackGuildleveSurviveWave> waves;
    std::vector<std::uint32_t>                   finalIds;
};

// aimSlot is the 0-based aim the ally stands for, or 255 for none. That aim is credited once
// every creditAfter member has fallen.
struct LuaCallbackGuildleveAlly
{
    std::uint32_t              battleNpcId = 0;
    bool                       failOnDeath = false;
    std::uint8_t               aimSlot     = 255;
    std::vector<std::uint32_t> creditAfter;
};

struct LuaCallbackGuildleveDrop
{
    std::uint8_t  aimSlot       = 0;
    std::uint8_t  chancePercent = 100;
    std::uint16_t minimum       = 1;
    std::uint16_t maximum       = 1;
};

struct LuaCallbackGuildleveEntry
{
    std::uint32_t                                 guildleveId      = 0;
    std::uint32_t                                 classType        = 0;
    std::uint32_t                                 location         = 0;
    std::uint16_t                                 level            = 0;
    std::uint32_t                                 aetheryte        = 0;
    std::uint32_t                                 plateId          = 0;
    std::uint32_t                                 borderId         = 0;
    std::uint32_t                                 objective        = 0;
    std::uint32_t                                 partyRecommended = 0;
    std::uint32_t                                 targetLocation   = 0;
    std::uint32_t                                 markerZoneId     = 0;
    std::uint32_t                                 authority        = 0;
    std::uint8_t                                  timeLimit        = 0;
    std::uint32_t                                 skill            = 0;
    std::uint8_t                                  favorCount       = 0;
    std::int8_t                                   aim1             = 0;
    std::int8_t                                   aim2             = 0;
    std::int8_t                                   aim3             = 0;
    std::int8_t                                   aim4             = 0;
    std::uint32_t                                 item1            = 0;
    std::uint32_t                                 item2            = 0;
    std::uint32_t                                 item3            = 0;
    std::uint32_t                                 item4            = 0;
    std::uint32_t                                 mob1             = 0;
    std::uint32_t                                 mob2             = 0;
    std::uint32_t                                 mob3             = 0;
    std::uint32_t                                 mob4             = 0;
    std::vector<LuaCallbackGuildleveGatherSource> gatheringSources;
    // Circle-anchor and kill-target battle npc ids; empty ids are not published.
    std::vector<std::uint32_t> markerIds;
    std::vector<std::uint32_t> spawnIds;
    // Optional director blocks, absent for plain definitions.
    bool                                        aimIncludesEarlier = false;
    std::vector<std::vector<std::uint32_t>>     stages;
    std::optional<LuaCallbackGuildleveRunner>   runner;
    std::uint8_t                                realPairs = 0;
    std::vector<LuaCallbackGuildleveRevealPair> revealPairs;
    std::vector<LuaCallbackGuildleveDrop>       drops;
    std::vector<std::uint8_t>                   stageMarkers;
    std::vector<LuaCallbackGuildleveRunner>     runners;
    std::vector<LuaCallbackGuildleveAdd>        adds;
    std::vector<LuaCallbackGuildleveAlly>       allies;
    std::vector<LuaCallbackGuildlevePoint>      points;
    std::optional<LuaCallbackGuildleveSupply>   supply;
    std::optional<LuaCallbackGuildleveSurvive>  survive;
    // Faction leves only: the faction (1 to 3) and the credits a claim pays and an accept costs.
    std::uint8_t  factionId           = 0;
    std::uint16_t factionCreditReward = 0;
    std::uint16_t factionCreditCost   = 0;
    // The accept's levequest gil and the offer items a claim grants, for the camp detail.
    std::uint32_t levequestGil    = 0;
    std::uint32_t rewardItem1     = 0;
    std::uint32_t rewardQuantity1 = 0;
    std::uint32_t rewardItem2     = 0;
    std::uint32_t rewardQuantity2 = 0;
    // True for a leve with no star choice: it runs at one difficulty and is never lowered.
    bool fixedDifficulty = false;
    // True for a leve held back from every offer and start.
    bool heldBack = false;
};

// One synthesis recipe row exposed through Lua callbacks.
struct LuaCallbackRecipeEntry
{
    std::uint32_t                id               = 0;
    std::uint32_t                resultItemId     = 0;
    std::uint32_t                resultQuantity   = 0;
    std::uint32_t                crystalId1       = 0;
    std::uint32_t                crystalQuantity1 = 0;
    std::uint32_t                crystalId2       = 0;
    std::uint32_t                crystalQuantity2 = 0;
    std::array<std::uint32_t, 8> materials{};
    std::string                  job;
    std::uint8_t                 level = 0;
};

struct LuaCallbackItemPackageLookupItem
{
    std::uint32_t itemId     = 0;
    std::uint32_t quantity   = 0;
    std::uint16_t quality    = 0;
    std::uint32_t durability = 0;
};

struct LuaCallbackItemPackageLookupEntry
{
    std::uint16_t                                 packageId = 0;
    std::uint16_t                                 capacity  = 0;
    std::vector<LuaCallbackItemPackageLookupItem> items;
    // Accumulating packages reuse an existing item and quality row.
    bool accumulatesByKey = false;
};

struct LuaCallbackTableFunction
{
    std::string                                     name;
    LuaCallbackTableFunctionMode                    mode        = LuaCallbackTableFunctionMode::Constant;
    LuaCallbackArgumentType                         returnType  = LuaCallbackArgumentType::Nil;
    bool                                            boolValue   = false;
    double                                          numberValue = 0.0;
    std::string                                     stringValue;
    std::vector<std::int32_t>                       numberArgumentSet;
    std::vector<std::pair<std::string, double>>     stringNumberArgumentMap;
    std::vector<LuaCallbackActorLookupEntry>        actorLookupEntries;
    std::vector<LuaCallbackQuestLookupEntry>        questLookupEntries;
    std::vector<LuaCallbackItemPackageLookupEntry>  itemPackageLookupEntries;
    std::vector<LuaCallbackItemEntry>               itemEntries;
    std::vector<LuaCallbackGuildleveEntry>          guildleveEntries;
    std::vector<LuaCallbackStatusEffectLookupEntry> statusEffectLookupEntries;
    std::vector<LuaCallbackRecipeEntry>             recipeEntries;
    std::vector<std::string>                        recordCallTableFunctionNames;
    std::vector<LuaCallbackTableField>              tableFields;
    std::vector<LuaCallbackTableFunction>           tableFunctions;
    double                                          leadingNumber         = 0.0;
    bool                                            recordReturnedActorId = false;

    [[nodiscard]] static LuaCallbackTableFunction Nil(std::string name);
    [[nodiscard]] static LuaCallbackTableFunction Boolean(std::string name, bool value);
    [[nodiscard]] static LuaCallbackTableFunction Number(std::string name, double value);
    [[nodiscard]] static LuaCallbackTableFunction String(std::string name, std::string value);
    [[nodiscard]] static LuaCallbackTableFunction BooleanForNumberArgumentSet(
        std::string               name,
        std::vector<std::int32_t> values);
    [[nodiscard]] static LuaCallbackTableFunction NumberForNumberArgumentMap(
        std::string               name,
        std::vector<std::int32_t> values);
    [[nodiscard]] static LuaCallbackTableFunction NumberForStringArgumentMap(
        std::string                                 name,
        std::vector<std::pair<std::string, double>> values);
    [[nodiscard]] static LuaCallbackTableFunction RecordCall(std::string name);
    [[nodiscard]] static LuaCallbackTableFunction RecordCallAndAddQuestLookup(
        std::string                              name,
        std::vector<LuaCallbackQuestLookupEntry> entries);
    [[nodiscard]] static LuaCallbackTableFunction RecordCallWithLeadingNumber(
        std::string name,
        double      value);
    // Drops matching colon-self and prepends the owner actor id for routing.
    [[nodiscard]] static LuaCallbackTableFunction RecordCallWithOwnerActorId(
        std::string name,
        double      actorId);
    [[nodiscard]] static LuaCallbackTableFunction RecordCallWithLeadingNumberReturnGeneratedActor(
        std::string              name,
        double                   leadingNumber,
        double                   actorIdBase,
        std::vector<std::string> actorFunctionNames = {});
    [[nodiscard]] static LuaCallbackTableFunction RecordGlobalCallReturnActorLookupByNumberArgument(
        std::string                              name,
        std::vector<LuaCallbackActorLookupEntry> entries);
    [[nodiscard]] static LuaCallbackTableFunction RecordCallReturnTable(
        std::string                           name,
        std::vector<LuaCallbackTableField>    fields,
        std::vector<LuaCallbackTableFunction> functions,
        bool                                  recordReturnedActorId = false);
    [[nodiscard]] static LuaCallbackTableFunction RecordGlobalCall(std::string name);
    [[nodiscard]] static LuaCallbackTableFunction RecordGlobalCallWithLeadingNumber(
        std::string name,
        double      value);
    [[nodiscard]] static LuaCallbackTableFunction ActorLookupByName(
        std::string                              name,
        std::vector<LuaCallbackActorLookupEntry> entries);
    [[nodiscard]] static LuaCallbackTableFunction ActorLookupById(
        std::string                              name,
        std::vector<LuaCallbackActorLookupEntry> entries);
    [[nodiscard]] static LuaCallbackTableFunction ActorLookupByLookupKey(
        std::string                              name,
        std::vector<LuaCallbackActorLookupEntry> entries);
    [[nodiscard]] static LuaCallbackTableFunction BooleanForQuestLookupByNameOrId(
        std::string                              name,
        std::vector<LuaCallbackQuestLookupEntry> entries);
    [[nodiscard]] static LuaCallbackTableFunction QuestLookupByNameOrId(
        std::string                              name,
        std::vector<LuaCallbackQuestLookupEntry> entries);
    [[nodiscard]] static LuaCallbackTableFunction ItemPackageLookupById(
        std::string                                    name,
        std::vector<LuaCallbackItemPackageLookupEntry> entries,
        std::vector<std::string>                       functionNames,
        std::vector<LuaCallbackItemEntry>              itemEntries = {});
    [[nodiscard]] static LuaCallbackTableFunction ItemLookupById(
        std::string                       name,
        std::vector<LuaCallbackItemEntry> entries);
    [[nodiscard]] static LuaCallbackTableFunction GuildleveLookupById(
        std::string                            name,
        std::vector<LuaCallbackGuildleveEntry> entries);
    [[nodiscard]] static LuaCallbackTableFunction StatusEffectLookupById(
        std::string                                     name,
        std::vector<LuaCallbackStatusEffectLookupEntry> entries);
    [[nodiscard]] static LuaCallbackTableFunction RecipeLookupById(
        std::string                         name,
        std::vector<LuaCallbackRecipeEntry> entries);
    // Materials match as an order-independent multiset.
    [[nodiscard]] static LuaCallbackTableFunction RecipeLookupByMats(
        std::string                         name,
        std::vector<LuaCallbackRecipeEntry> entries);
    [[nodiscard]] static LuaCallbackTableFunction RecipeToMatIdTable(std::string name);
    [[nodiscard]] static LuaCallbackTableFunction RecipesToItemIdTable(std::string name);
    [[nodiscard]] static LuaCallbackTableFunction HandleResolverCall(std::string name);
    [[nodiscard]] static LuaCallbackTableFunction Table(
        std::string                           name,
        std::vector<LuaCallbackTableFunction> functions);
    [[nodiscard]] static LuaCallbackTableFunction Table(
        std::string                           name,
        std::vector<LuaCallbackTableField>    fields,
        std::vector<LuaCallbackTableFunction> functions);
};

struct LuaCallbackArgument
{
    LuaCallbackArgumentType                type             = LuaCallbackArgumentType::Nil;
    bool                                   boolValue        = false;
    double                                 numberValue      = 0.0;
    std::uint32_t                          actorId          = 0;
    std::uint8_t                           itemRefUnknown   = 0;
    std::uint8_t                           itemRefSlot      = 0;
    std::uint8_t                           itemRefPackageId = 0;
    std::string                            stringValue;
    LuaHandleKey                           handleKey;
    std::vector<LuaHandlePathKey>          handlePath;
    std::shared_ptr<LuaHandleResolverSlot> handleResolverSlot;
    std::vector<LuaCallbackTableField>     tableFields;
    std::vector<LuaCallbackTableFunction>  tableFunctions;
    // Installs write-through player variable accessors over these seed values.
    bool                                        installVarAccessors = false;
    std::vector<std::pair<std::string, double>> varAccessorCharacterVars;
    std::vector<std::pair<std::string, double>> varAccessorLocalVars;
    // Installs completed quest accessors over this seed.
    bool                      installCompletedQuestAccessors = false;
    std::vector<std::int32_t> completedQuestAccessorSeed;

    [[nodiscard]] static LuaCallbackArgument Nil();
    [[nodiscard]] static LuaCallbackArgument Boolean(bool value);
    [[nodiscard]] static LuaCallbackArgument Number(double value);
    [[nodiscard]] static LuaCallbackArgument String(std::string value);
    [[nodiscard]] static LuaCallbackArgument ActorId(std::uint32_t value);
    [[nodiscard]] static LuaCallbackArgument ItemRef(
        std::uint32_t actorId,
        std::uint8_t  unknown,
        std::uint8_t  slot,
        std::uint8_t  packageId);
    [[nodiscard]] static LuaCallbackArgument Handle(
        LuaHandleKey                           key,
        std::shared_ptr<LuaHandleResolverSlot> resolverSlot = {});
    [[nodiscard]] static LuaCallbackArgument Table(std::vector<LuaCallbackTableFunction> functions);
    [[nodiscard]] static LuaCallbackArgument Table(
        std::vector<LuaCallbackTableField>    fields,
        std::vector<LuaCallbackTableFunction> functions);
};

enum class LuaHostError
{
    None,
    ScriptResolveFailed,
    ScriptLoadFailed,
    ScriptCallFailed,
    MissingGlobal,
    CoroutineCreateFailed,
    CoroutineFailed,
    InvalidWaitReason
};

struct LuaHostStatus
{
    LuaHostError          error        = LuaHostError::None;
    LuaScriptResolveError resolveError = LuaScriptResolveError::None;
    std::string           message;

    [[nodiscard]] bool Succeeded() const;
};

struct LuaCallbackResult
{
    LuaHostError                     error        = LuaHostError::None;
    LuaScriptResolveError            resolveError = LuaScriptResolveError::None;
    std::string                      message;
    std::vector<LuaCallbackArgument> returnValues;

    [[nodiscard]] bool Succeeded() const;
};

struct LuaCallbackTableNumberField
{
    std::string           name;
    std::optional<double> value;
};

struct LuaCallbackTableRecordedCall
{
    std::string                      name;
    std::vector<LuaCallbackArgument> arguments;
};

struct LuaCallbackTableReadResult
{
    LuaHostError                              error        = LuaHostError::None;
    LuaScriptResolveError                     resolveError = LuaScriptResolveError::None;
    std::string                               message;
    std::vector<LuaCallbackTableNumberField>  numberFields;
    std::vector<LuaCallbackTableRecordedCall> recordedCalls;

    [[nodiscard]] bool Succeeded() const;
};

struct LuaCoroutineResult
{
    LuaHostError                              error       = LuaHostError::None;
    std::uint64_t                             coroutineId = 0;
    bool                                      completed   = false;
    std::optional<LuaWaitReason>              waitReason;
    std::optional<double>                     numberValue;
    std::optional<std::string>                stringValue;
    std::optional<std::string>                alternateStringValue;
    std::optional<std::uint32_t>              actorIdValue;
    std::vector<LuaCallbackArgument>          returnValues;
    std::vector<LuaCallbackTableNumberField>  numberFields;
    std::vector<LuaCallbackTableRecordedCall> recordedCalls;
    std::string                               message;

    [[nodiscard]] bool Succeeded() const;
};

class LuaHost
{
public:
    explicit LuaHost(std::filesystem::path scriptsRoot);
    ~LuaHost();

    LuaHost(const LuaHost&)            = delete;
    LuaHost& operator=(const LuaHost&) = delete;
    // The hot reloader retains this object's address.
    LuaHost(LuaHost&&)            = delete;
    LuaHost& operator=(LuaHost&&) = delete;

    [[nodiscard]] const LuaScriptResolver& Resolver() const;

    // Map-facing typed-handle resolver interface. Handle payloads are immutable
    // snapshots, while Lua proxies resolve them afresh on every field read.
    void                                  SetHandleResolver(std::shared_ptr<const LuaHandleResolver> resolver);
    [[nodiscard]] LuaHandleRuntime&       Handles();
    [[nodiscard]] const LuaHandleRuntime& Handles() const;

    // Startup fails when any required registry script fails to load.
    [[nodiscard]] std::span<const std::string> StartupLoadFailures() const;
    [[nodiscard]] bool                         StartupSucceeded() const;

    [[nodiscard]] LuaHostStatus RequireModule(std::string_view moduleName);
    [[nodiscard]] LuaHostStatus PreloadGlobalScript();
    [[nodiscard]] LuaHostStatus LoadScript(std::string_view scriptPath);
    // Loads once per normalized path and caches the returned table or environment.
    // Keys are lowercase paths without the scripts prefix or Lua suffix.
    [[nodiscard]] LuaHostStatus LoadScriptCached(std::string_view scriptPath);
    [[nodiscard]] LuaHostStatus EnsureZoneLoaded(std::string_view zoneName);
    [[nodiscard]] LuaHostStatus ExecuteScriptFile(const std::filesystem::path& path);
    // Applies one explicit script change through the same transaction as hot
    // reload. The path is relative to scripts/ and names a Lua file directly in
    // globals, or at any depth in quests, instances or directors.
    [[nodiscard]] LuaHostStatus ReloadScriptFile(std::string_view scriptPath);
    [[nodiscard]] LuaHostStatus ClearNpcZoneEntries(std::string_view zoneName);
    [[nodiscard]] LuaHostStatus ClearNpcEntriesFromSource(std::string_view sourcePath);
    [[nodiscard]] LuaHostStatus ClearQuestEntriesFromSource(std::string_view sourcePath);
    // Clears one cached script by normalized logical key.
    void ClearScriptCacheEntry(std::string_view scriptPath);
    // Clears one cached script from its repository-relative source path.
    void ClearScriptCacheEntriesFromSource(std::string_view sourcePath);

    // Clears dirty module targets so their override chains rebuild lazily.
    [[nodiscard]] std::size_t DrainModuleDirtyTargets();
    // Module loads stage registrations until commit; abort discards the stage.
    LuaHostStatus BeginModuleReload(std::string_view moduleName);
    LuaHostStatus CommitModuleReload(std::string_view moduleName);
    LuaHostStatus AbortModuleReload(std::string_view moduleName);
    // Returns unresolved override targets formatted as "<module>: <path>".
    [[nodiscard]] std::vector<std::string> UnresolvedModuleOverrideTargets();

    // Enables development hot reload; Tick applies queued changes.
    void               EnableHotReload(bool enabled);
    [[nodiscard]] bool IsHotReloadEnabled() const;
    std::size_t        Tick();

    // Supplies the consumer-owned cache cleared by hot reload.
    void SetLuaCache(LuaCache* cache);

    // Fires after reloaded settings are published to this state.
    void SetSettingsReloadedCallback(std::function<void()> callback);

    // Raw state access is limited to publishing, caching, and test hooks.
    [[nodiscard]] lua_State* RawState() const;
    // Test hook: the same seed and same ordered draws are reproducible within
    // this host; production construction remains independently seeded.
    void                        ReseedRandomForTesting(std::uint64_t seed);
    [[nodiscard]] LuaHostStatus SetGlobalCallbackFunction(
        const LuaCallbackTableFunction& function);
    [[nodiscard]] LuaHostStatus ClearGlobal(std::string_view globalName);
    [[nodiscard]] LuaHostStatus CallGlobalFunction(std::string_view functionName);
    [[nodiscard]] LuaHostStatus CallGlobalFunction(
        std::string_view                     functionName,
        std::span<const LuaCallbackArgument> arguments);
    [[nodiscard]] LuaCallbackTableReadResult CallGlobalFunctionAndReadArgumentTable(
        std::string_view                     functionName,
        std::span<const LuaCallbackArgument> arguments,
        std::size_t                          argumentIndex,
        std::span<const std::string_view>    numberFieldNames);
    // Calls an already resolved function without a global lookup.
    [[nodiscard]] LuaCallbackResult CallFunctionWithResult(
        const sol::function&                 function,
        std::span<const LuaCallbackArgument> arguments);
    [[nodiscard]] bool HasCachedQuestById(std::uint32_t questId) const;
    [[nodiscard]] bool HasCachedDirectorEntity(std::string_view classPath) const;
    // Resolves a module table member; returns nil on any miss.
    [[nodiscard]] sol::function ResolveFunctionFromQuestById(
        std::uint32_t    questId,
        std::string_view functionName);
    [[nodiscard]] sol::function ResolveFunctionFromDirectorEntity(
        std::string_view classPath,
        std::string_view functionName);
    [[nodiscard]] sol::function ResolveFunctionFromActorTemplate(
        std::string_view scriptPath,
        std::string_view functionName);
    [[nodiscard]] sol::function ResolveFunctionFromScriptCache(
        std::string_view scriptPath,
        std::string_view functionName);
    [[nodiscard]] std::optional<double>      GetGlobalNumber(std::string_view globalName) const;
    [[nodiscard]] std::optional<bool>        GetGlobalBoolean(std::string_view globalName) const;
    [[nodiscard]] std::optional<std::string> GetGlobalString(
        std::string_view globalName) const;
    [[nodiscard]] LuaCoroutineResult StartGlobalCoroutine(
        std::string_view                     functionName,
        std::span<const LuaCallbackArgument> arguments);
    [[nodiscard]] LuaCoroutineResult StartCoroutineAndReadArgumentTable(
        const sol::function&                 function,
        std::span<const LuaCallbackArgument> arguments,
        std::size_t                          argumentIndex,
        std::span<const std::string_view>    numberFieldNames,
        std::optional<std::size_t>           callbackRootArgumentIndex = std::nullopt);
    [[nodiscard]] LuaCoroutineResult ResumeCoroutine(
        std::uint64_t                        coroutineId,
        std::span<const LuaCallbackArgument> arguments);
    [[nodiscard]] LuaCoroutineResult ResumeCoroutine(
        std::uint64_t                        coroutineId,
        std::span<const LuaCallbackArgument> arguments,
        const LuaCoroutineOwnership&         owner);
    [[nodiscard]] LuaHostStatus SetCoroutineOwnership(
        std::uint64_t                coroutineId,
        const LuaCoroutineOwnership& owner);
    [[nodiscard]] LuaHostStatus SetCoroutineResolver(
        std::uint64_t                            coroutineId,
        std::shared_ptr<const LuaHandleResolver> resolver);
    // Validate ownership and generation before replacing a parked coroutine's
    // resolver slot. Callers use this at a resume boundary so rejected work
    // cannot mutate the retained context.
    [[nodiscard]] LuaHostStatus SetCoroutineResolverChecked(
        std::uint64_t                            coroutineId,
        std::shared_ptr<const LuaHandleResolver> resolver,
        const LuaCoroutineOwnership*             owner = nullptr);
    [[nodiscard]] std::optional<LuaCoroutineOwnership> CoroutineOwnership(
        std::uint64_t coroutineId) const;
    [[nodiscard]] std::size_t CancelCoroutinesBeforeGeneration(
        std::uint64_t                                        generation,
        std::function<void(std::uint64_t, std::string_view)> callback = {});
    [[nodiscard]] std::uint64_t ScriptGeneration() const;
    [[nodiscard]] bool          HasCoroutine(std::uint64_t coroutineId) const;
    [[nodiscard]] LuaHostStatus ReleaseCoroutine(std::uint64_t coroutineId);

private:
    [[nodiscard]] LuaCoroutineResult ResumeCoroutineChecked(
        std::uint64_t                        coroutineId,
        std::span<const LuaCallbackArgument> arguments,
        const LuaCoroutineOwnership*         owner);

    struct Impl;

    std::unique_ptr<Impl> impl_;
};

} // namespace bahamut::lua
