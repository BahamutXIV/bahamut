#pragma once

// Fixtures and helpers shared by two or more map_runtime test domains.
// A helper used by a single domain stays private to that domain's
// translation unit; anything here carries external linkage so the split
// sources share one definition instead of duplicating internal-linkage
// copies.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "actor/character_persistence.h"
#include "actor/quest_broadcast.h"
#include "actor/quest_enpc_registry.h"
#include "actor/script/script_actor_lookup.h"
#include "actor/static_actors.h"
#include "actor/system_actor_spawn.h"
#include "common/db/keyed_fake_database.h"
#include "director/mob_spawn_points.h"
#include "environment/zone_weather.h"
#include "guildleve_journal.h"
#include "harness/character_interface_database.h"
#include "harness/event_packet_harness.h"
#include "harness/packet_opcode.h"
#include "harness/payload_read.h"
#include "harness/require.h"
#include "harness/starter_actions.h"
#include "harness/test_application.h"
#include "harness/test_char.h"
#include "hash/murmur2.h"
#include "inventory/item_persistence.h"
#include "lua/lua_battle_command.h"
#include "map_runtime.h"
#include "map_settings.h"
#include "mob/ambient_mobs.h"
#include "mob/mob_behavior.h"
#include "parameter_data.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x0002_unknown_0x02.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/c2s/0x00cd_set_target.h"
#include "protocol/game/c2s/0x01c3_start_recruiting_request.h"
#include "protocol/game/c2s/0x01c9_add_blacklist.h"
#include "protocol/game/c2s/0x01ce_friendlist_request.h"
#include "protocol/game/s2c/0x0001_pong.h"
#include "protocol/game/s2c/0x0002_unknown_0x02.h"
#include "protocol/game/s2c/0x0003_send_message.h"
#include "protocol/game/s2c/0x0005_set_map.h"
#include "protocol/game/s2c/0x000e_logout.h"
#include "protocol/game/s2c/0x0010_set_dalamud.h"
#include "protocol/game/s2c/0x0011_quit.h"
#include "protocol/game/s2c/0x00ce_set_actor_position.h"
#include "protocol/game/s2c/0x00cf_move_actor_to_position.h"
#include "protocol/game/s2c/0x00d6_set_actor_appearance.h"
#include "protocol/game/s2c/0x00e1_unknown_0xe1.h"
#include "protocol/game/s2c/0x00e3_set_actor_quest_graphic.h"
#include "protocol/game/s2c/0x0133_user_data.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/0x0136_set_event_status.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/game/s2c/0x013d_set_display_name.h"
#include "protocol/game/s2c/0x0145_set_actor_icon.h"
#include "protocol/game/s2c/0x0179_set_actor_status_all.h"
#include "protocol/game/s2c/0x017a_synch_group_work_values.h"
#include "protocol/game/s2c/0x017c_group_header.h"
#include "protocol/game/s2c/0x0195_set_enmity_indicator.h"
#include "protocol/game/s2c/0x0196_set_special_event_work.h"
#include "protocol/game/s2c/0x0198_set_chocobo_name.h"
#include "protocol/game/s2c/0x019a_set_completed_achievements.h"
#include "protocol/game/s2c/0x019b_set_latest_achievements.h"
#include "protocol/game/s2c/0x01a3_set_cutscene_book.h"
#include "protocol/game/s2c/0x01a5_set_player_item_storage.h"
#include "protocol/game/s2c/0x01c3_start_recruiting_response.h"
#include "protocol/game/s2c/0x01c4_end_recruitment.h"
#include "protocol/game/s2c/0x01c5_recruiter_state.h"
#include "protocol/game/s2c/0x01c9_blacklist_added.h"
#include "protocol/game/s2c/0x01cb_send_blacklist.h"
#include "protocol/game/s2c/0x01cc_friendlist_added.h"
#include "protocol/game/s2c/0x01cd_friendlist_removed.h"
#include "protocol/game/s2c/0x01ce_send_friendlist.h"
#include "protocol/game/s2c/0x01cf_friend_status.h"
#include "protocol/game/s2c/0x01d0_faq_list_response.h"
#include "protocol/game/s2c/0x01d1_faq_body_response.h"
#include "protocol/game/s2c/0x01d2_issue_list_response.h"
#include "protocol/game/s2c/0x01d3_start_gm_ticket.h"
#include "protocol/game/s2c/0x01d4_gm_ticket.h"
#include "protocol/game/s2c/0x01d5_gm_ticket_sent_response.h"
#include "protocol/game/s2c/0x01d6_end_gm_ticket.h"
#include "protocol/game/s2c/0x01d7_item_search_results_begin.h"
#include "protocol/game/s2c/0x01d8_item_search_results_body.h"
#include "protocol/game/s2c/0x01d9_item_search_results_end.h"
#include "protocol/game/s2c/0x01da_retainer_result_end.h"
#include "protocol/game/s2c/0x01db_retainer_result_body.h"
#include "protocol/game/s2c/0x01dc_retainer_result_update.h"
#include "protocol/game/s2c/0x01dd_retainer_search_history.h"
#include "protocol/game/s2c/0x01df_player_search_info_result.h"
#include "protocol/game/s2c/0x01e0_player_search_comment_result.h"
#include "protocol/game/s2c/0x01e1_item_search_close.h"
#include "protocol/game/s2c/command_results.h"
#include "protocol/game/s2c/game_message_variants.h"
#include "protocol/game/s2c/group_members.h"
#include "protocol/game/s2c/inventory_list.h"
#include "protocol/game/s2c/inventory_remove.h"
#include "protocol/game/s2c/mass_delete_actor.h"
#include "protocol/game/support/group_wire.h"
#include "protocol/game/support/lua_params.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "quest_journal.h"
#include "zone/seamless_boundary.h"
#include "zone/zone_entrance.h"
#include "zone/zone_in.h"
#include "zone/zone_line.h"

