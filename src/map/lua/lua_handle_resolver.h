#pragma once

#include "director/mob_spawn_points.h"
#include "guildleve_journal.h"
#include "lua/lua_handles.h"
#include "lua/lua_host.h"
#include "lua_runtime.h"
#include "map_lua_recipe.h"
#include "map_lua_static_actor.h"
#include "session_lifecycle.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

// Synthetic handle id for getWorldManager(). It lives in the 0x5ff8 band so
// it can never collide with a database character id; the first character on
// a fresh install is AUTO_INCREMENT id 1, which a sentinel of 1 would
// shadow. Slots 1-3 are WorldMaster, Debug (system_actor_spawn.h), and the
// Lua instance handle.
inline constexpr std::uint32_t kWorldManagerHandleActorId = 0x5ff80004U;

struct MapLuaZoneEntry;
struct ResolveEntityScope;
struct CallEntityScope;
struct CallResultsScope;
struct RetainerTransferTransaction;

struct MapLuaHandleIntent
{
    lua::LuaHandleKey                target;
    std::string                      name;
    std::vector<lua::LuaHandleValue> arguments;
    std::uint64_t                    sequence                   = 0;
    std::uint64_t                    expectedInstanceGeneration = 0;
    std::uint64_t                    expectedSessionGeneration  = 0;
    std::uint64_t                    expectedEntityIdentity     = 0;
    bool                             hasIdentity                = false;
};

struct MapLuaStatusUpdateIntent
{
    std::uint32_t           ownerActorId               = 0;
    std::uint32_t           statusEffectId             = 0;
    MapLuaStatusUpdateField field                      = MapLuaStatusUpdateField::Duration;
    std::uint64_t           value                      = 0;
    std::uint64_t           sequence                   = 0;
    std::uint64_t           expectedInstanceGeneration = 0;
    std::uint64_t           expectedSessionGeneration  = 0;
    bool                    hasIdentity                = false;
};

struct MapLuaResolverRecordedCall
{
    lua::LuaCallbackTableRecordedCall call;
    std::uint64_t                     sequence                   = 0;
    std::uint64_t                     expectedInstanceGeneration = 0;
    std::uint64_t                     expectedSessionGeneration  = 0;
    std::uint64_t                     expectedEntityIdentity     = 0;
    bool                              hasIdentity                = false;
};

struct MapLuaDispatchContext
{
    const MapSession&                                 session;
    std::uint32_t                                     zoneId             = 0;
    std::uint64_t                                     instanceGeneration = 0;
    std::uint16_t                                     zoneDayMusic       = 0;
    std::span<const MapLuaStaticActorEntry>           staticActors;
    std::span<const MapLuaStaticActorEntry>           worldActors;
    std::span<const lua::LuaCallbackActorLookupEntry> playersInWorld;
    std::span<const MapLuaZoneEntry>                  zones;
    std::optional<MapLuaCurrentTargetEntry>           currentTarget;
    std::span<const std::int32_t>                     zoneEntranceDefaults;
    // Optional map-owned descriptor factory. The factory is invoked once per
    // dispatch, so handle fields are a live projection of the session the
    // dispatch started from rather than a cache carried across dispatches.
    std::function<lua::LuaCallbackArgument()>                              playerDescriptorBuilder;
    std::span<const MapLuaItemEntry>                                       items;
    std::span<const MapContentBattleSpawnPoint>                            mobSpawnPoints;
    std::span<const MapLuaRecipeEntry>                                     recipes;
    std::span<const SynthesisAction>                                       synthesisActions = GetSynthesisActions();
    MapLuaCraftInventoryBatchHandler                                       applyCraftInventoryBatch;
    MapLuaSynthesisSessionHandler                                          synthesisSessionHandler;
    MapLuaResourceMedicineHandler                                          resourceMedicineHandler;
    MapLuaMateriaConversionHandler                                         materiaConversionHandler;
    MapLuaMateriaMeldHandler                                               materiaMeldHandler;
    MapLuaArmoireHandler                                                   armoireHandler;
    MapLuaDolMethodHandler                                                 dolMethodHandler;
    std::function<std::vector<std::uint32_t>(std::uint32_t, bool)>         readRecipeHistory;
    std::function<void(std::uint32_t, std::uint32_t, bool)>                addRecipeHistory;
    std::function<std::vector<GuildlevePublisherDefinition>()>             guildlevePublisherDefinitions;
    std::function<std::vector<MapLuaLocalGuildleveEntry>()>                localGuildlevePublisherDefinitions;
    std::function<std::optional<MapLuaGuildleveDefinition>(std::uint16_t)> guildleveDefinition;
    MapLuaGuildleveRewardHandler                                           guildleveRewardHandler;
    MapLuaGuildleveInteractionHandler                                      guildleveInteractionHandler;
    MapLuaBehestHandler                                                    behestHandler;
    MapLuaBazaarPurchaseHandler                                            bazaarPurchaseHandler;
    MapLuaChocoboIssuanceHandler                                           chocoboIssuanceHandler;
    MapLuaAirshipHandler                                                   airshipHandler;
    MapLuaGrandCompanySupplyHandler                                        grandCompanySupplyHandler;
    MapLuaGrandCompanyPromotionHandler                                     grandCompanyPromotionHandler;
    const MapSessionContainer*                                             sessions = nullptr;
    const PlayerRegistry*                                                  players  = nullptr;
    MapLuaAllSaintsWakeHandler                                             allSaintsWakeHandler;
    MapLuaAllSaintsWakeStateSource                                         allSaintsWakeStateSource;
    MapLuaGrandCompanyEnlistmentHandler                                    grandCompanyEnlistmentHandler;
    // Traits the dispatch source holds through its active class and level;
    // hasTrait answers these in addition to explicitly acquired ids.
    std::vector<std::int32_t> derivedTraitIds;
    // Read-only; flagged-status queries on a player match its catalog flags.
    const StatusEffectCatalog* statusEffectCatalog = nullptr;
};