using bahamut::db::testing::ParamAs;

using bahamut::db::testing::Row;

inline constexpr std::uint32_t kEventOwnerActorId =
    bahamut::map::kStaticActorIdBase | 0x00000300U;

struct PropertyView
{
    std::uint8_t size        = 0;
    std::size_t  valueOffset = 0;
};

const bahamut::map::MobSpawnPoints& ProductionMobSpawnPoints();
bahamut::map::LevelGrowth           MakeTestLevelGrowth();

bahamut::ipc::ZoneTransferDestination MakeDestination(std::uint32_t zoneId);

bahamut::map::CharacterCore MakeCharacter(std::uint32_t currentZoneId = 23001);

bahamut::map::CharacterInventoryItem MakeInventoryItem();

bahamut::map::CharacterCore MakeCharacterWithItemPackage();

bahamut::map::CharacterCore MakeCharacterWithTwoNormalItems();

using bahamut::map::FindCharacterItemPackage;

struct SavedPositionCall
{
    double                     positionX            = 0.000;
    double                     positionY            = 0.000;
    double                     positionZ            = 0.000;
    double                     rotation             = 0.000;
    std::uint32_t              destinationZoneId    = 0;
    std::uint8_t               destinationSpawnType = 0;
    std::uint32_t              currentZoneId        = 0;
    std::optional<std::string> currentPrivateArea;
    std::uint32_t              currentPrivateAreaType = 0;
    std::uint32_t              contentReturnZoneId    = 0;
    std::uint32_t              characterId            = 0;
};

std::vector<SavedPositionCall> SavedPositionCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface);

struct SavedScenarioQuestCall
{
    std::uint32_t                        characterId = 0;
    bahamut::map::CharacterScenarioQuest quest;
};

std::vector<SavedScenarioQuestCall> SavedScenarioQuestCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface);

struct SavedItemChangeCall
{
    bahamut::map::ItemChangeKind kind =
        bahamut::map::ItemChangeKind::AddItem;
    std::uint32_t                        characterId = 0;
    std::uint16_t                        packageId   = 0;
    std::uint16_t                        slot        = 0;
    bahamut::map::CharacterInventoryItem item;
};

std::vector<SavedItemChangeCall> SavedItemChangeCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface);

std::vector<bahamut::map::CharacterClassExperience> SavedClassExperienceCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface);

std::vector<bahamut::map::CharacterClassLevels> SavedClassLevelsCalls(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface);

void RegisterAchievementSummaryFixture(
    bahamut::tests::harness::CharacterInterfaceDatabase& db,
    std::vector<std::uint32_t>                           latestAchievementIds   = { 101, 202 },
    std::vector<std::uint32_t>                           completedPacketOffsets = { 0, 7 });

struct LuaHookCall
{
    bahamut::map::MapLuaHookKind hook        = bahamut::map::MapLuaHookKind::OnBeginLogin;
    std::uint32_t                sessionId   = 0;
    std::uint32_t                characterId = 0;
    std::uint32_t                zoneId      = 0;
};

struct LuaContentHookCall
{
    std::uint32_t sessionId     = 0;
    std::uint32_t characterId   = 0;
    std::uint32_t zoneId        = 0;
    std::uint32_t contentAreaId = 0;
    std::string   zoneName;
    std::string   functionName;
};

struct LuaDirectorHookCall
{
    std::uint32_t sessionId       = 0;
    std::uint32_t characterId     = 0;
    std::uint32_t zoneId          = 0;
    std::uint32_t directorActorId = 0;
    std::string   zoneName;
    std::string   functionName;
    bool          optional = false;
};

struct LuaQuestHookCall
{
    std::uint32_t sessionId   = 0;
    std::uint32_t characterId = 0;
    std::uint32_t zoneId      = 0;
    std::string   zoneName;
    std::uint32_t questId = 0;
    std::string   functionName;
    bool          optional = false;
    bool          settled  = false;
};

struct LuaQuestKillHookCall
{
    std::uint32_t sessionId   = 0;
    std::uint32_t characterId = 0;
    std::uint32_t zoneId      = 0;
    std::string   zoneName;
    std::uint32_t questId     = 0;
    std::uint32_t bnpcClassId = 0;
};

struct LuaEventHookCall
{
    std::uint32_t sessionId   = 0;
    std::uint32_t characterId = 0;
    std::uint32_t zoneId      = 0;
    std::string   zoneName;
    std::uint32_t eventOwner = 0;
    std::uint8_t  eventType  = 0;
    std::string   eventName;
};

struct LuaEventResumeCall
{
    std::uint32_t                                          sessionId   = 0;
    std::uint32_t                                          characterId = 0;
    std::uint32_t                                          zoneId      = 0;
    std::string                                            zoneName;
    std::uint64_t                                          coroutineId = 0;
    std::vector<bahamut::map::MapLuaRuntimeActionArgument> arguments;
};

namespace bahamut::map
{

class LuaHostMapRuntime;

}

// Runs the repository's production damage-taken and mob modifier hooks for
// fake Lua runtimes whose mobs hold a status that reacts to damage or carries
// modifiers. The LuaHost belongs to the instance and is created on the first
// hook call, so fixtures that never use a hook pay nothing and no state is
// shared between test cases.
class ProductionDamageTakenHooks
{
public:
    [[nodiscard]] bahamut::map::DamageTakenOutcome Run(
        std::uint32_t                       fullStatusId,
        const bahamut::map::StatusEffect&   effect,
        const bahamut::map::DamageTakenHit& hit);

    [[nodiscard]] bahamut::map::MobModifierOutcome RunMobModifier(
        std::uint32_t                     fullStatusId,
        const bahamut::map::MobState&     mob,
        const bahamut::map::StatusEffect& effect,
        bool                              gain);

private:
    std::shared_ptr<bahamut::lua::LuaHost> host_;
};

// Runs the repository's production player effect leaves for fake Lua runtimes
// whose player holds a status that carries modifiers. The script host belongs
// to the instance and is created on the first hook call.
class ProductionPlayerEffectHooks
{
public:
    [[nodiscard]] bahamut::map::MapLuaRuntimeStatus Fire(
        const bahamut::map::MapSession&   session,
        std::uint32_t                     zoneId,
        std::string_view                  zoneName,
        const bahamut::map::StatusEffect& effect,
        std::string_view                  hookName);

private:
    std::shared_ptr<bahamut::lua::LuaHost>           host_;
    std::shared_ptr<bahamut::map::LuaHostMapRuntime> runtime_;
};

class FakeMapLuaRuntime final : public bahamut::map::IMapLuaRuntime
{
public:
    // The fake serves the production behaviors so selected-behavior mobs behave as in production.
    [[nodiscard]] std::shared_ptr<const bahamut::map::MobBehaviorCatalog> GetMobBehaviorCatalog() const override;
    bahamut::map::MapLuaBazaarPurchaseHandler                             bazaarPurchaseHandler;
    std::function<void(bahamut::map::MapSession&)>                        onBazaarEventStarted;

    void SetBazaarPurchaseHandler(bahamut::map::MapLuaBazaarPurchaseHandler handler) override
    {
        bazaarPurchaseHandler = std::move(handler);
    }

    std::optional<bahamut::map::PlayerEquipmentBonuses> equipmentBonuses     = bahamut::map::PlayerEquipmentBonuses{};
    bool                                                scriptedBattleDamage = false;
    // Stands in for a Raise leaf: every battle command offers revival to its target, and the
    // callback chooses whether the accepted offer skips the Weakness aftermath.
    std::function<bool(const bahamut::map::BattleCommandDispatchStats&)> raiseOfferSuppressesPenalty;
    std::map<std::uint16_t, bahamut::map::MapLuaGuildleveDefinition>     guildleveDefinitions;