class MapLuaHandleResolver : public lua::LuaHandleResolver
{
public:
    explicit MapLuaHandleResolver(MapLuaDispatchContext context);

    [[nodiscard]] std::optional<lua::LuaHandleValue> ResolveEntity(
        lua::LuaEntityKey key) const override;
    [[nodiscard]] std::optional<lua::LuaHandleValue> ResolveQuest(
        lua::LuaQuestKey key) const override;
    [[nodiscard]] std::optional<lua::LuaHandleValue> ResolveZone(
        lua::LuaZoneKey key) const override;
    [[nodiscard]] std::optional<lua::LuaHandleValue> ResolveStatus(
        lua::LuaStatusKey key) const override;
    [[nodiscard]] std::optional<lua::LuaHandleValue> CallEntityMethod(
        lua::LuaEntityKey                    key,
        std::string_view                     name,
        std::span<const lua::LuaHandleValue> arguments) const override;
    [[nodiscard]] std::optional<std::vector<lua::LuaHandleValue>> CallEntityMethodResults(
        lua::LuaEntityKey                    key,
        std::string_view                     name,
        std::span<const lua::LuaHandleValue> arguments) const override;
    [[nodiscard]] std::optional<lua::LuaHandleValue> CallQuestMethod(
        lua::LuaQuestKey                     key,
        std::string_view                     name,
        std::span<const lua::LuaHandleValue> arguments) const override;
    [[nodiscard]] std::optional<lua::LuaHandleValue> CallZoneMethod(
        lua::LuaZoneKey                      key,
        std::string_view                     name,
        std::span<const lua::LuaHandleValue> arguments) const override;
    [[nodiscard]] std::optional<lua::LuaHandleValue> CallStatusMethod(
        lua::LuaStatusKey                    key,
        std::string_view                     name,
        std::span<const lua::LuaHandleValue> arguments) const override;
    [[nodiscard]] std::optional<lua::LuaHandleValue> CallGlobalMethod(
        std::string_view                     name,
        std::span<const lua::LuaHandleValue> arguments) const override;
    [[nodiscard]] bool HasMethod(
        lua::LuaHandleKey key,
        std::string_view  name) const override;
    [[nodiscard]] std::optional<std::uint64_t> HandleIdentity(
        lua::LuaHandleKey key) const override;
    [[nodiscard]] bool SetField(
        lua::LuaHandleKey                      key,
        std::span<const lua::LuaHandlePathKey> path,
        std::string_view                       name,
        const lua::LuaHandleValue&             value) const override;

    [[nodiscard]] std::vector<MapLuaStatusUpdateIntent>          StatusUpdateIntents() const;
    [[nodiscard]] std::vector<MapLuaResolverRecordedCall>        OrderedRecordedCalls() const;
    [[nodiscard]] std::vector<lua::LuaCallbackTableRecordedCall> RecordedCalls() const;
    [[nodiscard]] std::optional<CharacterPosition>               PendingPlayerPosition() const;
    // Retainer transfers the script saved this dispatch, in order. The
    // storage is already changed; the caller applies each into the live session.
    [[nodiscard]] std::vector<std::shared_ptr<const RetainerTransferTransaction>> SavedRetainerTransfers() const;
    // The transfer whose save reply was lost, if any. The caller holds the
    // session and reconciles it through SaveRetainerTransfer.
    [[nodiscard]] std::shared_ptr<RetainerTransferTransaction> UnknownRetainerTransfer() const;

private:
    friend struct ResolveEntityScope;
    friend struct CallEntityScope;
    friend struct CallResultsScope;

    struct Impl;
    std::shared_ptr<Impl> impl_;
};

[[nodiscard]] lua::LuaCoroutineOwnership MakeMapLuaCoroutineOwnership(
    std::uint64_t          sessionId,
    std::uint64_t          sessionGeneration,
    std::uint32_t          playerId,
    std::uint32_t          zoneId,
    std::uint64_t          instanceGeneration,
    lua::LuaHandleWaitKind waitKind,
    std::uint64_t          scriptGeneration);

[[nodiscard]] std::uint32_t MakeMapLuaContentAreaHandleActorId(
    std::uint32_t contentAreaId) noexcept;

} // namespace bahamut::map