    std::optional<bahamut::map::MapLuaGuildleveDefinition> FindGuildleveDefinition(std::uint16_t id) const override;

    std::optional<bahamut::map::PlayerEquipmentBonuses> CalculateEquipmentBonuses(
        const bahamut::map::CharacterCore&) override
    {
        return equipmentBonuses;
    }

    explicit FakeMapLuaRuntime(
        std::optional<bahamut::map::MapLuaHookKind> failingHook = std::nullopt)
    : failingHook_(failingHook)
    {
    }

    struct EffectHookCall
    {
        std::string   hook;
        std::uint32_t statusId  = 0;
        std::uint64_t magnitude = 0;
    };

    std::vector<EffectHookCall> effectHookCalls;

    // When set, a player's status modifiers run through the production effect leaves.
    bool                        productionPlayerStatusHooks = false;
    ProductionPlayerEffectHooks playerEffectHooks;

    ProductionDamageTakenHooks damageTakenHooks;

    [[nodiscard]] bahamut::map::DamageTakenOutcome RunDamageTakenHook(
        std::uint32_t                       fullStatusId,
        const bahamut::map::StatusEffect&   effect,
        const bahamut::map::DamageTakenHit& hit) override;

    [[nodiscard]] bahamut::map::MobModifierOutcome RunMobModifierHook(
        std::uint32_t                     fullStatusId,
        const bahamut::map::MobState&     mob,
        const bahamut::map::StatusEffect& effect,
        bool                              gain) override
    {
        return damageTakenHooks.RunMobModifier(fullStatusId, mob, effect, gain);
    }

    [[nodiscard]] bahamut::map::MapLuaRuntimeStatus FireEffectHook(
        const bahamut::map::MapSession&   session,
        std::uint32_t                     zoneId,
        std::string_view                  zoneName,
        const bahamut::map::StatusEffect& effect,
        std::string_view                  hookName) override;

    [[nodiscard]] bahamut::map::MapLuaRuntimeStatus FireBattleCommand(
        const bahamut::map::MapSession&                 session,
        std::uint32_t                                   zoneId,
        std::string_view                                zoneName,
        const bahamut::map::BattleCommandRequest&       request,
        const bahamut::map::BattleCommandDispatchStats& dispatchStats) override;

    bahamut::map::MapLuaRuntimeStatus CallPlayerHook(
        bahamut::map::MapLuaHookKind hook,
        bahamut::map::MapSession&    session,
        std::uint32_t                zoneId,
        std::string_view             zoneName) override;

    bahamut::map::MapLuaRuntimeStatus RefreshQuestEnpcs(
        bahamut::map::MapSession& session) override;

    bahamut::map::MapLuaRuntimeStatus CallEventStartedHook(
        bahamut::map::MapSession& session,
        std::uint32_t             zoneId,
        std::string_view          zoneName) override;

    bahamut::map::MapLuaRuntimeStatus CallEventUpdateHook(
        bahamut::map::MapSession&                                  session,
        std::uint32_t                                              zoneId,
        std::string_view                                           zoneName,
        std::span<const bahamut::map::MapLuaRuntimeActionArgument> arguments) override;

    bahamut::map::MapLuaRuntimeStatus CallContentHook(
        const bahamut::map::MapSession& session,
        std::uint32_t                   zoneId,
        std::string_view                zoneName,
        std::uint32_t                   contentAreaId,
        std::string_view                functionName) override;

    bahamut::map::MapLuaRuntimeStatus CallDirectorHook(
        const bahamut::map::MapSession& session,
        std::uint32_t                   zoneId,
        std::string_view                zoneName,
        std::uint32_t                   directorActorId,
        std::string_view                functionName,
        bool                            optional) override;

    bahamut::map::MapLuaRuntimeStatus CallQuestHookById(
        bahamut::map::MapSession& session,
        std::uint32_t             zoneId,
        std::string_view          zoneName,
        std::uint32_t             questId,
        std::string_view          functionName,
        bool                      optional,
        bool                      settled) override;

    bahamut::map::MapLuaRuntimeStatus CallQuestKillHookById(
        bahamut::map::MapSession& session,
        std::uint32_t             zoneId,
        std::string_view          zoneName,
        std::uint32_t             questId,
        std::uint32_t             bnpcClassId) override;

    bahamut::map::MapLuaRuntimeStatus ResumeEventCoroutine(
        bahamut::map::MapSession&                                  session,
        std::uint32_t                                              zoneId,
        std::string_view                                           zoneName,
        std::uint64_t                                              coroutineId,
        std::span<const bahamut::map::MapLuaRuntimeActionArgument> arguments) override;

    void ReleaseCoroutine(std::uint64_t coroutineId) override
    {
        releasedCoroutines.push_back(coroutineId);
    }

    bahamut::map::MapLuaRuntimeStatus FireUpdate(
        std::uint32_t                          actorId,
        std::uint32_t                          classId,
        std::uint32_t                          zoneId,
        std::string_view                       zoneName,
        std::string_view                       scriptPath,
        const bahamut::map::CharacterPosition& position,
        double                                 elapsedSeconds) override;

    [[nodiscard]] const bahamut::map::QuestEnpcRegistry* QuestEnpcs() const override
    {
        return questEnpcs.has_value() ? &*questEnpcs : nullptr;
    }

    [[nodiscard]] std::optional<bahamut::map::MapLuaItemEntry> FindItemData(
        std::uint32_t itemId) const override;

    std::optional<bahamut::map::QuestEnpcRegistry> questEnpcs;
    std::optional<bahamut::map::MapLuaItemEntry>   itemData;
    std::vector<bahamut::map::MapLuaItemEntry>     itemDataEntries;

    bool                                           updateExecuted = true;
    std::optional<bahamut::map::CharacterPosition> updateResultPosition;
    std::vector<std::uint32_t>                     updateCallActorIds;
    std::vector<double>                            updateCallDeltas;

    std::size_t                                    refreshQuestEnpcsCalls = 0;
    std::function<void(bahamut::map::MapSession&)> onRefreshQuestEnpcs;
    // Runs before a player hook's actions, so a fixture can age the live session.
    std::function<void(bahamut::map::MapSession&, bahamut::map::MapLuaHookKind)> onPlayerHook;
    std::optional<bahamut::map::MapLuaHookKind>                                  positionHook;
    std::optional<bahamut::map::MapLuaHookKind>                                  runtimeActionHook;
    std::optional<bahamut::map::CharacterPosition>                               playerPosition;
    std::vector<bahamut::map::MapLuaRuntimeAction>                               runtimeActions;
    std::vector<std::pair<
        bahamut::map::MapLuaHookKind,
        std::vector<bahamut::map::MapLuaRuntimeAction>>>
                  runtimeActionsByHook;
    bool          eventHookExecuted     = true;
    std::string   eventHookScriptPath   = "directors/Quest/QuestDirectorMan0u001";
    std::uint64_t eventCoroutineId      = 0;
    std::uint32_t eventCoroutineActorId = 0;
    // Unset parks the event hook's coroutine as a client-event wait.
    std::optional<bahamut::map::MapCoroutineWaitKind>      eventCoroutineWaitKind;
    std::string                                            eventCoroutineSignalName;
    double                                                 eventCoroutineWaitSeconds = 0.0;
    std::vector<bahamut::map::MapLuaRuntimeAction>         eventRuntimeActions;
    std::vector<bahamut::map::MapLuaRuntimeStatus>         eventResumeStatuses;
    std::size_t                                            eventResumeStatusIndex = 0;
    bool                                                   eventUpdateExecuted    = true;
    std::vector<bahamut::map::MapLuaRuntimeAction>         eventUpdateRuntimeActions;
    std::vector<bahamut::map::MapLuaRuntimeActionArgument> eventUpdateArguments;
    std::size_t                                            eventUpdateHookCalls  = 0;
    bool                                                   contentHookExecuted   = false;
    std::string                                            contentHookScriptPath = "instances/quests/Uldah/Flowers_for_All";
    std::vector<bahamut::map::MapLuaRuntimeAction>         contentRuntimeActions;
    bool                                                   contentHookFails = false;
    std::unordered_map<std::string, std::vector<bahamut::map::MapLuaRuntimeAction>>
        contentRuntimeActionsByFunction;
    // Set to build content-hook actions from the live session, which is the
    // only way a fixture can spawn against the area's freshly issued slot.
    std::function<std::vector<bahamut::map::MapLuaRuntimeAction>(
        const bahamut::map::MapSession&,
        std::uint32_t,
        std::string_view)>
                                                           contentRuntimeActionsFactory;
    bool                                                   directorHookExecuted   = false;
    std::string                                            directorHookScriptPath = "directors/Quest/QuestDirectorMan0g001";
    std::vector<bahamut::map::MapLuaRuntimeAction>         directorRuntimeActions;
    bool                                                   questHookExecuted = false;
    std::vector<bahamut::map::MapLuaRuntimeActionArgument> questHookReturnValues;
    std::vector<bahamut::map::MapLuaRuntimeAction>         questHookRuntimeActions;
    std::vector<bahamut::map::MapLuaRuntimeStatus>         questHookStatuses;
    std::size_t                                            questHookStatusIndex  = 0;
    bool                                                   questKillHookExecuted = true;
    std::vector<bahamut::map::MapLuaRuntimeAction>         questKillHookRuntimeActions;
    std::vector<LuaHookCall>                               calls;
    std::vector<LuaEventHookCall>                          eventHookCalls;
    std::vector<LuaEventResumeCall>                        eventResumeCalls;
    std::vector<std::uint64_t>                             releasedCoroutines;
    std::vector<LuaContentHookCall>                        contentHookCalls;
    std::vector<LuaDirectorHookCall>                       directorHookCalls;
    std::vector<LuaQuestHookCall>                          questHookCalls;
    std::vector<LuaQuestKillHookCall>                      questKillHookCalls;

private:
    std::optional<bahamut::map::MapLuaHookKind> failingHook_;
};

class ScriptedDamageMapLuaRuntime final : public bahamut::map::IMapLuaRuntime
{
public:
    [[nodiscard]] bahamut::map::DamageTakenOutcome RunDamageTakenHook(
        std::uint32_t                       fullStatusId,
        const bahamut::map::StatusEffect&   effect,
        const bahamut::map::DamageTakenHit& hit) override
    {
        return damageTakenHooks.Run(fullStatusId, effect, hit);
    }

    [[nodiscard]] bahamut::map::MobModifierOutcome RunMobModifierHook(
        std::uint32_t                     fullStatusId,
        const bahamut::map::MobState&     mob,
        const bahamut::map::StatusEffect& effect,
        bool                              gain) override
    {
        return damageTakenHooks.RunMobModifier(fullStatusId, mob, effect, gain);
    }

    ProductionDamageTakenHooks damageTakenHooks;

    [[nodiscard]] bahamut::map::MapLuaRuntimeStatus CallPlayerHook(
        bahamut::map::MapLuaHookKind hook,
        bahamut::map::MapSession&    session,
        std::uint32_t                zoneId,
        std::string_view             zoneName) override;

    [[nodiscard]] bahamut::map::MapLuaRuntimeStatus FireBattleCommand(
        const bahamut::map::MapSession&                 session,
        std::uint32_t                                   zoneId,
        std::string_view                                zoneName,
        const bahamut::map::BattleCommandRequest&       request,
        const bahamut::map::BattleCommandDispatchStats& dispatchStats) override;

    [[nodiscard]] bahamut::map::MapLuaRuntimeStatus FireMobBattleCommand(
        const bahamut::map::MobState&                   mob,
        std::uint32_t                                   zoneId,
        std::string_view                                zoneName,
        const bahamut::map::BattleCommandRequest&       request,
        const bahamut::map::BattleCommandDispatchStats& dispatchStats) override;
};

bahamut::map::ZoneDefinition MakeZone(std::uint32_t id, std::string zoneName = "sea0Field01");

bahamut::map::ZoneRegistry MakeZoneRegistry(std::vector<std::uint32_t> zoneIds = { 23001 });

bahamut::map::SeamlessBoundaryRegistry MakeSeamlessBoundaryRegistry(
    std::vector<bahamut::map::SeamlessBoundary> boundaries);

bahamut::map::ZoneLineRegistry MakeZoneLineRegistry(
    std::vector<bahamut::map::ZoneLine> lines);

std::optional<std::vector<std::uint8_t>> MakeStream(
    const std::vector<bahamut::protocol::SubPacket>& packets);

bahamut::map::MapRuntimeResult MergeRuntimeResults(
    bahamut::map::MapRuntimeResult first,
    bahamut::map::MapRuntimeResult second);

bahamut::map::MapRuntimeResult RunControlThenClientStream(
    bahamut::map::MapRuntime&      runtime,
    bahamut::map::MapRuntimeResult controlResult,
    std::span<const std::uint8_t>  clientBytes);

bahamut::map::MapRuntimeResult ProcessClientPacket(
    bahamut::map::MapRuntime&           runtime,
    const bahamut::protocol::SubPacket& packet);

std::optional<bahamut::protocol::SubPacket> BuildLanguageCodePacket(
    std::uint32_t sessionId,
    std::uint32_t languageCode);

std::optional<bahamut::protocol::SubPacket> BuildZoneInCompletePacket(
    std::uint32_t sessionId,
    std::uint32_t timestamp,
    std::uint32_t unknown = 0xFFFFFFFFU);

std::optional<bahamut::protocol::SubPacket> BuildPositionUpdatePacket(
    std::uint32_t sessionId,
    float         x,
    float         y,
    float         z,
    float         rotation,
    std::uint16_t moveState);

[[nodiscard]] bool WriteString(
    bahamut::protocol::ByteWriter& writer,
    std::string_view               value);

using bahamut::tests::harness::BuildEventStartPacket;
using bahamut::tests::harness::BuildEventUpdatePacket;

std::vector<std::uint8_t> LuaNumberTail(std::int32_t value);

std::optional<bahamut::protocol::SubPacket> BuildGroupWorkUpdatePacket(
    std::uint32_t    sessionId,
    std::uint64_t    groupId,
    std::string_view workString);

std::optional<bahamut::protocol::SubPacket> BuildActorWorkUpdatePacket(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    std::string_view paramName);

bool ContainsOpcode(
    const bahamut::map::MapRuntimeResult& result,
    bahamut::protocol::MapServerOpcode    opcode);

bool ContainsOpcode(
    const bahamut::map::EventRuntimeResult& result,
    bahamut::protocol::MapServerOpcode      opcode);

std::optional<std::size_t> FindOpcodeIndex(
    std::span<const bahamut::protocol::SubPacket> packets,
    bahamut::protocol::MapServerOpcode            opcode,
    std::size_t                                   start = 0);

std::size_t CountOpcode(
    std::span<const bahamut::protocol::SubPacket> packets,
    bahamut::protocol::MapServerOpcode            opcode);

std::uint8_t ReadUInt8At(const std::vector<std::uint8_t>& payload, std::size_t offset);

std::uint32_t ReadBigEndianUInt32At(const std::vector<std::uint8_t>& payload, std::size_t offset);

std::uint64_t ReadUInt64At(const std::vector<std::uint8_t>& payload, std::size_t offset);

std::optional<float> ReadFloat32At(const std::vector<std::uint8_t>& payload, std::size_t offset);

std::optional<PropertyView> FindProperty(
    const bahamut::protocol::SubPacket& packet,
    std::string_view                    name);

// The last charaWork.statusShownTime value sent for one actor's slot.
inline std::optional<std::uint32_t> LastStatusShownTime(
    const std::vector<bahamut::protocol::SubPacket>& packets,
    std::uint32_t                                    actorId,
    std::size_t                                      slot)
{
    const std::string            name = "charaWork.statusShownTime[" + std::to_string(slot) + "]";
    std::optional<std::uint32_t> shown;
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        const std::optional<PropertyView> property =
            packet.header.sourceId == actorId ? FindProperty(packet, name) : std::nullopt;
        if (property.has_value())
        {
            std::uint32_t value = 0U;
            for (std::size_t byte = 0; byte < sizeof(value); ++byte)
            {
                value |= static_cast<std::uint32_t>(packet.payload[property->valueOffset + byte]) << (8U * byte);
            }
            shown = value;
        }
    }
    return shown;
}

bool PayloadMatchesString(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset,
    std::string_view                    value);

void ExpectQuestJournalUpdatePacket(
    const bahamut::protocol::SubPacket& packet,
    std::uint32_t                       actorId,
    std::uint16_t                       slot,
    std::uint32_t                       packedQuestId,
    std::string_view                    messagePrefix);

void ExpectQuestGameMessagePacket(
    const bahamut::protocol::SubPacket& packet,
    std::uint16_t                       textId,
    std::uint32_t                       questId,
    std::string_view                    messagePrefix);

void ExpectQuestCompletionDataPacket(
    const bahamut::protocol::SubPacket& packet,
    std::uint32_t                       actorId,
    std::uint32_t                       questId,
    std::string_view                    messagePrefix);

bahamut::map::MapLuaRuntimeActionArgument LuaNumber(double value);

bahamut::map::MapLuaRuntimeActionArgument LuaBoolean(bool value);

bahamut::map::MapLuaRuntimeActionArgument LuaString(std::string value);

bahamut::map::MapLuaRuntimeActionArgument LuaActor(std::uint32_t actorId);

void PrimeLoggedInRuntime(bahamut::map::MapRuntime& runtime);

// The mob behavior catalog decoded from the repository's production scripts, once per process.
std::shared_ptr<const bahamut::map::MobBehaviorCatalog> ProductionMobBehaviors();

inline std::shared_ptr<const bahamut::map::MobBehaviorCatalog> FakeMapLuaRuntime::GetMobBehaviorCatalog() const
{
    return ProductionMobBehaviors();
}

inline bahamut::map::DamageTakenOutcome FakeMapLuaRuntime::RunDamageTakenHook(
    std::uint32_t                       fullStatusId,
    const bahamut::map::StatusEffect&   effect,
    const bahamut::map::DamageTakenHit& hit)
{
    return damageTakenHooks.Run(fullStatusId, effect, hit);
}

// The modifier total the status's gain hook recorded for the holder; zero
// when the status has no record.
inline std::int64_t RecordedStatusModifierTotal(const bahamut::map::MapSession& session, const std::uint32_t rawStatusId)
{
    std::int64_t total = 0;
    if (const auto found = session.statusModifierRecords.find(rawStatusId); found != session.statusModifierRecords.end())
    {
        for (const auto& delta : found->second.deltas)
        {
            total += delta.value;
        }
    }
    return total;
}

// True when the mob belongs to the named production behavior cohort.
inline bool InProductionMobBehavior(const bahamut::map::MobState& mob, std::string_view name)
{
    const bahamut::map::MobBehavior* behavior = ProductionMobBehaviors()->BehaviorFor(mob);
    return behavior != nullptr && behavior->name == name;
}

// Owns a logged-in runtime's dependencies; member order keeps the runtime
// destroyed before its Lua runtime, zones and character.
template <typename LuaRuntime = void>
struct PrimedMapRuntime
{
    bahamut::test::TestChar        characterFixture;
    bahamut::map::ZoneRegistry     zoneRegistry;
    LuaRuntime                     luaRuntime;
    bahamut::map::SeededMapRuntime runtime;

    explicit PrimedMapRuntime(
        bahamut::map::CharacterCore character,
        std::vector<std::uint32_t>  zoneIds = { 23001 })
    : characterFixture(bahamut::test::TestChar::Create(std::move(character)))
    , zoneRegistry(MakeZoneRegistry(std::move(zoneIds)))
    , runtime(zoneRegistry, luaRuntime)
    {
        PrimeLoggedInRuntime(runtime);
    }
};

template <>
struct PrimedMapRuntime<void>
{
    bahamut::test::TestChar        characterFixture;
    bahamut::map::ZoneRegistry     zoneRegistry;
    bahamut::map::SeededMapRuntime runtime;

    explicit PrimedMapRuntime(
        bahamut::map::CharacterCore character,
        std::vector<std::uint32_t>  zoneIds = { 23001 });
};

bool LoginHarnessPlayer(
    bahamut::map::MapRuntime& runtime,
    std::uint32_t             sessionId);

bool RegisterZonePlayer(
    bahamut::map::MapRuntime&         runtime,
    const bahamut::map::ZoneRegistry& zoneRegistry,
    std::uint32_t                     sessionId,
    std::uint32_t                     zoneId,
    double                            positionX = 0.000,
    double                            positionZ = 0.0);

void PrimeSecondSession(
    bahamut::tests::harness::CharacterInterfaceDatabase& characterInterface,
    bahamut::map::MapRuntime&                            runtime,
    std::uint32_t                                        sessionId);

void PrimeSecondSession(
    std::vector<bahamut::test::TestChar>& characterFixtures,
    bahamut::map::MapRuntime&             runtime,
    std::uint32_t                         sessionId);

void PrimeRuntimeCurrentEvent(bahamut::map::MapRuntime& runtime);

bool ContainsAddActorFromSource(
    std::span<const bahamut::protocol::SubPacket> packets,
    std::uint32_t                                 actorId);

std::optional<std::uint32_t> FindSetActorAppearanceSlotFromSource(
    std::span<const bahamut::protocol::SubPacket> packets,
    std::uint32_t                                 actorId,
    std::size_t                                   slot);

std::vector<bahamut::protocol::SubPacket> DrainViaStageBPoll(
    bahamut::map::MapRuntime& runtime,
    std::uint32_t             sessionId);

bool ContainsOpcodeFromSource(
    std::span<const bahamut::protocol::SubPacket> packets,
    bahamut::protocol::MapServerOpcode            opcode,
    std::uint32_t                                 actorId);

bahamut::map::ScriptActorSpawnDefinition MakeSeamlessRosterActor(std::uint32_t zoneId);

bool EstablishPeerVisibilityPair(
    bahamut::map::MapRuntime& runtime,
    std::uint32_t             firstSessionId,
    std::uint32_t             secondSessionId);
