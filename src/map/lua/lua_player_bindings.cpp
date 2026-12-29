#include "lua_player_bindings.h"

#include "lua_handle_resolver_internal.h"

#include "actor/player_registry.h"
#include "battle/combat_status.h"
#include "content/content_state.h"
#include "data/enums/aetheryte_topology.h"
#include "data/enums/command.h"
#include "data/enums/inv_error.h"
#include "grand_company.h"
#include "inventory/item_package.h"
#include "inventory/materia.h"
#include "log/log.h"
#include "lua_actor_bindings.h"
#include "lua_binding_arguments.h"
#include "lua_binding_names.h"
#include "lua_director_bindings.h"
#include "lua_item_package_bindings.h"
#include "lua_quest_bindings.h"
#include "lua_zone_bindings.h"
#include "map_runtime_inventory.h"
#include "map_session_container.h"
#include "map_settings.h"
#include "protocol/game/s2c/packet_defaults.h"
#include "session_lifecycle.h"
#include "zone/aetheryte_spawn.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace bahamut::map
{

namespace
{

constexpr std::size_t kTrustSpawnFixed = 5U;
constexpr std::size_t kTrustLoadFixed  = 4U;
// The guard radius a script may ask for, the reach of the trust brain's mob scan.
constexpr double kTrustOrderMaxRadius = 30.0;

constexpr std::array<std::pair<std::string_view, TrustOrderKind>, 5> kTrustOrderNames{ {
    { "release", TrustOrderKind::Release },
    { "attack", TrustOrderKind::Attack },
    { "heel", TrustOrderKind::Heel },
    { "stay", TrustOrderKind::Stay },
    { "guard", TrustOrderKind::Guard },
} };

// The loadout fields a script may pass, range checked. The module that calls
// them owns what a class, job, level or item means.
struct TrustLoadoutFields
{
    std::uint8_t               classId = 0;
    std::uint8_t               jobId   = 0;
    std::uint8_t               level   = 0;
    std::vector<std::uint32_t> gear;
};

[[nodiscard]] const LuaHandleValue& TrustTableField(const LuaHandleTable& table, std::string_view name)
{
    static const LuaHandleValue nil;
    const LuaHandleValue*       found = FindHandleTableField(table, name);
    return found != nullptr ? *found : nil;
}

// Reads { classId, jobId?, level, gear? } from a script table; nullopt when a field is missing or out of range.
[[nodiscard]] std::optional<TrustLoadoutFields> ReadTrustLoadoutTable(const LuaHandleTable& table)
{
    const std::optional<std::uint32_t> classId = AsHandleUnsigned<std::uint32_t>(TrustTableField(table, "classId"));
    const std::optional<std::uint32_t> jobId   = HandleUnsignedOr<std::uint32_t>(TrustTableField(table, "jobId"), 0U);
    const std::optional<std::uint32_t> level   = AsHandleUnsigned<std::uint32_t>(TrustTableField(table, "level"));
    if (!classId.has_value() || *classId < 1U || *classId > 255U || !jobId.has_value() || *jobId > 255U ||
        !level.has_value() || *level < 1U || *level > kTrustMaxLevel)
    {
        return std::nullopt;
    }

    TrustLoadoutFields fields;
    fields.classId = static_cast<std::uint8_t>(*classId);
    fields.jobId   = static_cast<std::uint8_t>(*jobId);
    fields.level   = static_cast<std::uint8_t>(*level);

    const LuaHandleValue& gear = TrustTableField(table, "gear");
    if (!IsHandleNil(gear))
    {
        const LuaHandleTable* list = AsHandleTable(gear);
        if (list == nullptr || !list->fields.empty() || list->indexedFields.size() > kTrustMaxGearItems)
        {
            return std::nullopt;
        }
        std::int64_t expected = 1;
        for (const auto& [index, value] : list->indexedFields)
        {
            const std::optional<std::uint32_t> itemId = AsHandleUnsigned<std::uint32_t>(value);
            if (index != expected++ || !itemId.has_value())
            {
                return std::nullopt;
            }
            fields.gear.push_back(*itemId);
        }
    }
    return fields;
}

// A leader's real trusts in summon order, then this dispatch's recorded trust
// requests applied on top: despawns drop a trust, spawns add a pending one.
struct TrustDispatchView
{
    std::vector<std::uint32_t> trusts;
    std::size_t                pendingSpawns = 0;
};

[[nodiscard]] LuaHandleValue selfEnmityContainer()
{
    return LuaHandleValue::Table({
        { "addBaseEnmity", LuaHandleValue::Method(AppendMethodPath("enmityContainer", "addBaseEnmity")) },
    });
}

// Kind 1 is INFERRED to cancel or refuse the client call. The stamp rejects a prior event's reply.
[[nodiscard]] bool IsSceneCancelled(const MapSession& session)
{
    return session.lastEventUpdateKind == 1 &&
           session.lastEventUpdateEventOwner == session.currentEventOwner &&
           session.lastEventUpdateEventName == session.currentEventName;
}

[[nodiscard]] bool isDolPlayerMethod(std::string_view name)
{
    return name == "setPendingLandGatheringSource" ||
           name == "setPendingFishingSource" ||
           name == "isFishingEnabled" ||
           name == "beginLandGatheringSession" ||
           name == "advanceLandGatheringSession" ||
           name == "cancelLandGatheringSession" ||
           name == "completeLandGatheringNode" ||
           name == "cancelActiveLandGatheringSession" ||
           name == "beginFishingSession" ||
           name == "advanceFishingSession" ||
           name == "cancelFishingSession" ||
           name == "completeFishingGatheringNode" ||
           name == "cancelActiveFishingSession" ||
           name == "findNearestGatheringPoint" ||
           name == "showGatheringPointHint" ||
           name == "showFishingAreaHint" ||
           name == "sendGatheredItemLines";
}

} // namespace

ArmResult ResolveEntityScope::ResolvePlayerArms() const
{
    if (session.activeTradeTransaction.has_value() &&
        key.actorId == session.activeTradeTransaction->otherTraderActorId)
    {
        fields.emplace("actorId", static_cast<double>(key.actorId));
        method("isTrading");
        method("isTradeAccepted");
        // A partner on this process falls through to the player projections
        // below; one that is not keeps this minimal handle.
        const auto& playersInWorld = impl_->context.playersInWorld;
        if (std::none_of(playersInWorld.begin(), playersInWorld.end(), [key = key](const lua::LuaCallbackActorLookupEntry& actor)
                         {
                             return actor.actorId == key.actorId;
                         }))
        {
            return LuaHandleValue::Table(std::move(fields));
        }
    }

    if (session.character.has_value() && session.character->id == key.actorId)
    {
        const CharacterCore&    character = *session.character;
        const CharacterPosition position =
            PlayerPosition(session, impl_->playerPosition).value_or(character.position);
        std::map<std::string, LuaHandleValue> rosterFields = {
            { "actorId", static_cast<double>(character.id) },
            { "positionX", position.x },
            { "positionY", position.y },
            { "positionZ", position.z },
            { "rotation", position.rotation },
            { "enmityContainer", LuaHandleValue::Table({
                                     { "addBaseEnmity", LuaHandleValue::Method(AppendMethodPath("contentRoster", AppendMethodPath("enmityContainer", "addBaseEnmity"))) },
                                 }) },
        };
        if (IsContentRosterPlayerAttacking(session, impl_->contentAreas))
        {
            rosterFields.emplace("target", static_cast<double>(session.attackTarget));
        }
        for (std::string_view name : {
                 "getHP", "getMaxHP", "isEngaged", "setHP", "moveTo", "setMod", "engage", "addExp" })
        {
            rosterFields.emplace(
                std::string(name),
                LuaHandleValue::Method(AppendMethodPath("contentRoster", name)));
        }
        const LuaHandleValue contentRoster = LuaHandleValue::Table(std::move(rosterFields));
        if (const LuaHandleTable* descriptor = impl_->playerDescriptor.AsTable())
        {
            // Descriptor tables are immutable snapshots. Clone the maps before
            // overlaying generation-sensitive identity references.
            std::map<std::string, LuaHandleValue>  dynamicFields = descriptor->fields;
            std::map<std::int64_t, LuaHandleValue> dynamicIndexedFields =
                descriptor->indexedFields;
            for (const auto name : { "useFood", "setRepairRequest", "dealBazaarRepairItem", "undealBazaarRepairItem", "repairBazaarItem", "repairRequestedEquipment", "prepareBazaarPurchase", "completeBazaarPurchase", "isBazaarPurchaseReady", "dealBazaarItem", "undealBazaarItem", "isBazaarInspectTarget", "isMateriaConversionReady", "convertItemToMateria", "checkMateriaMeld", "meldMateria", "useResourceMedicine", "useProtectMedicine", "useAttributeMedicine", "useTonicMedicine", "useHarmfulMedicine", "useCleanseMedicine", "joinLeaderGuildleve", "linkLeaderGuildleve", "getPendingGuildleveRewards", "getGuildleveReward", "claimGuildleveReward", "openGuildleveBonusChest", "getLocalGuildleveDeliveries", "claimLocalGuildleveReward", "abandonLocalGuildleve", "getPartyEntrants", "getGmLevel", "isActionQueueEnabled", "ownsContentArea", "unlockAchievementCategory", "claimAchievementReward" })
            {
                dynamicFields[name] = LuaHandleValue::Method(name);
            }
            for (const auto name : { "visitBehest", "joinBehest", "leaveBehest", "claimBehestReward", "endBehest", "spawnBehestWave", "completeBehest", "getBehestSite", "syncSkirmishDirector", "settleSkirmish", "armRaidLockout", "settleRaidLockout", "getContentTimer" })
            {
                dynamicFields[name] = LuaHandleValue::Method(name);
            }
            dynamicFields["openWorldCoffer"]      = LuaHandleValue::Method("openWorldCoffer");
            dynamicFields["claimChocoboIssuance"] = LuaHandleValue::Method("claimChocoboIssuance");
            dynamicFields["airshipCommand"]       = LuaHandleValue::Method("airshipCommand");
            dynamicFields["ferryCommand"]         = LuaHandleValue::Method("ferryCommand");
            for (const auto name : { "openArmoire", "storeArmoireItem", "retrieveArmoireItem" })
            {
                dynamicFields[name] = LuaHandleValue::Method(name);
            }
            dynamicFields["claimCaravanReward"]                 = LuaHandleValue::Method("claimCaravanReward");
            dynamicFields["releaseCofferLoot"]                  = LuaHandleValue::Method("releaseCofferLoot");
            dynamicFields["sendGuildleveLine"]                  = LuaHandleValue::Method("sendGuildleveLine");
            dynamicFields["sendGuildleveAttention"]             = LuaHandleValue::Method("sendGuildleveAttention");
            dynamicFields["hireRetainer"]                       = LuaHandleValue::Method("hireRetainer");
            dynamicFields["canHireRetainer"]                    = LuaHandleValue::Method("canHireRetainer");
            dynamicFields["releaseRetainer"]                    = LuaHandleValue::Method("releaseRetainer");
            dynamicFields["transferRetainerItem"]               = LuaHandleValue::Method("transferRetainerItem");
            dynamicFields["discardRetainerItem"]                = LuaHandleValue::Method("discardRetainerItem");
            dynamicFields["retainerTradeSnapshot"]              = LuaHandleValue::Method("retainerTradeSnapshot");
            dynamicFields["getRetainerBazaarModeling"]          = LuaHandleValue::Method("getRetainerBazaarModeling");
            dynamicFields["setRetainerBazaarModeling"]          = LuaHandleValue::Method("setRetainerBazaarModeling");
            dynamicFields["quoteGrandCompanyPromotion"]         = LuaHandleValue::Method("quoteGrandCompanyPromotion");
            dynamicFields["getAllSaintsWakeState"]              = LuaHandleValue::Method("getAllSaintsWakeState");
            dynamicFields["allSaintsWake"]                      = LuaHandleValue::Method("allSaintsWake");
            dynamicFields["promoteGrandCompany"]                = LuaHandleValue::Method("promoteGrandCompany");
            dynamicFields["enlistGrandCompany"]                 = LuaHandleValue::Method("enlistGrandCompany");
            dynamicFields["deliverGrandCompanySupply"]          = LuaHandleValue::Method("deliverGrandCompanySupply");
            dynamicFields["getSecondsToWeeklyReset"]            = LuaHandleValue::Method("getSecondsToWeeklyReset");
            dynamicFields["visitGuildlevePublisher"]            = LuaHandleValue::Method("visitGuildlevePublisher");
            dynamicFields["getRegionalGuildleveJournalDetail"]  = LuaHandleValue::Method("getRegionalGuildleveJournalDetail");
            dynamicFields["getGuildleveHistoryIds"]             = LuaHandleValue::Method("getGuildleveHistoryIds");
            dynamicFields["visitLocalGuildlevePublisher"]       = LuaHandleValue::Method("visitLocalGuildlevePublisher");
            dynamicFields["acceptLocalGuildlevePublisherOffer"] = LuaHandleValue::Method("acceptLocalGuildlevePublisherOffer");
            dynamicFields["getLocalGuildleveAttempt"]           = LuaHandleValue::Method("getLocalGuildleveAttempt");
            dynamicFields["acceptGuildlevePublisherOffer"]      = LuaHandleValue::Method("acceptGuildlevePublisherOffer");
            dynamicFields["returnRegionalGuildleve"]            = LuaHandleValue::Method("returnRegionalGuildleve");
            dynamicFields["breakRegionalGuildleve"]             = LuaHandleValue::Method("breakRegionalGuildleve");
            dynamicFields["retryRegionalGuildleve"]             = LuaHandleValue::Method("retryRegionalGuildleve");
            dynamicFields["retryLocalGuildleve"]                = LuaHandleValue::Method("retryLocalGuildleve");
            dynamicFields["getLocalGuildleveJournalDetail"]     = LuaHandleValue::Method("getLocalGuildleveJournalDetail");
            dynamicFields["getGuildleveHistoryBonus"]           = LuaHandleValue::Method("getGuildleveHistoryBonus");
            dynamicFields["acceptGuildleveHistoryBonus"]        = LuaHandleValue::Method("acceptGuildleveHistoryBonus");
            dynamicFields["getFactionCredits"]                  = LuaHandleValue::Method("getFactionCredits");
            dynamicFields["getGuildleveAllowance"]              = LuaHandleValue::Method("getGuildleveAllowance");
            dynamicFields["hasClaimedGuildleve"]                = LuaHandleValue::Method("hasClaimedGuildleve");
            dynamicFields["getLocalVars"]                       = LuaHandleValue::Method("getLocalVars");
            dynamicFields["getPartyRoster"]                     = LuaHandleValue::Method("getPartyRoster");
            dynamicFields["spawnTrust"]                         = LuaHandleValue::Method("spawnTrust");
            dynamicFields["despawnTrust"]                       = LuaHandleValue::Method("despawnTrust");
            dynamicFields["clearTrusts"]                        = LuaHandleValue::Method("clearTrusts");
            dynamicFields["getTrusts"]                          = LuaHandleValue::Method("getTrusts");
            dynamicFields["setTrustLoadout"]                    = LuaHandleValue::Method("setTrustLoadout");
            dynamicFields["orderTrust"]                         = LuaHandleValue::Method("orderTrust");
            dynamicFields["isTrust"]                            = LuaHandleValue::Method("isTrust");
            dynamicFields["mp"]                                 = static_cast<double>(
                impl_->pendingPlayerMp.value_or(character.parameters.mp));
            impl_->ProjectGrandCompany(dynamicFields, character);
            dynamicFields["skirmishTimer"] = static_cast<double>(character.timers.GetValue(CharacterTimerSlot::Skirmish));
            // Content updates read where the player stands and whether the client is there.
            dynamicFields["positionX"]   = position.x;
            dynamicFields["positionY"]   = position.y;
            dynamicFields["positionZ"]   = position.z;
            dynamicFields["rotation"]    = position.rotation;
            dynamicFields["isAway"]      = session.isLinkDead || !session.zoneInComplete;
            dynamicFields["currentArea"] = LuaHandleValue::Reference(
                LuaHandleKey::Zone({ impl_->context.zoneId,
                                     impl_->context.instanceGeneration }));
            if (session.currentTarget != 0 && session.currentTarget != kInvalidActorId)
            {
                dynamicFields["target"] = LuaHandleValue::Reference(
                    LuaHandleKey::Entity({ session.currentTarget }));
            }
            else
            {
                dynamicFields.erase("target");
            }
            dynamicFields["isEngaged"] = LuaHandleValue::Method("isEngaged");
            dynamicFields["getGuildleveDirector"] =
                LuaHandleValue::Method("getGuildleveDirector");
            dynamicFields["contentRoster"] = contentRoster;
            // A self-targeted action such as Rampart reports its fixed enmity here.
            dynamicFields["enmityContainer"] = selfEnmityContainer();
            std::map<std::string, LuaHandleValue> packages;
            for (const CharacterItemPackage& package : character.itemPackages)
            {
                const std::string packagePath = AppendMethodPath(
                    "itemPackages", std::to_string(package.packageId));
                const CharacterItemPackageRules rules =
                    GetCharacterItemPackageRules(package.packageId);
                packages.emplace(
                    std::to_string(package.packageId),
                    LuaHandleValue::Table({
                        { "packageId", static_cast<double>(package.packageId) },
                        { "capacity", static_cast<double>(rules.capacity) },
                        { "accumulatesByKey", rules.accumulatesByKey },
                        { "hasItem", LuaHandleValue::Method(AppendMethodPath(packagePath, "hasItem")) },
                        { "getItemCount", LuaHandleValue::Method(AppendMethodPath(packagePath, "getItemCount")) },
                        { "getItemAtSlot", LuaHandleValue::Method(AppendMethodPath(packagePath, "getItemAtSlot")) },
                        { "addItem", LuaHandleValue::Method(AppendMethodPath(packagePath, "addItem")) },
                        { "addItems", LuaHandleValue::Method(AppendMethodPath(packagePath, "addItems")) },
                        { "removeItem", LuaHandleValue::Method(AppendMethodPath(packagePath, "removeItem")) },
                        { "removeItemAtSlot", LuaHandleValue::Method(AppendMethodPath(packagePath, "removeItemAtSlot")) },
                        { "repairItemAtSlot", LuaHandleValue::Method(AppendMethodPath(packagePath, "repairItemAtSlot")) },
                        { "repairItemAtSlotForGil", LuaHandleValue::Method(AppendMethodPath(packagePath, "repairItemAtSlotForGil")) },
                        { "repairItemsForGil", LuaHandleValue::Method(AppendMethodPath(packagePath, "repairItemsForGil")) },
                        { "purchaseItem", LuaHandleValue::Method(AppendMethodPath(packagePath, "purchaseItem")) },
                    }));
            }
            for (std::uint16_t packageId : kCharacterLoadedItemPackages)
            {
                const std::string packageKey = std::to_string(packageId);
                if (packages.count(packageKey) != 0)
                {
                    continue;
                }
                const std::string               packagePath = AppendMethodPath("itemPackages", packageKey);
                const CharacterItemPackageRules rules =
                    GetCharacterItemPackageRules(packageId);
                packages.emplace(
                    packageKey,
                    LuaHandleValue::Table({
                        { "packageId", static_cast<double>(packageId) },
                        { "capacity", static_cast<double>(rules.capacity) },
                        { "accumulatesByKey", rules.accumulatesByKey },
                        { "hasItem", LuaHandleValue::Method(AppendMethodPath(packagePath, "hasItem")) },
                        { "getItemCount", LuaHandleValue::Method(AppendMethodPath(packagePath, "getItemCount")) },
                        { "getItemAtSlot", LuaHandleValue::Method(AppendMethodPath(packagePath, "getItemAtSlot")) },
                        { "addItem", LuaHandleValue::Method(AppendMethodPath(packagePath, "addItem")) },
                        { "addItems", LuaHandleValue::Method(AppendMethodPath(packagePath, "addItems")) },
                        { "removeItem", LuaHandleValue::Method(AppendMethodPath(packagePath, "removeItem")) },
                        { "removeItemAtSlot", LuaHandleValue::Method(AppendMethodPath(packagePath, "removeItemAtSlot")) },
                        { "repairItemAtSlot", LuaHandleValue::Method(AppendMethodPath(packagePath, "repairItemAtSlot")) },
                        { "repairItemAtSlotForGil", LuaHandleValue::Method(AppendMethodPath(packagePath, "repairItemAtSlotForGil")) },
                        { "repairItemsForGil", LuaHandleValue::Method(AppendMethodPath(packagePath, "repairItemsForGil")) },
                        { "purchaseItem", LuaHandleValue::Method(AppendMethodPath(packagePath, "purchaseItem")) },
                    }));
            }
            dynamicFields["itemPackages"] = LuaHandleValue::Table(std::move(packages));
            dynamicFields["equipment"]    = LuaHandleValue::Table({
                { "set", LuaHandleValue::Method(AppendMethodPath("equipment", "set")) },
                { "getItemAtSlot", LuaHandleValue::Method(AppendMethodPath("equipment", "getItemAtSlot")) },
            });
            return LuaHandleValue::Table(
                std::move(dynamicFields), std::move(dynamicIndexedFields));
        }
        fields.emplace("actorId", static_cast<double>(character.id));
        fields.emplace("actorName", character.name);
        fields.emplace("className", "Player");
        fields.emplace("positionX", position.x);
        fields.emplace("positionY", position.y);
        fields.emplace("positionZ", position.z);
        fields.emplace("rotation", position.rotation);
        fields.emplace("hp", static_cast<double>(character.parameters.hp));
        fields.emplace("hpMax", static_cast<double>(character.parameters.hpMax));
        fields.emplace("mp", static_cast<double>(impl_->pendingPlayerMp.value_or(character.parameters.mp)));
        fields.emplace("mpMax", static_cast<double>(character.parameters.mpMax));
        fields.emplace("tp", static_cast<double>(character.parameters.tp));
        fields.emplace("rentalExpireTime", static_cast<double>(character.chocobo.rentalExpireTime));
        fields.emplace("hasChocobo", character.chocobo.hasChocobo);
        // A link-dead or still loading client keeps its last position, so position alone cannot show absence.
        fields.emplace("isAway", session.isLinkDead || !session.zoneInComplete);
        impl_->ProjectGrandCompany(fields, character);
        fields.emplace("skirmishTimer", static_cast<double>(character.timers.GetValue(CharacterTimerSlot::Skirmish)));
        fields.emplace("target", static_cast<double>(session.currentTarget));
        fields.emplace("currentArea", LuaHandleValue::Reference(LuaHandleKey::Zone({ impl_->context.zoneId, impl_->context.instanceGeneration })));
        fields.emplace("contentRoster", contentRoster);
        fields.emplace("enmityContainer", selfEnmityContainer());
        for (std::string_view name : {
                 "useResourceMedicine", "useProtectMedicine", "useAttributeMedicine", "useTonicMedicine", "useHarmfulMedicine", "useCleanseMedicine", "useFood", "openWorldCoffer", "getCursorTarget", "getPlaytime", "getServerTime", "getInitialTown", "getGmLevel", "isActionQueueEnabled", "ownsContentArea", "getSpecialEventWork", "getSNpcSkin", "getSNpcPersonality", "getSNpcCoordinate", "getSNpcNickname", "getSNpcActorClassId", "getZoneId", "getContentGroupId", "isReadyForPositionChange", "getHP", "getMaxHP", "getAnima", "getClassLevel", "getBonusPointAllocation", "getID", "getName", "isAlive", "isDead", "getState", "getMountState", "getPos", "isEngaged", "getPrivateArea", "getEventType", "getEventName", "getEventResult", "isSceneCancelled", "hasQuest", "hasCompletedQuest", "getNpcLsQuestForIndex", "getSolePendingNpcLsQuest", "getCharVar", "getLocalVar", "isDiscipleOfWar", "isDiscipleOfMagic", "isDiscipleOfHand", "isDiscipleOfLand", "getPartyEntrants", "setHomePoint", "setHomePointInn", "setFavoredAetheryte", "setGrandCompany", "inductGrandCompanyRecruit", "getHomePoint", "getHomePointInn", "getGuildleveDirector", "getFactionCredits", "getGuildleveAllowance", "hasClaimedGuildleve", "joinLeaderGuildleve", "linkLeaderGuildleve", "getPendingGuildleveRewards", "getGuildleveReward", "claimGuildleveReward", "openGuildleveBonusChest", "getLocalGuildleveDeliveries", "claimLocalGuildleveReward", "abandonLocalGuildleve", "visitGuildlevePublisher", "visitLocalGuildlevePublisher", "acceptLocalGuildlevePublisherOffer", "getLocalGuildleveAttempt", "getLocalGuildleveCraftResults", "getRegionalGuildleveJournalDetail", "getGuildleveHistoryIds", "acceptGuildlevePublisherOffer", "returnRegionalGuildleve", "breakRegionalGuildleve", "retryRegionalGuildleve", "retryLocalGuildleve", "getLocalGuildleveJournalDetail", "getGuildleveHistoryBonus", "acceptGuildleveHistoryBonus", "hasAetheryteNodeUnlocked", "unlockAetheryteNode", "hasCommand", "learnCommand", "addQuest", "completeQuest", "abandonQuest", "removeCompletedQuest", "setHP", "setMaxHP", "pushActionResult", "sendMessage", "sendGameMessage", "sendKeyItemObtained", "sendGameMessageCustomSender", "sendGameMessageLocalizedDisplayName", "sendUserData", "addDirector", "setLoginDirector", "setLoginDream", "getDirector", "getActorInInstance", "runEventFunction", "kickEvent", "kickCommandEvent", "changeMusic", "resetMusic", "blockInformationRequests", "playAnimation", "setNpcLinkshellState", "simulateBattleNpcKill", "reloadGlobal", "reloadScript", "setCalamityMode", "logout", "quitGame", "disengage", "engage", "changeState", "setBattleMode", "addExp", "setCharVar", "incrementCharVar", "setCharVarExpiration", "clearVarsWithPrefix", "setLocalVar", "graphicChange", "sendAppearance", "setMP", "setMaxMP", "setTP", "setClassJob", "changeJob", "setBonusPointAllocation", "resetBonusPointAllocation", "addStatusEffect", "removeStatusEffect", "raise", "resetRecasts", "setMod", "setMountState", "changeSpeed", "setMovementSpeed", "startChocoboRental", "setChocoboAppearance", "getChocoboAppearance", "setSNpc", "setSNpcNickname", "grantNpcLinkshell", "examinePlayer", "changeEquipment", "equipAbility", "doEmote", "endEvent", "setEventStatus", "spawnRetainer", "despawnRetainer", "getTradeOfferings", "isTrading", "isTradeAccepted", "getTradePartner", "acceptTrade", "addTradeItem", "removeTradeItem", "clearTradeItems", "closeTradeTransaction", "getZone", "getQuest", "getItemPackage", "getEquipment", "hasTrait", "getMod", "addMod", "subtractMod", "getLevel", "getClass", "getJob", "getMP", "addMP", "addHP", "addTP", "getHPP", "delHP", "hasItemEquippedInSlot", "returnHome", "unlockAchievementCategory", "claimAchievementReward" })
        {
            method(name);
        }
        method("broadcastGameMessage");
        method("offerRaise");
        method("resolveRaiseOffer");
        method("resolvePartyTeleportOffer");
        method("visitBehest");
        method("joinBehest");
        method("leaveBehest");
        method("claimBehestReward");
        method("endBehest");
        method("spawnBehestWave");
        method("completeBehest");
        method("getBehestSite");
        method("syncSkirmishDirector");
        method("settleSkirmish");
        method("armRaidLockout");
        method("settleRaidLockout");
        method("getContentTimer");
        method("claimChocoboIssuance");
        method("airshipCommand");
        method("ferryCommand");
        method("openArmoire");
        method("storeArmoireItem");
        method("retrieveArmoireItem");
        method("claimCaravanReward");
        method("releaseCofferLoot");
        method("sendGuildleveLine");
        method("sendGuildleveAttention");
        method("getLocalVars");
        method("getPartyRoster");
        method("spawnTrust");
        method("despawnTrust");
        method("clearTrusts");
        method("getTrusts");
        method("setTrustLoadout");
        method("orderTrust");
        method("isTrust");
        fields.emplace("pendingCaravanCargo", static_cast<double>(session.pendingCaravanResult ? session.pendingCaravanResult->cargo : 0));
        fields.emplace("pendingCaravanCompany", static_cast<double>(session.pendingCaravanResult ? session.pendingCaravanResult->company : 0));
        fields.emplace("pendingCaravanOffset", static_cast<double>(session.pendingCaravanResult ? session.pendingCaravanResult->nameOffset : 0));
        fields.emplace("pendingCaravanKills", static_cast<double>(session.pendingCaravanResult ? session.pendingCaravanResult->killCount : 0));
        fields.emplace("pendingCaravanSeals", static_cast<double>(session.pendingCaravanResult ? session.pendingCaravanResult->seals : 0));
        fields.emplace("pendingCaravanGreens", static_cast<double>(session.pendingCaravanResult ? session.pendingCaravanResult->greens : 0));
        fields.emplace("pendingCaravanRunCargo", static_cast<double>(session.pendingCaravanResult ? session.pendingCaravanResult->runCargo : 0));
        method("hireRetainer");
        method("canHireRetainer");
        method("releaseRetainer");
        method("transferRetainerItem");
        method("discardRetainerItem");
        method("retainerTradeSnapshot");
        method("getRetainerBazaarModeling");
        method("setRetainerBazaarModeling");
        for (std::string_view name : { "getAllSaintsWakeState", "allSaintsWake", "quoteGrandCompanyPromotion", "promoteGrandCompany", "enlistGrandCompany", "deliverGrandCompanySupply", "getSecondsToWeeklyReset" })
        {
            method(name);
        }
        for (std::string_view name : {
                 "prepareBazaarPurchase",
                 "setRepairRequest",
                 "dealBazaarRepairItem",
                 "undealBazaarRepairItem",
                 "repairBazaarItem",
                 "repairRequestedEquipment",
                 "completeBazaarPurchase",
                 "isBazaarPurchaseReady",
                 "dealBazaarItem",
                 "undealBazaarItem",
                 "isBazaarInspectTarget",
                 "isMateriaConversionReady",
                 "convertItemToMateria",
                 "checkMateriaMeld",
                 "meldMateria",
                 "applyInventoryOperations",
                 "beginSynthesis",
                 "completeSynthesis",
                 "beginLocalGuildleveSynthesis",
                 "completeLocalGuildleveSynthesis",
                 "publishSynthesisExperience",
                 "cancelSynthesis",
                 "getCraftingFacilityId",
                 "purchaseCraftingFacility",
                 "getCraftsmanship",
                 "getMagicCraftsmanship",
                 "getCraftControl",
                 "getCraftingQualityAttribute",
                 "getHqGearCraftChanceBonus",
                 "getDoubleDownCraftChanceBonus",
                 "getCraftingSynthesisExperience",
                 "getCraftingQualityExperienceBonusPercent",
                 "getCraftingSynthesisAbilityTable",
                 "getRecentRecipes",
                 "getAwardedRecipes",
                 "addRecentRecipe",
                 "addAwardedRecipe",
                 "setCraftingOrb",
                 "playCraftingStepResult",
                 "playCraftingCompletion",
                 "getCraftingRecipeRank",
                 "isDyeRecipe",
                 "getDyeIngredients",
                 "getCraftingResultItemId" })
        {
            method(name);
        }
        for (std::string_view name : {
                 "setPendingLandGatheringSource",
                 "setPendingFishingSource",
                 "isFishingEnabled",
                 "beginLandGatheringSession",
                 "advanceLandGatheringSession",
                 "cancelLandGatheringSession",
                 "completeLandGatheringNode",
                 "cancelActiveLandGatheringSession",
                 "beginFishingSession",
                 "advanceFishingSession",
                 "cancelFishingSession",
                 "completeFishingGatheringNode",
                 "cancelActiveFishingSession",
                 "findNearestGatheringPoint",
                 "showGatheringPointHint",
                 "showFishingAreaHint",
                 "sendGatheredItemLines" })
        {
            method(name);
        }
        fields.emplace("currentParty", LuaHandleValue::Reference(LuaHandleKey::Entity({ character.id }), { "currentParty" }));
        fields.emplace("statusEffects", MakeStatusEffectsHandle());
        fields.emplace("charaWork", LuaHandleValue::Reference(LuaHandleKey::Entity({ character.id }), { "charaWork" }));
        fields.emplace("playerWork", LuaHandleValue::Reference(LuaHandleKey::Entity({ character.id }), { "playerWork" }));
        std::map<std::string, LuaHandleValue> packages;
        for (const CharacterItemPackage& package : character.itemPackages)
        {
            const std::string packagePath = AppendMethodPath(
                "itemPackages", std::to_string(package.packageId));
            const CharacterItemPackageRules rules =
                GetCharacterItemPackageRules(package.packageId);
            packages.emplace(
                std::to_string(package.packageId),
                LuaHandleValue::Table({
                    { "packageId", static_cast<double>(package.packageId) },
                    { "capacity", static_cast<double>(rules.capacity) },
                    { "accumulatesByKey", rules.accumulatesByKey },
                    { "hasItem", LuaHandleValue::Method(AppendMethodPath(packagePath, "hasItem")) },
                    { "getItemCount", LuaHandleValue::Method(AppendMethodPath(packagePath, "getItemCount")) },
                    { "getItemAtSlot", LuaHandleValue::Method(AppendMethodPath(packagePath, "getItemAtSlot")) },
                    { "addItem", LuaHandleValue::Method(AppendMethodPath(packagePath, "addItem")) },
                    { "addItems", LuaHandleValue::Method(AppendMethodPath(packagePath, "addItems")) },
                    { "removeItem", LuaHandleValue::Method(AppendMethodPath(packagePath, "removeItem")) },
                    { "removeItemAtSlot", LuaHandleValue::Method(AppendMethodPath(packagePath, "removeItemAtSlot")) },
                    { "repairItemAtSlot", LuaHandleValue::Method(AppendMethodPath(packagePath, "repairItemAtSlot")) },
                    { "repairItemAtSlotForGil", LuaHandleValue::Method(AppendMethodPath(packagePath, "repairItemAtSlotForGil")) },
                    { "repairItemsForGil", LuaHandleValue::Method(AppendMethodPath(packagePath, "repairItemsForGil")) },
                    { "purchaseItem", LuaHandleValue::Method(AppendMethodPath(packagePath, "purchaseItem")) },
                }));
        }
        fields.emplace("itemPackages", LuaHandleValue::Table(std::move(packages)));
        fields.emplace("equipment", LuaHandleValue::Table({
                                        { "set", LuaHandleValue::Method("set") },
                                        { "getItemAtSlot", LuaHandleValue::Method("getItemAtSlot") },
                                    }));
        return LuaHandleValue::Table(std::move(fields));
    }

    return {};
}

ArmResult CallEntityScope::CallPlayerPreGuardArms() const
{
    if (name == "setGrandCompany")
    {
        if (!impl_->EntityExists(key))
        {
            return std::nullopt;
        }
        const auto        company = arguments.size() == 2U ? AsHandleUnsigned<std::uint32_t>(arguments[0]) : std::nullopt;
        const auto        rank    = arguments.size() == 2U ? AsHandleUnsigned<std::uint32_t>(arguments[1]) : std::nullopt;
        const MapSession* target  = impl_->context.session.ActorId() == key.actorId ? &impl_->context.session : key.actorId <= std::numeric_limits<std::uint32_t>::max() && impl_->context.sessions != nullptr ? impl_->context.sessions->FindSessionByCharacterId(static_cast<std::uint32_t>(key.actorId))
                                                                                                                                                                                                               : nullptr;
        if (target != nullptr && target->character && company && rank && IsValidGrandCompany(*company, *rank))
        {
            auto& pending     = impl_->PendingGrandCompany(*target->character);
            pending.gcCurrent = static_cast<std::uint8_t>(*company);
            if (*company != 0U)
            {
                pending.Rank(*company) = static_cast<std::uint8_t>(*rank);
            }
        }
        impl_->Record(LuaHandleKey::Entity(key), name, arguments);
        return LuaHandleValue();
    }
    if (name == "inductGrandCompanyRecruit")
    {
        const auto        company = arguments.size() == 1U ? AsHandleUnsigned<std::uint32_t>(arguments.front()) : std::nullopt;
        const MapSession* target  = key.actorId <= std::numeric_limits<std::uint32_t>::max() && impl_->context.sessions != nullptr ? impl_->context.sessions->FindSessionByCharacterId(static_cast<std::uint32_t>(key.actorId)) : nullptr;
        if (target == nullptr || !target->character || !impl_->EntityExists(key) ||
            !company)
        {
            return false;
        }
        CharacterCore admission;
        admission.gcCurrent = impl_->GrandCompany(*target->character).gcCurrent;
        if (!IsValidGrandCompanyRecruit(admission, *company))
        {
            return false;
        }
        auto& rank = impl_->PendingGrandCompany(*target->character).Rank(*company);
        if (rank == 0U)
        {
            rank = 127U;
        }
        impl_->Record(LuaHandleKey::Entity(key), name, arguments);
        return true;
    }
    if (name == "isReadyForPositionChange")
    {
        if (key.actorId > std::numeric_limits<std::uint32_t>::max() ||
            impl_->context.sessions == nullptr || impl_->context.players == nullptr)
        {
            return false;
        }
        const MapSession* target = impl_->context.sessions->FindSessionByCharacterId(
            static_cast<std::uint32_t>(key.actorId));
        // The medicine states are the ones ApplyLuaWorldManagerZoneChange refuses a
        // move for, which would otherwise fail the whole dispatch.
        return target != nullptr &&
               !(target->tonicMedicineRaisePending || target->cleanseMedicinePending ||
                 target->tonicMedicineSaving || target->friendlyProtectMedicineSaving ||
                 target->cleanseMedicineSaving) &&
               IsReadyPlayerSession(*target, *impl_->context.sessions, *impl_->context.players);
    }

    return {};
}

// A raid's entry gate reads these from every member, the caller included.
ArmResult CallEntityScope::CallContentGateArm() const
{
    const bool isTimer = name == "getContentTimer";
    if (!isTimer && (isPlayer || name != "hasCompletedQuest"))
    {
        return {};
    }
    const MapSession* target = &session;
    if (!isPlayer)
    {
        target = key.actorId <= std::numeric_limits<std::uint32_t>::max() && impl_->context.sessions != nullptr
                     ? impl_->context.sessions->FindSessionByCharacterId(static_cast<std::uint32_t>(key.actorId))
                     : nullptr;
    }
    if (target == nullptr || !target->character || arguments.empty())
    {
        return {};
    }
    const std::optional<std::uint32_t> argument = AsHandleUnsigned<std::uint32_t>(arguments[0]);
    if (!argument.has_value())
    {
        return {};
    }
    if (isTimer)
    {
        return *argument < target->character->timers.values.size()
                   ? LuaHandleValue(static_cast<double>(target->character->timers.values[*argument]))
                   : LuaHandleValue();
    }
    const auto& completed = target->character->completedQuests;
    return std::find(completed.begin(), completed.end(), *argument) != completed.end();
}

ArmResult CallEntityScope::CallBehestArm() const
{
    if (isPlayer && (name == "visitBehest" || name == "joinBehest" || name == "leaveBehest" || name == "claimBehestReward" || name == "endBehest" ||
                     name == "spawnBehestWave" || name == "completeBehest" || name == "getBehestSite" || name == "syncSkirmishDirector" ||
                     name == "settleSkirmish" || name == "armRaidLockout" || name == "settleRaidLockout"))
    {
        if (impl_->context.behestHandler)
        {
            return impl_->context.behestHandler(session.sessionId, session.registrationGeneration, name, arguments);
        }
        return LuaHandleValue();
    }

    return {};
}

ArmResult CallEntityScope::CallPlayerDolTradeArms() const
{
    if (isPlayer && isDolPlayerMethod(name) && impl_->context.dolMethodHandler)
    {
        return impl_->context.dolMethodHandler(
            static_cast<std::uint32_t>(key.actorId), name, arguments);
    }
    if (session.activeTradeTransaction.has_value() &&
        key.actorId == session.activeTradeTransaction->otherTraderActorId)
    {
        if (name == "isTrading")
        {
            return session.activeTradeTransaction->otherTraderIsTrading;
        }
        if (name == "isTradeAccepted")
        {
            return session.activeTradeTransaction->otherTraderAccepted;
        }
    }
    if (isPlayer)
    {
        impl_->RefreshDescriptor();
    }

    return {};
}

ArmResult CallEntityScope::CallPlayerCharVarArm() const
{
    if (name == "getCharVar")
    {
        if (arguments.empty())
        {
            return 0.0;
        }
        const std::optional<std::string> variableArg = HandleStringOr(arguments.front(), std::string());
        if (!variableArg.has_value())
        {
            return std::nullopt;
        }
        const std::string variable = *variableArg;
        if (IsNativeInventoryReceiptName(variable))
        {
            return 0.0;
        }
        if (isPlayer)
        {
            const auto pending = impl_->characterVars.find(variable);
            if (pending != impl_->characterVars.end())
            {
                return static_cast<double>(pending->second);
            }
            if (std::any_of(impl_->characterVarClearedPrefixes.begin(), impl_->characterVarClearedPrefixes.end(), [&](const auto& prefix)
                            {
                                return HasNamePrefix(variable, prefix);
                            }))
            {
                return 0.0;
            }
            const auto found = std::find_if(character->vars.begin(), character->vars.end(), [&](const auto& var)
                                            {
                                                return var.name == variable && !IsCharacterVarExpired(var);
                                            });
            return found == character->vars.end() ? 0.0 : static_cast<double>(found->value);
        }
    }

    return {};
}

ArmResult CallEntityScope::CallPartyRosterArm() const
{
    if (name == "getPartyRoster")
    {
        const auto findLocal = [this](std::uint64_t actorId) -> const MapSession*
        {
            return actorId <= std::numeric_limits<std::uint32_t>::max() && impl_->context.sessions != nullptr
                       ? impl_->context.sessions->FindSessionByCharacterId(static_cast<std::uint32_t>(actorId))
                       : nullptr;
        };
        const MapSession* owner = isPlayer ? &session : findLocal(key.actorId);
        if (owner == nullptr)
        {
            return std::nullopt;
        }
        // A content-only party is not a world party, as getPartyEntrants reads it.
        if (!owner->currentParty.has_value() || owner->currentParty->isLocalContentBoundary)
        {
            return LuaHandleValue();
        }
        std::vector<LuaHandleValue> members;
        for (const std::uint32_t memberActorId : owner->currentParty->memberActorIds)
        {
            std::map<std::string, LuaHandleValue> member = { { "actorId", static_cast<double>(memberActorId) } };
            const MapSession*                     local  = findLocal(memberActorId);
            const bool                            isHere = local != nullptr;
            if (isHere)
            {
                member.emplace("name", local->character->name);
            }
            member.emplace("isLocal", isHere);
            members.push_back(LuaHandleValue::Table(std::move(member)));
        }
        return MakeHandleTable({ { "members", MakeArray(std::move(members)) } });
    }

    if (name == kIsTrustFunction)
    {
        const MapSession* target =
            isPlayer ? &session
                     : (key.actorId <= std::numeric_limits<std::uint32_t>::max() && impl_->context.sessions != nullptr
                            ? impl_->context.sessions->FindSessionByCharacterId(static_cast<std::uint32_t>(key.actorId))
                            : nullptr);
        if (!arguments.empty())
        {
            return LuaHandleValue();
        }
        return LuaHandleValue(target != nullptr && target->isClientless);
    }

    if (name == kSpawnTrustFunction || name == kDespawnTrustFunction || name == kClearTrustsFunction ||
        name == kGetTrustsFunction || name == kSetTrustLoadoutFunction || name == kOrderTrustFunction)
    {
        // Only a real player owns trusts. Requests apply after this dispatch, so reads
        // include the spawns and despawns it has already recorded.
        const bool isResult = name == kClearTrustsFunction || name == kGetTrustsFunction;
        const bool realSelf = isPlayer && !session.isClientless && session.character.has_value() &&
                              key.actorId <= std::numeric_limits<std::uint32_t>::max();
        if (!realSelf)
        {
            return isResult ? (name == kClearTrustsFunction ? LuaHandleValue(0.0) : MakeArray({})) : LuaHandleValue(false);
        }

        struct TrustRow
        {
            std::uint64_t spawnedAtMillis = 0;
            std::uint32_t id              = 0;
        };

        std::vector<TrustRow> rows;
        if (impl_->context.sessions != nullptr)
        {
            for (const std::uint32_t sessionId : impl_->context.sessions->SessionIds())
            {
                const MapSession* trust = impl_->context.sessions->GetSession(sessionId);
                if (trust != nullptr && trust->isClientless && trust->clientlessLeaderSessionId == key.actorId)
                {
                    rows.push_back({ trust->clientlessSpawnedAtMillis, sessionId });
                }
            }
        }
        std::sort(rows.begin(), rows.end(), [](const TrustRow& left, const TrustRow& right)
                  {
                      return left.spawnedAtMillis != right.spawnedAtMillis ? left.spawnedAtMillis < right.spawnedAtMillis : left.id < right.id;
                  });
        TrustDispatchView view;
        for (const TrustRow& row : rows)
        {
            view.trusts.push_back(row.id);
        }
        for (const MapLuaHandleIntent& intent : impl_->intents)
        {
            if (intent.target.kind != lua::LuaHandleKind::Entity || intent.target.entity.actorId != key.actorId)
            {
                continue;
            }
            if (intent.name == kSpawnTrustFunction)
            {
                ++view.pendingSpawns;
            }
            else if (intent.name == kDespawnTrustFunction && !intent.arguments.empty())
            {
                const std::optional<std::uint32_t> recorded = AsHandleUnsigned<std::uint32_t>(intent.arguments.front());
                std::erase_if(view.trusts, [&recorded](const std::uint32_t trustId)
                              {
                                  return recorded.has_value() && trustId == *recorded;
                              });
            }
        }
        const auto isListed = [&view](const std::optional<std::uint32_t>& trustId)
        {
            return trustId.has_value() && std::find(view.trusts.begin(), view.trusts.end(), *trustId) != view.trusts.end();
        };

        if (name == kGetTrustsFunction)
        {
            std::vector<LuaHandleValue> ids;
            ids.reserve(view.trusts.size());
            for (const std::uint32_t trustId : view.trusts)
            {
                ids.emplace_back(static_cast<double>(trustId));
            }
            return MakeArray(std::move(ids));
        }

        if (name == kClearTrustsFunction)
        {
            const std::size_t count = view.trusts.size();
            for (const std::uint32_t trustId : view.trusts)
            {
                const std::vector<LuaHandleValue> recorded{ static_cast<double>(trustId) };
                impl_->Record(LuaHandleKey::Entity(key), kDespawnTrustFunction, recorded);
            }
            return LuaHandleValue(static_cast<double>(count));
        }

        if (name == kDespawnTrustFunction)
        {
            const std::optional<std::uint32_t> trustId =
                arguments.size() == 1U ? AsHandleUnsigned<std::uint32_t>(arguments.front()) : std::nullopt;
            if (!isListed(trustId))
            {
                return LuaHandleValue(false);
            }
            const std::vector<LuaHandleValue> recorded{ static_cast<double>(*trustId) };
            impl_->Record(LuaHandleKey::Entity(key), name, recorded);
            return LuaHandleValue(true);
        }

        if (name == kSetTrustLoadoutFunction)
        {
            const std::optional<std::uint32_t> trustId =
                arguments.size() == 2U ? AsHandleUnsigned<std::uint32_t>(arguments[0]) : std::nullopt;
            const LuaHandleTable*                   table  = arguments.size() == 2U ? AsHandleTable(arguments[1]) : nullptr;
            const std::optional<TrustLoadoutFields> fields = table != nullptr ? ReadTrustLoadoutTable(*table) : std::nullopt;
            if (!isListed(trustId) || !fields.has_value())
            {
                return LuaHandleValue(false);
            }
            std::vector<LuaHandleValue> recorded{ static_cast<double>(*trustId), static_cast<double>(fields->classId), static_cast<double>(fields->jobId), static_cast<double>(fields->level) };
            for (const std::uint32_t itemId : fields->gear)
            {
                recorded.emplace_back(static_cast<double>(itemId));
            }
            impl_->Record(LuaHandleKey::Entity(key), name, recorded);
            return LuaHandleValue(true);
        }

        if (name == kOrderTrustFunction)
        {
            // orderTrust(trustActorId, { kind = 'attack' | 'heel' | 'stay' | 'guard' | 'release', target?, radius? })
            const std::optional<std::uint32_t> trustId =
                arguments.size() == 2U ? AsHandleUnsigned<std::uint32_t>(arguments[0]) : std::nullopt;
            const LuaHandleTable*              table       = arguments.size() == 2U ? AsHandleTable(arguments[1]) : nullptr;
            const std::optional<std::string>   kind        = table != nullptr ? AsHandleString(TrustTableField(*table, "kind")) : std::nullopt;
            const std::optional<std::uint32_t> target      = table != nullptr ? HandleUnsignedOr<std::uint32_t>(TrustTableField(*table, "target"), 0U) : std::nullopt;
            const LuaHandleValue&              radiusField = table != nullptr ? TrustTableField(*table, "radius") : TrustTableField(LuaHandleTable{}, "radius");
            const std::optional<double>        radius      = IsHandleNil(radiusField) ? std::optional<double>(0.0) : AsHandleNumber(radiusField);
            std::optional<TrustOrderKind>      orderKind;
            if (kind.has_value())
            {
                for (const auto& [text, value] : kTrustOrderNames)
                {
                    if (*kind == text)
                    {
                        orderKind = value;
                    }
                }
            }
            if (!isListed(trustId) || !orderKind.has_value() || !target.has_value() || !radius.has_value() || !(*radius >= 0.0) ||
                *radius > kTrustOrderMaxRadius || (*orderKind == TrustOrderKind::Attack && *target == 0U))
            {
                return LuaHandleValue(false);
            }
            const std::vector<LuaHandleValue> recorded{ static_cast<double>(*trustId), static_cast<double>(*orderKind), static_cast<double>(*target), *radius };
            impl_->Record(LuaHandleKey::Entity(key), name, recorded);
            return LuaHandleValue(true);
        }

        // spawnTrust({ account, name, classId, jobId?, level, gear? })
        const LuaHandleTable*                   table     = arguments.size() == 1U ? AsHandleTable(arguments[0]) : nullptr;
        const std::optional<std::string>        account   = table != nullptr ? AsHandleString(TrustTableField(*table, "account")) : std::nullopt;
        const std::optional<std::string>        trustName = table != nullptr ? AsHandleString(TrustTableField(*table, "name")) : std::nullopt;
        const std::optional<TrustLoadoutFields> fields    = table != nullptr ? ReadTrustLoadoutTable(*table) : std::nullopt;
        if (!account.has_value() || account->empty() || !trustName.has_value() || trustName->empty() || !fields.has_value() ||
            view.trusts.size() + view.pendingSpawns >= kTrustSlotsPerLeader || SessionInNoTrustContent(session))
        {
            return LuaHandleValue(false);
        }
        std::vector<LuaHandleValue> recorded{ *account, *trustName, static_cast<double>(fields->classId), static_cast<double>(fields->jobId), static_cast<double>(fields->level) };
        for (const std::uint32_t itemId : fields->gear)
        {
            recorded.emplace_back(static_cast<double>(itemId));
        }
        impl_->Record(LuaHandleKey::Entity(key), name, recorded);
        return LuaHandleValue(true);
    }

    return {};
}

ResultsArmResult CallResultsScope::CallPartyEntrantsArm() const
{
    if (name == "getPartyEntrants")
    {
        const MapSession&                  leader = impl_->context.session;
        const std::optional<std::uint32_t> maxPartySize =
            arguments.size() == 1 ? AsHandleUnsigned<std::uint32_t>(arguments.front()) : std::nullopt;
        if (!impl_->EntityExists(key) || !leader.character.has_value() || leader.character->id != key.actorId ||
            !maxPartySize.has_value() || *maxPartySize < 1 || *maxPartySize > kContentMaxPartySizeLimit)
        {
            return std::nullopt;
        }
        // Trusts never enter content; only the human members count.
        const auto isTrust = [this](const std::uint32_t memberActorId)
        {
            const MapSession* member = impl_->context.sessions != nullptr
                                           ? impl_->context.sessions->FindSessionByCharacterId(memberActorId)
                                           : nullptr;
            return member != nullptr && member->isClientless;
        };
        // A solo player or a member who does not lead the party enters alone.
        if (!leader.currentParty.has_value() || leader.currentParty->isLocalContentBoundary ||
            leader.currentParty->ownerActorId != leader.character->id)
        {
            return std::vector<LuaHandleValue>{ LuaHandleValue::Table({}) };
        }
        const auto humanCount = static_cast<std::size_t>(std::count_if(
            leader.currentParty->memberActorIds.begin(),
            leader.currentParty->memberActorIds.end(),
            [&isTrust](const std::uint32_t memberActorId)
            {
                return !isTrust(memberActorId);
            }));
        if (humanCount <= 1)
        {
            return std::vector<LuaHandleValue>{ LuaHandleValue::Table({}) };
        }
        if (humanCount > *maxPartySize)
        {
            return std::vector<LuaHandleValue>{ LuaHandleValue(), "partyTooLarge" };
        }
        std::map<std::int64_t, LuaHandleValue> entrants;
        for (const std::uint32_t memberActorId : leader.currentParty->memberActorIds)
        {
            if (memberActorId == leader.character->id || isTrust(memberActorId))
            {
                continue;
            }
            const MapSession* member = impl_->context.sessions != nullptr
                                           ? impl_->context.sessions->FindSessionByCharacterId(memberActorId)
                                           : nullptr;
            if (member == nullptr ||
                EvaluateContentEntrant(
                    *member,
                    leader.currentParty->groupId,
                    leader.character->currentZoneId,
                    leader.character->position,
                    kContentEntrantRadiusYalms) != ContentEntrantCheck::Ready)
            {
                return std::vector<LuaHandleValue>{ LuaHandleValue(), "memberNotReady", static_cast<double>(memberActorId) };
            }
            entrants.emplace(static_cast<std::int64_t>(entrants.size() + 1),
                             LuaHandleValue::Reference(LuaHandleKey::Entity({ memberActorId })));
        }
        return std::vector<LuaHandleValue>{ LuaHandleValue::Table({}, std::move(entrants)) };
    }

    return {};
}

ArmResult CallEntityScope::CallPlayerStateArms() const
{
    if (name == "getPlaytime")
    {
        return static_cast<double>(character->playTime);
    }
    if (name == "getServerTime")
    {
        return static_cast<double>(std::time(nullptr));
    }
    if (name == "getInitialTown")
    {
        return static_cast<double>(character->initialTown);
    }
    if (name == "getChocoboAppearance")
    {
        return static_cast<double>(character->chocobo.chocoboAppearance.value_or(0));
    }
    if (name == "getGmLevel")
    {
        // The level the GM dispatch gates a command on.
        return static_cast<double>(character->gmLevel);
    }
    if (name == "isActionQueueEnabled")
    {
        return LuaHandleValue(character->actionQueueEnabled);
    }
    if (name == "ownsContentArea")
    {
        // zone:contentFailed ends the caller's own first unfinished area. A party
        // participant's session holds none, and an owner's older unfinished area
        // is not the one it stands in.
        const auto firstUnfinished = std::find_if(
            session.contentAreas.begin(),
            session.contentAreas.end(),
            [](const MapContentAreaState& content)
            {
                return !content.isFinished;
            });
        return LuaHandleValue(
            firstUnfinished != session.contentAreas.end() && !firstUnfinished->ownerLeft &&
            character->currentContentInstanceId == ContentScopeIdOf(*firstUnfinished));
    }
    if (name == "getSpecialEventWork")
    {
        // The raw work the self-spawn and explicit publishers both send.
        return static_cast<double>(ActiveSpecialEventWork());
    }
    if (name == "getZoneId")
    {
        return static_cast<double>(character->EffectiveZoneId());
    }
    if (name == "getContentGroupId")
    {
        return static_cast<double>(session.currentContentGroupId);
    }
    if (name == "getClassLevel")
    {
        // classId 0 is the active class/job's own level; any other id is
        // that class's level regardless of which class is currently active.
        const std::optional<std::uint8_t> classId =
            arguments.empty() ? std::optional<std::uint8_t>(0) : HandleUnsignedOr<std::uint8_t>(arguments[0], 0);
        if (!classId.has_value())
        {
            return std::nullopt;
        }
        if (*classId == 0)
        {
            return static_cast<double>(character->parameters.mainSkillLevel);
        }
        return static_cast<double>(character->classLevels.GetLevelForClassId(ClassIdFromValue(*classId)).value_or(0));
    }

    return {};
}

ArmResult CallEntityScope::CallPlayerEventArms() const
{
    if (name == "getBonusPointAllocation")
    {
        return MakeHandleTable({
            { "budget", static_cast<double>(session.bonusPointBudget) },
            { "cap", static_cast<double>(session.bonusPointCap) },
            { "strength", static_cast<double>(character->attributeAllocation.strength) },
            { "vitality", static_cast<double>(character->attributeAllocation.vitality) },
            { "dexterity", static_cast<double>(character->attributeAllocation.dexterity) },
            { "intelligence", static_cast<double>(character->attributeAllocation.intelligence) },
            { "mind", static_cast<double>(character->attributeAllocation.mind) },
            { "piety", static_cast<double>(character->attributeAllocation.piety) },
        });
    }
    if (name == "getState")
    {
        return static_cast<double>(character->actorState);
    }
    if (name == "getMountState")
    {
        return static_cast<double>(character->chocobo.mountState);
    }
    if (name == "getEventType")
    {
        return static_cast<double>(session.currentEventType);
    }
    if (name == "getEventName")
    {
        return session.currentEventName;
    }
    if (name == "isSceneCancelled")
    {
        return IsSceneCancelled(session);
    }
    if (name == "getEventResult")
    {
        // Leading decoded update param of the CURRENT event; nil when absent or
        // non-numeric so content can read == 1. The stamp rejects params left by
        // a prior event when a resume path carries none; re-entering the same
        // event without a new update still reads the earlier answer.
        if (session.lastEventUpdateLuaParams.empty() ||
            session.lastEventUpdateEventOwner != session.currentEventOwner ||
            session.lastEventUpdateEventName != session.currentEventName)
        {
            return LuaHandleValue();
        }
        const MapLuaRuntimeParamDecodeResult decoded =
            DecodeLuaParams(session.lastEventUpdateLuaParams);
        if (decoded.arguments.empty() ||
            decoded.arguments.front().type != MapLuaRuntimeActionArgumentType::Number)
        {
            return LuaHandleValue();
        }
        return decoded.arguments.front().numberValue;
    }
    if (name == "getHomePoint")
    {
        return static_cast<double>(character->homepoint);
    }
    if (name == "getHomePointInn")
    {
        return static_cast<double>(character->homepointInn);
    }
    if (name == "getPrivateArea")
    {
        return character->currentPrivateArea.has_value()
                   ? std::optional<LuaHandleValue>(MakeHandleTable({
                         { "name", *character->currentPrivateArea },
                         { "type", static_cast<double>(character->currentPrivateAreaType) },
                     }))
                   : std::optional<LuaHandleValue>(LuaHandleValue());
    }
    if (name == "getZone")
    {
        return LuaHandleValue::Reference(
            LuaHandleKey::Zone({ impl_->context.zoneId, impl_->context.instanceGeneration }));
    }

    return {};
}

ArmResult CallEntityScope::CallPlayerServiceArms() const
{
    if (isPlayer && name == "getAllSaintsWakeState")
    {
        const auto state = impl_->context.allSaintsWakeStateSource
                               ? impl_->context.allSaintsWakeStateSource()
                               : AllSaintsWakeState{};
        return MakeHandleTable({ { "active", state.active }, { "night", state.night }, { "generation", static_cast<double>(state.generation) } });
    }
    if (isPlayer && name == "allSaintsWake")
    {
        AllSaintsWakeResult  result;
        AllSaintsWakeRequest request;
        request.sessionId          = session.sessionId;
        request.sessionGeneration  = session.registrationGeneration;
        request.characterId        = character->id;
        request.zoneId             = impl_->context.zoneId;
        request.instanceGeneration = impl_->context.instanceGeneration;
        request.eventGeneration    = impl_->context.allSaintsWakeStateSource ? impl_->context.allSaintsWakeStateSource().generation : 0;
        if (arguments.size() >= 2 && arguments.size() <= 4 && impl_->context.allSaintsWakeHandler)
        {
            // Native authority requires this actor to match the current event owner and trigger.
            const auto* reference = std::get_if<lua::LuaHandleReference>(&arguments[0].value);
            const auto  operation = AsHandleString(arguments[1]);
            const auto  choice    = arguments.size() == 4 ? AsHandleSigned<std::int32_t>(arguments[3]) : std::optional<std::int32_t>(0);
            if (reference && reference->key.kind == lua::LuaHandleKind::Entity && operation && choice)
            {
                request.actorId         = static_cast<std::uint32_t>(reference->key.entity.actorId);
                const auto* actor       = FindStaticActorEntry(impl_->context.worldActors, request.actorId);
                request.actorGeneration = actor ? actor->sourceIdentity : 0;
                request.choice          = *choice;
                const bool actorCurrent = reference->identity != 0 && reference->identity == impl_->EntityIdentity(reference->key.entity);
                bool       current      = actorCurrent && arguments.size() == 2;
                if (arguments.size() >= 3)
                {
                    const auto* snapshot = AsHandleTable(arguments[2]);
                    if (snapshot)
                    {
                        const auto number = [&](std::string_view field) -> std::optional<std::uint64_t>
                        {
                            const auto found = snapshot->fields.find(std::string(field));
                            return found == snapshot->fields.end() ? std::nullopt : AsHandleUnsigned<std::uint64_t>(found->second);
                        };
                        const auto event        = number("eventGeneration");
                        const auto generation   = number("actorGeneration");
                        const auto sessionStamp = number("sessionGeneration");
                        const auto instance     = number("instanceGeneration");
                        const auto interaction  = number("interaction");
                        const auto claim        = number("claimId");
                        const auto identity     = snapshot->fields.find("questIdentity");
                        const auto held         = identity == snapshot->fields.end() ? std::nullopt : AsHandleString(identity->second);
                        current                 = actorCurrent && event && generation && sessionStamp && instance && interaction && *interaction != 0 && held && !held->empty();
                        if (current)
                        {
                            request.eventGeneration       = *event;
                            request.actorGeneration       = *generation;
                            request.interactionGeneration = *interaction;
                            request.sessionGeneration     = *sessionStamp;
                            request.instanceGeneration    = *instance;
                            request.questIdentity         = *held;
                            request.claimId               = claim.value_or(0);
                        }
                    }
                }
                if (current)
                {
                    static const std::map<std::string, AllSaintsWakeOperation> operations{
                        { "inspect", AllSaintsWakeOperation::Inspect }, { "claimImp", AllSaintsWakeOperation::ClaimImp }, { "answerImp", AllSaintsWakeOperation::AnswerImp }, { "releaseImp", AllSaintsWakeOperation::ReleaseImp }, { "searchBasket", AllSaintsWakeOperation::SearchBasket }, { "exchangePrize", AllSaintsWakeOperation::ExchangePrize }
                    };
                    if (const auto selected = operations.find(*operation); selected != operations.end())
                    {
                        request.operation = selected->second;
                        if ((request.operation == AllSaintsWakeOperation::AnswerImp ||
                             request.operation == AllSaintsWakeOperation::ExchangePrize) &&
                            !impl_->worldActorsSnapshot)
                        {
                            // Basket publication and completion hooks can replace the host's mutable lookups.
                            impl_->worldActorsSnapshot.emplace(impl_->context.worldActors.begin(), impl_->context.worldActors.end());
                            impl_->context.worldActors = *impl_->worldActorsSnapshot;
                        }
                        if (request.operation == AllSaintsWakeOperation::ExchangePrize && !impl_->playersInWorldSnapshot)
                        {
                            impl_->playersInWorldSnapshot.emplace(impl_->context.playersInWorld.begin(), impl_->context.playersInWorld.end());
                            impl_->context.playersInWorld = *impl_->playersInWorldSnapshot;
                        }
                        result = impl_->context.allSaintsWakeHandler(request);
                    }
                }
            }
        }
        return MakeHandleTable({ { "applied", result.applied }, { "refusal", result.refusal }, { "interaction", static_cast<double>(request.interactionGeneration != 0 ? request.interactionGeneration : result.claimId) }, { "claimId", static_cast<double>(request.operation == AllSaintsWakeOperation::Inspect ? request.claimId : result.claimId) }, { "question", static_cast<double>(result.question) }, { "choice1", static_cast<double>(result.choices[0]) }, { "choice2", static_cast<double>(result.choices[1]) }, { "choice3", static_cast<double>(result.choices[2]) }, { "expectedChoice", static_cast<double>(result.expectedChoice) }, { "quantity", static_cast<double>(result.quantity) }, { "eventGeneration", static_cast<double>(request.eventGeneration) }, { "actorGeneration", static_cast<double>(request.actorGeneration) }, { "sessionGeneration", static_cast<double>(request.sessionGeneration) }, { "instanceGeneration", static_cast<double>(request.instanceGeneration) }, { "questIdentity", result.questIdentity } });
    }
    if (isPlayer && name == "quoteGrandCompanyPromotion")
    {
        const auto company = arguments.size() == 1U ? AsHandleUnsigned<std::uint32_t>(arguments[0]) : std::nullopt;
        if (!company)
        {
            return LuaHandleValue();
        }
        const auto quote      = QuoteGrandCompanyPromotion(*character, *company);
        const bool admissible = quote.error == GrandCompanyProgressError::None || quote.error == GrandCompanyProgressError::InsufficientSeals;
        return MakeHandleTable({ { "rank", static_cast<double>(quote.rank) }, { "nextRank", static_cast<double>(quote.nextRank) }, { "cost", static_cast<double>(quote.sealCost) }, { "affordable", quote.Affordable() }, { "admissible", admissible }, { "prerequisiteMissing", quote.prerequisiteMissing } });
    }
    if (isPlayer && name == "getSecondsToWeeklyReset")
    {
        const auto now = static_cast<std::uint32_t>(std::time(nullptr));
        return static_cast<double>(NextWeeklyReset(now, ActiveMapSettings().weeklyResetUtcOffsetSeconds) - now);
    }
    if (isPlayer && name == "deliverGrandCompanySupply")
    {
        MapLuaGrandCompanySupplyArguments values{};
        bool                              valid = arguments.size() == values.size();
        for (std::size_t index = 0; valid && index < values.size(); ++index)
        {
            const auto value = AsHandleUnsigned<std::uint32_t>(arguments[index]);
            valid            = value.has_value();
            values[index]    = value.value_or(0U);
        }
        MapLuaGrandCompanySupplyResult result;
        if (valid && impl_->context.grandCompanySupplyHandler)
        {
            result = impl_->context.grandCompanySupplyHandler(character->id, values);
        }
        return MakeHandleTable({ { "applied", result.applied }, { "refusal", result.refusal }, { "quantity", static_cast<double>(result.quantity) }, { "delivered", static_cast<double>(result.delivered) }, { "seals", static_cast<double>(result.seals) } });
    }
    if (isPlayer && name == "enlistGrandCompany")
    {
        const auto                        company = arguments.size() == 1U ? AsHandleUnsigned<std::uint32_t>(arguments[0]) : std::nullopt;
        MapLuaGrandCompanyPromotionResult result;
        if (company && impl_->context.grandCompanyEnlistmentHandler)
        {
            result = impl_->context.grandCompanyEnlistmentHandler(character->id, *company);
        }
        return MakeHandleTable({ { "applied", result.applied }, { "refusal", result.refusal }, { "rank", static_cast<double>(result.rank) }, { "balance", static_cast<double>(result.balance) } });
    }
    if (isPlayer && name == "promoteGrandCompany")
    {
        const auto                        company = arguments.size() == 2U ? AsHandleUnsigned<std::uint32_t>(arguments[0]) : std::nullopt;
        const auto                        rank    = arguments.size() == 2U ? AsHandleUnsigned<std::uint32_t>(arguments[1]) : std::nullopt;
        MapLuaGrandCompanyPromotionResult result;
        if (company && rank && impl_->context.grandCompanyPromotionHandler)
        {
            result = impl_->context.grandCompanyPromotionHandler(character->id, *company, *rank);
        }
        return MakeHandleTable({ { "applied", result.applied }, { "refusal", result.refusal }, { "rank", static_cast<double>(result.rank) }, { "balance", static_cast<double>(result.balance) } });
    }
    if (isPlayer && (name == "openArmoire" || name == "storeArmoireItem" || name == "retrieveArmoireItem"))
    {
        const bool          open      = name == "openArmoire";
        const auto          catalogId = !open && arguments.size() == 1U ? AsHandleUnsigned<std::uint32_t>(arguments[0]) : std::nullopt;
        MapLuaArmoireResult result;
        if ((open && !arguments.empty()) || (!open && (!catalogId || *catalogId == 0)))
        {
            result.reason = ArmoireReason::InvalidInput;
        }
        else if (impl_->context.armoireHandler)
        {
            result = impl_->context.armoireHandler({ open                         ? MapLuaArmoireOperation::Open
                                                     : name == "storeArmoireItem" ? MapLuaArmoireOperation::Store
                                                                                  : MapLuaArmoireOperation::Retrieve,
                                                     character->id,
                                                     catalogId.value_or(0) });
        }
        // Lua inventory errors use the public invError values, not the native enum ordinals.
        const int inventoryError = static_cast<int>(result.success                                                       ? InvError::Success
                                                    : result.inventoryError == InventoryOperationError::Full             ? InvError::Full
                                                    : result.inventoryError == InventoryOperationError::AlreadyHasUnique ? InvError::AlreadyHasUnique
                                                                                                                         : InvError::SystemError);
        return MakeHandleTable({ { "success", result.success }, { "reason", static_cast<double>(result.reason) }, { "inventoryError", static_cast<double>(inventoryError) } });
    }
    if (isPlayer && name == "airshipCommand")
    {
        const auto operation = arguments.size() == 3U ? AsHandleString(arguments[0]) : std::nullopt;
        const auto attendant = arguments.size() == 3U ? AsHandleUnsigned<std::uint32_t>(arguments[1]) : std::nullopt;
        const auto choice    = arguments.size() == 3U ? AsHandleUnsigned<std::uint8_t>(arguments[2]) : std::nullopt;
        if (!impl_->context.airshipHandler || !operation || !attendant || !choice)
        {
            return MakeHandleTable({ { "status", "refused" } });
        }
        const auto result = impl_->context.airshipHandler({ character->id, *operation, *attendant, *choice });
        return MakeHandleTable({ { "status", result.status }, { "fare", static_cast<double>(result.fare) }, { "ticketState", result.ticketState ? LuaHandleValue(*result.ticketState) : LuaHandleValue() } });
    }
    if (isPlayer && name == "ferryCommand")
    {
        // The ferry shares the transport handler. Native code revalidates the dock, the event and
        // the schedule. The departure is unix seconds, 0 when none applies.
        const auto operation = !arguments.empty() && arguments.size() <= 2U ? AsHandleString(arguments[0]) : std::nullopt;
        const auto attendant = arguments.size() == 2U ? AsHandleUnsigned<std::uint32_t>(arguments[1]) : std::optional<std::uint32_t>(0U);
        if (!impl_->context.airshipHandler || !operation || !attendant)
        {
            return MakeHandleTable({ { "status", "refused" }, { "departure", 0.0 } });
        }
        const auto result = impl_->context.airshipHandler({ character->id, std::string(kFerryCommandPrefix) + *operation, *attendant, 0 });
        return MakeHandleTable({ { "status", result.status }, { "departure", static_cast<double>(result.departure) } });
    }
    if (isPlayer && name == "claimChocoboIssuance")
    {
        // The handler revalidates the issuance, ownership and event in native
        // code and returns only after the outcome is saved or refused.
        const auto issuance    = arguments.size() == 3U ? AsHandleUnsigned<std::uint32_t>(arguments[0]) : std::nullopt;
        const auto appearance  = arguments.size() == 3U ? AsHandleUnsigned<std::uint8_t>(arguments[1]) : std::nullopt;
        const auto chocoboName = arguments.size() == 3U ? AsHandleString(arguments[2]) : std::nullopt;
        if (!impl_->context.chocoboIssuanceHandler || !issuance || !appearance || !chocoboName)
        {
            return MakeHandleTable({ { "applied", false }, { "error", "invalid_request" } });
        }
        const auto result = impl_->context.chocoboIssuanceHandler({ character->id, *issuance, *appearance, *chocoboName });
        return MakeHandleTable({ { "applied", result.applied }, { "error", result.error } });
    }
    if (isPlayer && name == "isMateriaConversionReady")
    {
        return LuaHandleValue(arguments.empty() && kMateriaConversionRouteReady);
    }
    if (isPlayer && (name == "useResourceMedicine" || name == "useProtectMedicine" || name == "useAttributeMedicine" || name == "useTonicMedicine" || name == "useHarmfulMedicine" || name == "useCleanseMedicine"))
    {
        if (arguments.size() != 1 || !impl_->context.resourceMedicineHandler)
        {
            return LuaHandleValue(false);
        }
        const auto actor   = FindHandleValueField(arguments[0], "actorId");
        const auto package = FindHandleValueField(arguments[0], "itemPackage");
        const auto slot    = FindHandleValueField(arguments[0], "slot");
        if (!actor || !package || !slot)
        {
            return LuaHandleValue(false);
        }
        const auto actorId           = AsHandleUnsigned<std::uint32_t>(*actor);
        const auto medicinePackageId = AsHandleUnsigned<std::uint16_t>(*package);
        const auto slotId            = AsHandleUnsigned<std::uint16_t>(*slot);
        if (!actorId || *actorId != character->id || !medicinePackageId || *medicinePackageId != kCharacterItemPackageNormal || !slotId)
        {
            return LuaHandleValue(false);
        }
        return LuaHandleValue(impl_->context.resourceMedicineHandler({ *actorId, *medicinePackageId, *slotId, name == "useProtectMedicine" ? MapLuaMedicineUseKind::Protect : name == "useAttributeMedicine" ? MapLuaMedicineUseKind::Attribute
                                                                                                                                                                          : name == "useTonicMedicine"       ? MapLuaMedicineUseKind::Tonic
                                                                                                                                                                          : name == "useHarmfulMedicine"     ? MapLuaMedicineUseKind::Harmful
                                                                                                                                                                          : name == "useCleanseMedicine"     ? MapLuaMedicineUseKind::Cleanse
                                                                                                                                                                                                             : MapLuaMedicineUseKind::Resource }));
    }
    if (isPlayer && (name == "checkMateriaMeld" || name == "meldMateria"))
    {
        const auto refused = [](std::string error)
        {
            return MakeHandleTable({ { "ok", false }, { "error", std::move(error) } });
        };
        if (arguments.size() != 2 || !impl_->context.materiaMeldHandler)
        {
            return refused("unavailable");
        }
        std::array<std::uint16_t, 2> packages{};
        std::array<std::uint16_t, 2> slots{};
        for (std::size_t index = 0; index < 2; ++index)
        {
            const auto actor   = FindHandleValueField(arguments[index], "actorId");
            const auto package = FindHandleValueField(arguments[index], "itemPackage");
            const auto slot    = FindHandleValueField(arguments[index], "slot");
            if (!actor || !package || !slot)
            {
                return refused("invalid_input");
            }
            const auto actorId   = AsHandleUnsigned<std::uint32_t>(*actor);
            const auto packageId = AsHandleUnsigned<std::uint16_t>(*package);
            const auto slotId    = AsHandleUnsigned<std::uint16_t>(*slot);
            if (!actorId || *actorId != character->id || !packageId || !slotId)
            {
                return refused("invalid_input");
            }
            packages[index] = *packageId;
            slots[index]    = *slotId;
        }
        const auto result = impl_->context.materiaMeldHandler({ character->id, packages[0], slots[0], packages[1], slots[1], name == "meldMateria" });
        return MakeHandleTable({ { "ok", result.ok }, { "error", result.error }, { "equipmentItemId", static_cast<double>(result.equipmentItemId) }, { "materiaItemId", static_cast<double>(result.materiaItemId) }, { "polishMax", result.polishMax } });
    }
    if (isPlayer && name == "convertItemToMateria")
    {
        if (arguments.size() != 1 || !impl_->context.materiaConversionHandler)
        {
            return LuaHandleValue();
        }
        const auto actor   = FindHandleValueField(arguments[0], "actorId");
        const auto package = FindHandleValueField(arguments[0], "itemPackage");
        const auto slot    = FindHandleValueField(arguments[0], "slot");
        const auto table   = AsHandleTable(arguments[0]);
        if (!actor || !package || !slot || !table || !table->indexedFields.empty())
        {
            return LuaHandleValue();
        }
        const auto actorId          = AsHandleUnsigned<std::uint32_t>(*actor);
        const auto materiaPackageId = AsHandleUnsigned<std::uint8_t>(*package);
        const auto slotId           = AsHandleUnsigned<std::uint8_t>(*slot);
        if (!actorId || *actorId != character->id || !materiaPackageId || *materiaPackageId != kCharacterItemPackageNormal || !slotId)
        {
            return LuaHandleValue();
        }
        const auto result = impl_->context.materiaConversionHandler({ *actorId, *materiaPackageId, *slotId });
        return MakeHandleTable({ { "applied", result.applied }, { "replayed", result.replayed }, { "itemId", static_cast<double>(result.itemId) }, { "quality", static_cast<double>(result.quality) }, { "error", result.error } });
    }

    return {};
}

ArmResult CallEntityScope::CallPlayerTargetArms() const
{
    if (name == "getActorInInstance" && !arguments.empty())
    {
        const std::optional<std::uint32_t> actorId =
            AsHandleUnsigned<std::uint32_t>(arguments.front());
        return actorId.has_value() && impl_->EntityExists({ *actorId })
                   ? std::optional<LuaHandleValue>(LuaHandleValue::Reference(
                         LuaHandleKey::Entity({ *actorId })))
                   : std::optional<LuaHandleValue>(LuaHandleValue());
    }
    if (name == "getCursorTarget")
    {
        const std::uint32_t actorId = impl_->context.currentTarget.has_value()
                                          ? impl_->context.currentTarget->actorId
                                          : session.currentTarget;
        return actorId != 0 && actorId != kInvalidActorId && impl_->EntityExists({ actorId })
                   ? std::optional<LuaHandleValue>(LuaHandleValue::Reference(
                         LuaHandleKey::Entity({ actorId })))
                   : std::optional<LuaHandleValue>(LuaHandleValue());
    }

    return {};
}

ArmResult CallEntityScope::CallPlayerStatArms() const
{
    if (name == "getLocalVars")
    {
        // The session's variables with this dispatch's pending writes on top.
        std::map<std::string, double> variables(session.localVars.begin(), session.localVars.end());
        for (const auto& [variable, value] : impl_->localVars)
        {
            variables[variable] = static_cast<double>(value);
        }
        return MakeLocalVarsArray(variables);
    }
    if (name == "getLocalVar")
    {
        if (arguments.empty())
        {
            return 0.0;
        }
        const std::optional<std::string> variableArg = HandleStringOr(arguments[0], std::string());
        if (!variableArg.has_value())
        {
            return std::nullopt;
        }
        const std::string variable = *variableArg;
        const auto        pending  = impl_->localVars.find(variable);
        if (pending != impl_->localVars.end())
        {
            return static_cast<double>(pending->second);
        }
        const auto found = session.localVars.find(variable);
        return found == session.localVars.end() ? 0.0 : static_cast<double>(found->second);
    }
    if (name == "isDiscipleOfWar" || name == "isDiscipleOfMagic" ||
        name == "isDiscipleOfHand" || name == "isDiscipleOfLand")
    {
        const ClassId classId = character->parameters.mainSkill;
        if (name == "isDiscipleOfWar")
        {
            return classId == ClassId::Pug || classId == ClassId::Gla || classId == ClassId::Mrd || classId == ClassId::Arc || classId == ClassId::Lnc;
        }
        if (name == "isDiscipleOfMagic")
        {
            return classId == ClassId::Thm || classId == ClassId::Cnj;
        }
        if (name == "isDiscipleOfHand")
        {
            return classId >= ClassId::Crp && classId <= ClassId::Cul;
        }
        return classId >= ClassId::Min && classId <= ClassId::Fsh;
    }
    if (name == "hasAetheryteNodeUnlocked")
    {
        if (arguments.empty())
        {
            return false;
        }
        const std::optional<std::uint32_t> idArg = HandleUnsignedOr<std::uint32_t>(arguments[0], 0);
        if (!idArg.has_value())
        {
            return std::nullopt;
        }
        const std::uint32_t id = *idArg;
        return std::find(character->unlockedAetherytes.begin(), character->unlockedAetherytes.end(), id) !=
               character->unlockedAetherytes.end();
    }
    if (name == "hasCommand")
    {
        if (arguments.empty())
        {
            return false;
        }
        const std::optional<std::uint32_t> idArg = HandleUnsignedOr<std::uint32_t>(arguments[0], 0);
        if (!idArg.has_value())
        {
            return std::nullopt;
        }
        const std::uint32_t id = *idArg;
        return std::find(character->acquiredCommands.begin(), character->acquiredCommands.end(), id) !=
               character->acquiredCommands.end();
    }
    // Traits share command acquisition: a learned trait id is an acquired
    // command id, so hasTrait reads the same set scripts already query.
    if (name == "hasTrait")
    {
        if (arguments.empty())
        {
            return false;
        }
        const std::optional<std::uint32_t> idArg = HandleUnsignedOr<std::uint32_t>(arguments[0], 0);
        if (!idArg.has_value())
        {
            return std::nullopt;
        }
        const std::uint32_t id      = *idArg;
        const auto&         derived = impl_->context.derivedTraitIds;
        return std::find(character->acquiredCommands.begin(), character->acquiredCommands.end(), id) !=
                   character->acquiredCommands.end() ||
               std::find(derived.begin(), derived.end(), static_cast<std::int32_t>(id)) != derived.end();
    }
    if (name == "getLevel")
    {
        return static_cast<double>(character->parameters.mainSkillLevel);
    }
    if (name == "getClass")
    {
        return static_cast<double>(character->parameters.mainSkill);
    }
    if (name == "getJob")
    {
        return static_cast<double>(character->currentJob);
    }
    if (name == "openWorldCoffer")
    {
        if (!arguments.empty())
        {
            return false;
        }
        const auto actorId = session.currentEventOwner;
        if (actorId == 0 || !std::any_of(impl_->context.worldActors.begin(), impl_->context.worldActors.end(), [actorId](const auto& actor)
                                         {
                                             return actor.actorId == actorId && actor.isOpenWorldCoffer;
                                         }))
        {
            return false;
        }
        const std::array owner{ LuaHandleValue(static_cast<double>(actorId)) };
        impl_->Record(LuaHandleKey::Entity(key), name, owner);
        return true;
    }
    if (name == "useFood")
    {
        if (arguments.size() != 7)
        {
            return false;
        }
        const auto  selected   = CommandTargetId(session);
        const auto  itemTarget = selected == kInvalidActorId ? 0U : selected;
        const auto  package    = AsHandleUnsigned<std::uint16_t>(arguments[0]);
        const auto  slot       = AsHandleUnsigned<std::uint16_t>(arguments[1]);
        const auto  exact      = std::holds_alternative<std::string>(arguments[2].value)
                                     ? ExactServerItemId(arguments[2])
                                     : std::nullopt;
        const auto  item       = AsHandleUnsigned<std::uint32_t>(arguments[3]);
        const auto  quantity   = AsHandleUnsigned<std::uint32_t>(arguments[4]);
        const auto  quality    = AsHandleUnsigned<std::uint8_t>(arguments[5]);
        const auto  target     = AsHandleUnsigned<std::uint32_t>(arguments[6]);
        const auto* owned      = package ? FindCharacterItemPackage(*character, *package) : nullptr;
        if (!slot || !exact || !item || !quantity || *quantity == 0 || !quality || !target ||
            !owned || *slot >= owned->items.size() || session.currentEventOwner == 0 ||
            owned->items[*slot].serverItemId != *exact || owned->items[*slot].itemId != *item ||
            owned->items[*slot].quantity != *quantity || owned->items[*slot].quality != *quality ||
            *target != itemTarget)
        {
            return false;
        }
        std::vector<LuaHandleValue> routed(arguments.begin(), arguments.end());
        routed.emplace_back(static_cast<double>(session.currentEventOwner));
        routed.emplace_back(static_cast<double>(session.currentEventType));
        routed.emplace_back(session.currentEventName);
        impl_->Record(LuaHandleKey::Entity(key), name, routed);
        return true;
    }
    if (name == "getMod")
    {
        if (arguments.empty())
        {
            return 0.0;
        }
        const std::optional<std::uint32_t> modifierIdArg = HandleUnsignedOr<std::uint32_t>(arguments[0], 0);
        if (!modifierIdArg.has_value())
        {
            return std::nullopt;
        }
        const std::uint32_t modifierId = *modifierIdArg;
        std::int32_t        rawValue   = 0;
        for (const MapActorModifierState& modifier : session.actorModifiers)
        {
            if (modifier.actorId == key.actorId && modifier.modifierId == modifierId)
            {
                rawValue = modifier.value;
                break;
            }
        }
        const auto nowMillis = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                                              std::chrono::system_clock::now().time_since_epoch())
                                                              .count());
        // Base attributes, accuracy and magic potencies read the character projection,
        // which already includes attribute medicine, so the overlay is skipped.
        std::int32_t owned = 0;
        if (key.actorId == character->id)
        {
            const CharacterParameters& parameters = character->parameters;
            switch (modifierId)
            {
                case 3U:
                    owned = parameters.strength;
                    break;
                case 4U:
                    owned = parameters.vitality;
                    break;
                case 5U:
                    owned = parameters.dexterity;
                    break;
                case 6U:
                    owned = parameters.intelligence;
                    break;
                case 7U:
                    owned = parameters.mind;
                    break;
                case 8U:
                    owned = parameters.piety;
                    break;
                case 15U:
                    owned = parameters.accuracy;
                    break;
                case 24U:
                    owned = parameters.healingMagicPotency;
                    break;
                case 25U:
                    owned = parameters.enhancementMagicPotency;
                    break;
                case 26U:
                    owned = parameters.enfeeblingMagicPotency;
                    break;
                case 37U:
                    owned = parameters.magicCritPotency;
                    break;
                case 59U:
                    owned = static_cast<std::int32_t>(PlayerWeaponAttackDelay(
                        session, impl_->context.items));
                    break;
                default:
                    owned = PlayerAttributeMedicineModifier(*character, modifierId, nowMillis);
                    break;
            }
        }
        return static_cast<double>(rawValue) + owned;
    }
    if (name == "addMod" || name == "subtractMod")
    {
        if (arguments.size() < 2)
        {
            return std::nullopt;
        }
        const std::optional<std::uint32_t> modifierIdArg = HandleUnsignedOr<std::uint32_t>(arguments[0], 0);
        if (!modifierIdArg.has_value())
        {
            return std::nullopt;
        }
        const std::uint32_t               modifierId = *modifierIdArg;
        const std::optional<std::int32_t> deltaArg   = HandleSignedOr<std::int32_t>(arguments[1], 0);
        if (!deltaArg.has_value())
        {
            return std::nullopt;
        }
        const std::int32_t delta   = *deltaArg;
        std::int32_t       current = 0;
        for (const MapActorModifierState& modifier : session.actorModifiers)
        {
            if (modifier.actorId == key.actorId && modifier.modifierId == modifierId)
            {
                current = modifier.value;
                break;
            }
        }
        const std::int64_t wide = name == "subtractMod" ? static_cast<std::int64_t>(current) - delta
                                                        : static_cast<std::int64_t>(current) + delta;
        if (wide < std::numeric_limits<std::int32_t>::min() || wide > std::numeric_limits<std::int32_t>::max())
        {
            return std::nullopt;
        }
        const auto                          updated = static_cast<std::int32_t>(wide);
        const std::array<LuaHandleValue, 2> routed  = {
            static_cast<double>(modifierId), static_cast<double>(updated)
        };
        impl_->Record(
            LuaHandleKey::Entity(key),
            "setMod",
            std::span<const LuaHandleValue>(routed.data(), routed.size()));
        return LuaHandleValue();
    }
    if (name == "getMP")
    {
        return static_cast<double>(impl_->pendingPlayerMp.value_or(character->parameters.mp));
    }
    if (name == "setMP" || name == "addMP")
    {
        if (arguments.empty())
        {
            return std::nullopt;
        }
        const std::optional<std::uint32_t> amountArg = HandleUnsignedOr<std::uint32_t>(arguments[0], 0);
        if (!amountArg.has_value())
        {
            return std::nullopt;
        }
        const std::uint32_t amount = *amountArg;
        const std::uint32_t updated =
            name == "addMP" ? impl_->pendingPlayerMp.value_or(character->parameters.mp) + amount : amount;
        impl_->pendingPlayerMp                     = std::min<std::uint32_t>(updated, character->parameters.mpMax);
        const std::array<LuaHandleValue, 1> routed = { static_cast<double>(*impl_->pendingPlayerMp) };
        impl_->Record(
            LuaHandleKey::Entity(key),
            "setMP",
            std::span<const LuaHandleValue>(routed.data(), routed.size()));
        return LuaHandleValue();
    }
    if (name == "addHP" || name == "delHP")
    {
        if (arguments.empty())
        {
            return std::nullopt;
        }
        const std::optional<std::uint32_t> amountArg = HandleUnsignedOr<std::uint32_t>(arguments[0], 0);
        if (!amountArg.has_value())
        {
            return std::nullopt;
        }
        const std::uint32_t amount = *amountArg;
        const std::uint32_t updated =
            name == "addHP" ? character->parameters.hp + amount
                            : (amount >= character->parameters.hp ? 0U
                                                                  : character->parameters.hp - amount);
        const std::array<LuaHandleValue, 1> routed = { static_cast<double>(updated) };
        impl_->Record(
            LuaHandleKey::Entity(key),
            "setHP",
            std::span<const LuaHandleValue>(routed.data(), routed.size()));
        return LuaHandleValue();
    }
    if (name == "addTP")
    {
        if (arguments.empty())
        {
            return std::nullopt;
        }
        const std::optional<std::uint32_t> amountArg = HandleUnsignedOr<std::uint32_t>(arguments[0], 0);
        if (!amountArg.has_value())
        {
            return std::nullopt;
        }
        const std::uint32_t                 amount  = *amountArg;
        const std::uint32_t                 updated = character->parameters.tp + amount;
        const std::array<LuaHandleValue, 1> routed  = { static_cast<double>(updated) };
        impl_->Record(
            LuaHandleKey::Entity(key),
            "setTP",
            std::span<const LuaHandleValue>(routed.data(), routed.size()));
        return LuaHandleValue();
    }
    if (name == "getHPP")
    {
        if (character->parameters.hpMax == 0)
        {
            return 0.0;
        }
        return static_cast<double>(character->parameters.hp) * 100.0 /
               static_cast<double>(character->parameters.hpMax);
    }
    if (name == "hasItemEquippedInSlot")
    {
        if (arguments.size() < 2)
        {
            return false;
        }
        const std::optional<std::uint32_t> itemIdArg = HandleUnsignedOr<std::uint32_t>(arguments[0], 0);
        if (!itemIdArg.has_value())
        {
            return std::nullopt;
        }
        const std::uint32_t                itemId  = *itemIdArg;
        const std::optional<std::uint16_t> slotArg = HandleUnsignedOr<std::uint16_t>(arguments[1], 0);
        if (!slotArg.has_value())
        {
            return std::nullopt;
        }
        const std::uint16_t slot = *slotArg;
        for (const CharacterEquipmentEntry& entry : character->activeEquipment.entries)
        {
            if (entry.equipSlot == slot && entry.itemId == itemId)
            {
                return true;
            }
        }
        return false;
    }
    if (name == "returnHome")
    {
        // Releases the corpse to its homepoint through the Return path.
        // No arguments: the caller always returns itself.
        impl_->Record(LuaHandleKey::Entity(key), "returnHome", arguments);
        return LuaHandleValue();
    }
    if (name == "isTrading")
    {
        return session.activeTradeTransaction.has_value();
    }
    if (name == "isTradeAccepted")
    {
        return session.activeTradeTransaction.has_value() && session.activeTradeTransaction->isAccepted;
    }
    if (isPlayer && name == "addTradeItem")
    {
        // A refused add must not be recorded: a failed action would drop the
        // script's reply and leave the tray waiting.
        const auto tradeSlot = arguments.size() == 3 ? AsHandleUnsigned<std::uint16_t>(arguments[0]) : std::nullopt;
        const auto quantity  = arguments.size() == 3 ? AsHandleUnsigned<std::uint32_t>(arguments[2]) : std::nullopt;
        const auto itemRef   = arguments.size() == 3 ? AsHandleTable(arguments[1]) : nullptr;
        const auto actor     = itemRef ? FindHandleValueField(arguments[1], "actorId") : nullptr;
        const auto package   = itemRef ? FindHandleValueField(arguments[1], "itemPackage") : nullptr;
        const auto slot      = itemRef ? FindHandleValueField(arguments[1], "slot") : nullptr;
        if (!tradeSlot || !quantity || !actor || !package || !slot)
        {
            return false;
        }
        const auto actorId    = AsHandleUnsigned<std::uint32_t>(*actor);
        const auto packageId  = AsHandleUnsigned<std::uint16_t>(*package);
        const auto sourceSlot = AsHandleUnsigned<std::uint16_t>(*slot);
        if (!actorId || !packageId || !sourceSlot || *actorId != session.ActorId())
        {
            return false;
        }
        const auto findItem = [this](std::uint32_t itemId) -> std::optional<MapLuaItemEntry>
        {
            const auto& items = impl_->context.items;
            const auto  entry = std::find_if(items.begin(), items.end(), [itemId](const MapLuaItemEntry& candidate)
                                             {
                                                return candidate.itemId == itemId;
                                             });
            return entry != items.end() ? std::optional<MapLuaItemEntry>(*entry) : std::nullopt;
        };
        const EventRuntimeError refusal = CheckTradeItem(session, *tradeSlot, *packageId, *sourceSlot, *quantity, findItem);
        if (refusal != EventRuntimeError::None && refusal != EventRuntimeError::DamagedItem)
        {
            return false;
        }
        // A damaged item is still recorded so the runtime sends its refusal row.
        impl_->Record(LuaHandleKey::Entity(key), "addTradeItem", arguments);
        return refusal == EventRuntimeError::None;
    }
    if (name == "getTradePartner")
    {
        return session.activeTradeTransaction.has_value()
                   ? std::optional<LuaHandleValue>(LuaHandleValue::Reference(
                         LuaHandleKey::Entity({ session.activeTradeTransaction->otherTraderActorId })))
                   : std::optional<LuaHandleValue>(LuaHandleValue());
    }
    if (name == "getEquipment")
    {
        return LuaHandleValue::Reference(LuaHandleKey::Entity(key), { "equipment" });
    }
    if (name == "examinePlayer")
    {
        if (arguments.size() != 1)
        {
            return std::nullopt;
        }
        const std::optional<std::uint32_t> targetActorId = HandleEntityActorId(arguments.front());
        if (!targetActorId.has_value() || *targetActorId == 0 || *targetActorId == key.actorId ||
            !impl_->EntityExists({ *targetActorId }))
        {
            return std::nullopt;
        }
        impl_->Record(LuaHandleKey::Entity(key), name, arguments);
        return LuaHandleValue();
    }
    if (name == "getItemPackage")
    {
        if (arguments.empty())
        {
            return LuaHandleValue();
        }
        const std::optional<std::uint16_t> idArg = HandleUnsignedOr<std::uint16_t>(arguments[0], 0);
        if (!idArg.has_value())
        {
            return std::nullopt;
        }
        const std::uint16_t id = *idArg;
        return LuaHandleValue::Reference(LuaHandleKey::Entity(key), { "itemPackages", std::to_string(id) });
    }
    if (name == "setCharVar" && arguments.size() >= 2)
    {
        const std::optional<std::string>  variable = AsHandleString(arguments[0]);
        const std::optional<std::int32_t> value    = AsHandleSigned<std::int32_t>(arguments[1]);
        // The expiry is validated like the decoder does, so a dropped write never reaches the projection.
        const std::optional<std::uint32_t> expiry =
            arguments.size() > 2 ? HandleUnsignedOr<std::uint32_t>(arguments[2], 0U) : std::optional<std::uint32_t>(0U);
        if (!variable.has_value() || !value.has_value() || !expiry.has_value())
        {
            return std::nullopt;
        }
        impl_->characterVars[*variable] = *value;
    }
    else if (name == "incrementCharVar" && !arguments.empty())
    {
        const std::optional<std::string> variable = AsHandleString(arguments[0]);
        // An omitted or nil delta is one, as in the recorded decoder.
        const std::optional<std::int32_t> amount =
            arguments.size() > 1 ? HandleSignedOr<std::int32_t>(arguments[1], 1) : std::optional<std::int32_t>(1);
        if (!variable.has_value() || !amount.has_value())
        {
            return std::nullopt;
        }
        const std::array<LuaHandleValue, 1> readArgs = { *variable };
        const double                        current  = AsHandleNumber(CallEntityMethod(key, "getCharVar", readArgs).value()).value_or(0.0);
        impl_->characterVars[*variable]              = static_cast<std::int32_t>(current + *amount);
    }
    else if (name == "setLocalVar" && arguments.size() >= 2)
    {
        const std::optional<std::string>   variable = AsHandleString(arguments[0]);
        const std::optional<std::uint32_t> value    = AsHandleUnsigned<std::uint32_t>(arguments[1]);
        if (!variable.has_value() || !value.has_value())
        {
            return std::nullopt;
        }
        impl_->localVars[*variable] = *value;
    }
    else if (name == "equipAbility")
    {
        // EquipAbilityCommand submits the raw widget slot and command id. Do
        // not inspect or mutate the session hotbar here: the map applier owns
        // slot selection, active-class checks, persistence, and projection.
        if (arguments.size() != 2)
        {
            return std::nullopt;
        }
        if (!AsHandleNumber(arguments[0]).has_value() || !AsHandleNumber(arguments[1]).has_value())
        {
            return std::nullopt;
        }
        impl_->Record(LuaHandleKey::Entity(key), name, arguments);
        return LuaHandleValue();
    }

    return {};
}

ArmResult CallEntityScope::CallPlayerCleanupArms() const
{
    if (name == "clearVarsWithPrefix")
    {
        if (!arguments.empty())
        {
            const std::optional<std::string> prefix = AsHandleString(arguments.front());
            if (prefix.has_value())
            {
                impl_->characterVarClearedPrefixes.insert(*prefix);
                for (auto it = impl_->characterVars.begin();
                     it != impl_->characterVars.end();)
                {
                    it = HasNamePrefix(it->first, *prefix)
                             ? impl_->characterVars.erase(it)
                             : ++it;
                }
            }
        }
        impl_->Record(LuaHandleKey::Entity(key), name, arguments);
        return LuaHandleValue();
    }

    if ((name == "kickEvent" || name == "kickCommandEvent") && !arguments.empty())
    {
        // A director handle's identity domain flips from generated to
        // registered when the create applies, so a handle captured before a
        // coroutine yield can never revalidate; record the id as a plain
        // number, as changeZoneContent does for its content-area handle.
        std::vector<LuaHandleValue> routed(arguments.begin(), arguments.end());
        if (const auto* reference =
                std::get_if<lua::LuaHandleReference>(&arguments.front().value);
            reference != nullptr &&
            reference->key.kind == lua::LuaHandleKind::Entity)
        {
            routed[0] = LuaHandleValue(
                static_cast<double>(reference->key.entity.actorId));
        }
        impl_->Record(LuaHandleKey::Entity(key), name, routed);
        return LuaHandleValue();
    }

    return {};
}

[[nodiscard]] MapLuaRuntimeAction MakeOwnedFoodAction(const lua::LuaCallbackTableRecordedCall& call)
{
    MapLuaRuntimeAction action;
    action.kind = MapLuaRuntimeActionKind::PlayerUseFood;
    if (call.arguments.size() != 10)
    {
        return action;
    }
    const auto package  = ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 0);
    const auto slot     = ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 1);
    const auto instance = ReadStringArgument(call.arguments, 2);
    const auto item     = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 3);
    const auto quantity = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 4);
    const auto quality  = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 5);
    const auto target   = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 6);
    const auto owner    = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 7);
    const auto type     = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 8);
    const auto name     = ReadStringArgument(call.arguments, 9);
    if (!package || !slot || !instance || instance->empty() || instance->front() == '0' ||
        !item || !quantity || *quantity == 0 || !quality || !target || !owner || !type || !name)
    {
        return action;
    }
    std::uint64_t exact  = 0;
    const auto    parsed = std::from_chars(instance->data(), instance->data() + instance->size(), exact);
    if (parsed.ec != std::errc{} || parsed.ptr != instance->data() + instance->size() || exact == 0)
    {
        return action;
    }
    action.foodRequest = MapLuaOwnedFoodRequest{ *package, *slot, exact, *item, *quantity, *quality, *target, *owner, *type, *name };
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetHpAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId)
{
    std::size_t   valueIndex = 0;
    std::uint32_t actorId    = characterId;
    if (call.arguments.size() >= 2)
    {
        const std::optional<std::uint32_t> routedActorId =
            ReadActorIdOrNumberArgument(call.arguments, 0);
        if (!routedActorId.has_value())
        {
            return std::nullopt;
        }
        actorId    = *routedActorId;
        valueIndex = 1;
    }
    std::optional<std::uint32_t> value =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, valueIndex);
    if (!value.has_value() || actorId == 0)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::PlayerSetHp;
    action.actorId = actorId;
    action.hpValue = *value;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetResourceAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId,
    MapLuaRuntimeActionKind                  kind)
{
    std::size_t   valueIndex = 0;
    std::uint32_t actorId    = characterId;
    if (call.arguments.size() >= 2)
    {
        const std::optional<std::uint32_t> routedActorId =
            ReadActorIdOrNumberArgument(call.arguments, 0);
        if (!routedActorId.has_value())
        {
            return std::nullopt;
        }
        actorId    = *routedActorId;
        valueIndex = 1;
    }

    const std::optional<std::uint32_t> value =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, valueIndex);
    if (!value.has_value() || actorId == 0)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = kind;
    action.actorId = actorId;
    if (kind == MapLuaRuntimeActionKind::PlayerSetMp ||
        kind == MapLuaRuntimeActionKind::PlayerSetMaxMp)
    {
        action.mpValue = *value;
    }
    else
    {
        action.tpValue = *value;
    }
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetClassJobAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint8_t> classId =
        ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 0);
    const std::optional<std::uint8_t> jobId =
        ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 1);
    if (!classId.has_value() || *classId == 0U || !jobId.has_value() ||
        call.arguments.size() != 2)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::PlayerSetClassJob;
    action.playerClassId = *classId;
    action.playerJobId   = *jobId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetGrandCompanyAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId)
{
    const bool        routed  = call.arguments.size() == 3U;
    const std::size_t offset  = routed ? 1U : 0U;
    const auto        actorId = routed ? ReadActorIdOrNumberArgument(call.arguments, 0) : std::optional<std::uint32_t>{ characterId };
    const auto        company = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, offset);
    const auto        rank    = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, offset + 1U);
    if (call.arguments.size() != offset + 2U || !actorId || *actorId == 0U || !company || !rank)
    {
        return std::nullopt;
    }
    MapLuaRuntimeAction action;
    action.kind             = MapLuaRuntimeActionKind::PlayerSetGrandCompany;
    action.actorId          = *actorId;
    action.grandCompanyId   = *company;
    action.grandCompanyRank = *rank;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerInductGrandCompanyRecruitAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId)
{
    const bool        routed  = call.arguments.size() == 2U;
    const std::size_t offset  = routed ? 1U : 0U;
    const auto        actorId = routed ? ReadActorIdOrNumberArgument(call.arguments, 0) : std::optional<std::uint32_t>{ characterId };
    const auto        company = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, offset);
    if (call.arguments.size() != offset + 1U || !actorId || *actorId == 0U || !company)
    {
        return std::nullopt;
    }
    MapLuaRuntimeAction action;
    action.kind           = MapLuaRuntimeActionKind::PlayerInductGrandCompanyRecruit;
    action.actorId        = *actorId;
    action.grandCompanyId = *company;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerChangeJobAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint8_t> mode =
        ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 0);
    if (!mode.has_value() || call.arguments.size() != 1)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::PlayerChangeJob;
    action.playerJobMode = *mode;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetBonusPointAllocationAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    if (call.arguments.size() != 7)
    {
        return std::nullopt;
    }

    const std::optional<std::uint8_t> classId =
        ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 0);
    const std::optional<std::uint32_t> strength =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    const std::optional<std::uint32_t> vitality =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 2);
    const std::optional<std::uint32_t> dexterity =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 3);
    const std::optional<std::uint32_t> intelligence =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 4);
    const std::optional<std::uint32_t> mind =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 5);
    const std::optional<std::uint32_t> piety =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 6);
    if (!classId.has_value() || !strength.has_value() || !vitality.has_value() ||
        !dexterity.has_value() || !intelligence.has_value() || !mind.has_value() ||
        !piety.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                   = MapLuaRuntimeActionKind::PlayerSetBonusPointAllocation;
    action.bonusPointClassId      = *classId;
    action.bonusPointStrength     = *strength;
    action.bonusPointVitality     = *vitality;
    action.bonusPointDexterity    = *dexterity;
    action.bonusPointIntelligence = *intelligence;
    action.bonusPointMind         = *mind;
    action.bonusPointPiety        = *piety;
    return action;
}

// Raise and recast reset take no arguments for the caller, or the routed
// actor id when a GM names another player.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerTargetOnlyAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId,
    MapLuaRuntimeActionKind                  kind)
{
    std::uint32_t actorId = characterId;
    if (call.arguments.size() == 1)
    {
        const std::optional<std::uint32_t> routedActorId =
            ReadActorIdOrNumberArgument(call.arguments, 0);
        if (!routedActorId.has_value())
        {
            return std::nullopt;
        }
        actorId = *routedActorId;
    }
    else if (!call.arguments.empty())
    {
        return std::nullopt;
    }
    if (actorId == 0)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = kind;
    action.actorId = actorId;
    return action;
}

// A dropped raise would still let the item be consumed, so a malformed call
// becomes one for actor 0, which is refused on apply.
[[nodiscard]] MapLuaRuntimeAction MakePlayerRaiseAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId)
{
    MapLuaRuntimeAction refused;
    refused.kind = MapLuaRuntimeActionKind::PlayerRaise;
    if (call.arguments.size() != 2U)
    {
        return MakePlayerTargetOnlyAction(call, characterId, MapLuaRuntimeActionKind::PlayerRaise).value_or(refused);
    }
    const std::optional<std::uint32_t> actorId = ReadActorIdOrNumberArgument(call.arguments, 0);
    const std::optional<double>        chance  = ReadNumberArgument(call.arguments, 1);
    if (!actorId.has_value() || !chance.has_value() || *chance <= 0.0 || *chance > 1.0)
    {
        return refused;
    }
    MapLuaRuntimeAction action = refused;
    action.actorId             = *actorId;
    action.raiseSuccessChance  = *chance;
    return action;
}

// target:offerRaise(suppressPenalty) records the routed target actor id first.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerOfferRaiseAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint32_t> actorId  = ReadActorIdArgument(call.arguments, 0);
    const std::optional<bool>          suppress = ReadBooleanArgument(call.arguments, 1);
    if (call.arguments.size() != 2U || !actorId.has_value() || *actorId == 0U || !suppress.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                 = MapLuaRuntimeActionKind::PlayerOfferRaise;
    action.actorId              = *actorId;
    action.suppressRaisePenalty = *suppress;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerAddExpAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> amount =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!amount.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind      = MapLuaRuntimeActionKind::PlayerAddExp;
    action.expAmount = *amount;
    action.expReward = ReadBooleanArgument(call.arguments, 1).value_or(false);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeRosterPlayerAddExpAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> amount =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    if (!amount.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind      = MapLuaRuntimeActionKind::PlayerAddExp;
    action.expAmount = *amount;
    action.expReward = ReadBooleanArgument(call.arguments, 2).value_or(false);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetNpcLinkshellStateAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint16_t> linkshellId =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 0);
    std::optional<std::uint32_t> state =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    if (!linkshellId.has_value() || !state.has_value() || call.arguments.size() != 2)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind              = MapLuaRuntimeActionKind::PlayerSetNpcLinkshellState;
    action.npcLinkshellId    = *linkshellId;
    action.npcLinkshellState = *state;
    return action;
}

// The pearl sheet row is one-based, the wire index zero-based; newNpcLsMsg maps
// them the same way. INACTIVE is the only state meaning owned and not ringing.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerGrantNpcLinkshellAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint16_t> sheetRow =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 0);
    if (!sheetRow.has_value() || *sheetRow == 0 ||
        *sheetRow > kNpcLinkshellChatCount || call.arguments.size() != 1)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind              = MapLuaRuntimeActionKind::PlayerSetNpcLinkshellState;
    action.npcLinkshellId    = static_cast<std::uint16_t>(*sheetRow - 1);
    action.npcLinkshellState = kNpcLinkshellInactive;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSimulateBattleNpcKillAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorClassId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    if (!actorClassId.has_value() || *actorClassId == 0U || call.arguments.size() != 1)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                = MapLuaRuntimeActionKind::PlayerSimulateBattleNpcKill;
    action.contentActorClassId = *actorClassId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeTradeOfferAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> playerActorId =
        ReadActorIdArgument(call.arguments, 0);
    if (!playerActorId.has_value() || call.arguments.size() < 2)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::WorldManagerRequestTradeOffer;
    action.actorId = *playerActorId;

    if (call.arguments[1].type == lua::LuaCallbackArgumentType::String)
    {
        std::optional<std::string> targetName = ReadStringArgument(call.arguments, 1);
        if (!targetName.has_value() || targetName->empty())
        {
            return std::nullopt;
        }

        action.tradeTargetName = std::move(*targetName);
        return action;
    }

    if (call.arguments[1].type == lua::LuaCallbackArgumentType::ActorId ||
        call.arguments[1].type == lua::LuaCallbackArgumentType::Number)
    {
        std::optional<std::uint32_t> targetActorId =
            ReadActorIdOrNumberArgument(call.arguments, 1);
        if (!targetActorId.has_value() || *targetActorId == 0U)
        {
            return std::nullopt;
        }

        action.tradeTargetActorId = *targetActorId;
        return action;
    }

    return std::nullopt;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeTradeCancelAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> playerActorId =
        ReadActorIdArgument(call.arguments, 0);
    if (!playerActorId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::WorldManagerRequestTradeCancel;
    action.actorId = *playerActorId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeTradeAcceptRequestAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> playerActorId =
        ReadActorIdArgument(call.arguments, 0);
    if (!playerActorId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    const auto          partner = ReadActorIdArgument(call.arguments, 1);
    if (!partner.has_value())
    {
        return std::nullopt;
    }
    action.kind               = MapLuaRuntimeActionKind::WorldManagerRequestTradeAccept;
    action.actorId            = *playerActorId;
    action.tradeTargetActorId = *partner;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetPartySignAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const auto signId = ReadSignedNumberArgument<std::int32_t>(call.arguments, 0);
    if (!signId.has_value() || *signId < 0)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                   = MapLuaRuntimeActionKind::PlayerSetPartySign;
    action.partySignId            = static_cast<std::uint32_t>(*signId);
    action.partySignTargetActorId = ReadActorIdOrNumberArgument(call.arguments, 1);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetAwayAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<bool> away = ReadBooleanArgument(call.arguments, 0);
    if (!away.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind = MapLuaRuntimeActionKind::PlayerSetAway;
    action.away = *away;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetGearHiddenAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const auto                slot   = ReadSignedNumberArgument<std::int32_t>(call.arguments, 0);
    const std::optional<bool> hidden = ReadBooleanArgument(call.arguments, 1);
    if (!slot.has_value() || !hidden.has_value() ||
        (*slot != kEquipSlotHead && *slot != kEquipSlotMainHand))
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind       = MapLuaRuntimeActionKind::PlayerSetGearHidden;
    action.gearSlot   = static_cast<std::uint16_t>(*slot);
    action.gearHidden = *hidden;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetActionQueueEnabledAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<bool> enabled = ReadBooleanArgument(call.arguments, 0);
    if (!enabled.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::PlayerSetActionQueueEnabled;
    action.actionQueueOn = *enabled;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetModAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId)
{
    std::size_t   modifierIndex = 0;
    std::uint32_t actorId       = characterId;
    if (call.arguments.size() >= 3)
    {
        std::optional<std::uint32_t> recordedActorId =
            ReadActorIdOrNumberArgument(call.arguments, 0);
        if (!recordedActorId.has_value())
        {
            return std::nullopt;
        }

        actorId       = *recordedActorId;
        modifierIndex = 1;
    }

    std::optional<std::uint32_t> modifierId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, modifierIndex);
    std::optional<std::int32_t> value =
        ReadSignedNumberArgument<std::int32_t>(call.arguments, modifierIndex + 1);
    if (!modifierId.has_value() || !value.has_value() || characterId == 0)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::PlayerSetMod;
    action.actorId       = actorId;
    action.modifierId    = *modifierId;
    action.modifierValue = *value;
    return action;
}

// A variable write, so a failed save stops the fee queued behind it.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetFavoredAetheryteAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId)
{
    const std::optional<std::uint32_t> slot        = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    const std::optional<std::int32_t>  aetheryteId = ReadSignedNumberArgument<std::int32_t>(call.arguments, 1);
    if (!slot.has_value() || *slot < 1U || *slot > kFavoredAetheryteVarNames.size() ||
        !aetheryteId.has_value() || *aetheryteId <= 0 || characterId == 0)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind     = MapLuaRuntimeActionKind::PlayerSetVar;
    action.actorId  = characterId;
    action.varName  = std::string(kFavoredAetheryteVarNames[*slot - 1U]);
    action.varValue = *aetheryteId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetVarAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId)
{
    std::uint32_t               targetCharacterId = 0;
    const std::size_t           offset            = ReadTargetCharacter(call.arguments, targetCharacterId);
    std::optional<std::string>  name              = ReadStringArgument(call.arguments, offset);
    std::optional<std::int32_t> value             = ReadSignedNumberArgument<std::int32_t>(call.arguments, offset + 1);
    if (!name.has_value() || !value.has_value() || characterId == 0)
    {
        return std::nullopt;
    }

    const std::optional<std::uint32_t> expiry =
        ReadOptionalUnsignedArgument<std::uint32_t>(call.arguments, offset + 2, 0U);
    if (!expiry.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind              = MapLuaRuntimeActionKind::PlayerSetVar;
    action.targetCharacterId = targetCharacterId;
    action.actorId           = characterId;
    action.varName           = std::move(*name);
    action.varValue          = *value;
    action.varExpiry         = *expiry;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerIncrementVarAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId)
{
    std::optional<std::string> name = ReadStringArgument(call.arguments, 0);
    if (!name.has_value() || characterId == 0)
    {
        return std::nullopt;
    }

    const std::optional<std::int32_t> delta =
        ReadOptionalSignedArgument<std::int32_t>(call.arguments, 1, 1);
    if (!delta.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind     = MapLuaRuntimeActionKind::PlayerIncrementVar;
    action.actorId  = characterId;
    action.varName  = std::move(*name);
    action.varValue = *delta;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetVarExpirationAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId)
{
    std::optional<std::string>   name   = ReadStringArgument(call.arguments, 0);
    std::optional<std::uint32_t> expiry = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    if (!name.has_value() || !expiry.has_value() || characterId == 0)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind      = MapLuaRuntimeActionKind::PlayerSetVarExpiration;
    action.actorId   = characterId;
    action.varName   = std::move(*name);
    action.varExpiry = *expiry;
    return action;
}

// Numeric graphics and nil clears become slot writes.
// Item tables lack model ids, so their calls preserve the existing slot.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerGraphicChangeAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId,
    bool                                     allowActorPrefix)
{
    std::size_t   argumentOffset = 0;
    std::uint32_t actorId        = characterId;
    if (allowActorPrefix && (call.arguments.size() == 3 || call.arguments.size() == 6))
    {
        const std::optional<std::uint32_t> routedActorId =
            ReadActorIdOrNumberArgument(call.arguments, 0);
        if (!routedActorId.has_value())
        {
            return std::nullopt;
        }
        actorId        = *routedActorId;
        argumentOffset = 1;
    }
    std::optional<std::uint8_t> slot =
        ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, argumentOffset);
    if (!slot.has_value() || actorId == 0)
    {
        return std::nullopt;
    }

    std::uint32_t     value         = 0;
    const std::size_t argumentCount = call.arguments.size() - argumentOffset;
    if (argumentCount >= 5)
    {
        const std::optional<std::uint32_t> weaponId =
            ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, argumentOffset + 1);
        const std::optional<std::uint32_t> equipmentId =
            ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, argumentOffset + 2);
        const std::optional<std::uint32_t> variantId =
            ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, argumentOffset + 3);
        const std::optional<std::uint32_t> colorId =
            ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, argumentOffset + 4);
        if (!weaponId.has_value() || !equipmentId.has_value() || !variantId.has_value() || !colorId.has_value())
        {
            return std::nullopt;
        }

        value = PackItemGraphic(*weaponId, *equipmentId, *variantId, *colorId);
    }
    else if (argumentCount == 2)
    {
        const lua::LuaCallbackArgumentType secondType =
            call.arguments[argumentOffset + 1].type;
        if (secondType == lua::LuaCallbackArgumentType::Nil)
        {
            value = 0;
        }
        else if (secondType == lua::LuaCallbackArgumentType::Number)
        {
            const std::optional<std::uint32_t> graphic =
                ReadUnsignedNumberArgument<std::uint32_t>(
                    call.arguments,
                    argumentOffset + 1);
            if (!graphic.has_value())
            {
                return std::nullopt;
            }
            value = *graphic;
        }
        else
        {
            // Item tables lack the model ids needed for a slot write.
            return std::nullopt;
        }
    }
    else
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind            = MapLuaRuntimeActionKind::PlayerGraphicChange;
    action.actorId         = actorId;
    action.appearanceSlot  = *slot;
    action.appearanceValue = value;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSendAppearanceAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId,
    bool                                     allowActorPrefix)
{
    std::uint32_t actorId = characterId;
    if (allowActorPrefix && call.arguments.size() == 1)
    {
        const std::optional<std::uint32_t> routedActorId =
            ReadActorIdOrNumberArgument(call.arguments, 0);
        if (!routedActorId.has_value())
        {
            return std::nullopt;
        }
        actorId = *routedActorId;
    }
    if (actorId == 0)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::PlayerSendAppearance;
    action.actorId = actorId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerClearVarsWithPrefixAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId)
{
    std::optional<std::string> prefix = ReadStringArgument(call.arguments, 0);
    if (!prefix.has_value() || characterId == 0)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::PlayerClearVarsWithPrefix;
    action.actorId = characterId;
    action.varName = std::move(*prefix);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetLocalVarAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::uint32_t                targetCharacterId = 0;
    const std::size_t            offset            = ReadTargetCharacter(call.arguments, targetCharacterId);
    std::optional<std::string>   name              = ReadStringArgument(call.arguments, offset);
    std::optional<std::uint32_t> value             = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, offset + 1);
    if (!name.has_value() || !value.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind              = MapLuaRuntimeActionKind::PlayerSetLocalVar;
    action.targetCharacterId = targetCharacterId;
    action.varName           = std::move(*name);
    action.localVarValue     = *value;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerChangeStateAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorState =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    if (!actorState.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind       = MapLuaRuntimeActionKind::PlayerChangeState;
    action.actorState = *actorState;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetBattleModeAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    // Accepts either the bare command id or the full 0xA0F0xxxx static
    // actor id; only Active Mode (21001) and Passive Mode (21002) apply.
    std::optional<std::uint32_t> rawCommandId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    if (!rawCommandId.has_value())
    {
        return std::nullopt;
    }

    const std::uint16_t commandId = static_cast<std::uint16_t>(*rawCommandId & 0xFFFFU);
    if (commandId != static_cast<std::uint32_t>(bahamut::Command::ActiveMode) && commandId != static_cast<std::uint32_t>(bahamut::Command::PassiveMode))
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::PlayerSetBattleMode;
    action.modeCommandId = commandId;
    return action;
}

[[nodiscard]] MapLuaRuntimeAction MakePlayerDisengageAction()
{
    MapLuaRuntimeAction action;
    action.kind = MapLuaRuntimeActionKind::PlayerDisengage;
    return action;
}

[[nodiscard]] MapLuaRuntimeAction MakePlayerEngageAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    // A zero target draws the weapon without selecting a combat target.
    // Omitted main state defaults to active.
    std::optional<std::uint32_t> mainState =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);

    MapLuaRuntimeAction action;
    action.kind       = MapLuaRuntimeActionKind::PlayerChangeState;
    action.actorState = mainState.value_or(2U);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerDoEmoteAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> animationId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    std::optional<std::uint32_t> descriptionId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 2);
    if (!animationId.has_value() || !descriptionId.has_value())
    {
        return std::nullopt;
    }

    std::uint32_t targetActorId = 0;
    if (!call.arguments.empty() && call.arguments[0].type != lua::LuaCallbackArgumentType::Nil)
    {
        std::optional<std::uint32_t> target =
            ReadActorIdOrNumberArgument(call.arguments, 0);
        if (!target.has_value())
        {
            return std::nullopt;
        }

        targetActorId = *target;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::PlayerDoEmote;
    action.targetActorId = targetActorId;
    action.animationId   = *animationId;
    action.descriptionId = *descriptionId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerChangeMusicAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const bool                   hasTrackMode   = call.arguments.size() >= 2;
    std::optional<std::uint16_t> musicTrackMode = hasTrackMode
                                                      ? ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 0)
                                                      : std::optional<std::uint16_t>{ protocol::map::kSetMusicEffectImmediate };
    std::optional<std::uint16_t> musicId        = ReadUnsignedNumberArgument<std::uint16_t>(
        call.arguments, hasTrackMode ? 1 : 0);
    if (!musicTrackMode.has_value() || *musicTrackMode > 255U || !musicId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind           = MapLuaRuntimeActionKind::PlayerChangeMusic;
    action.musicId        = *musicId;
    action.musicTrackMode = *musicTrackMode;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerBlockInformationRequestsAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> seconds =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    if (!seconds.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                    = MapLuaRuntimeActionKind::PlayerBlockInformationRequests;
    action.informationBlockSeconds = *seconds;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerPlayAnimationAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> animationId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    if (!animationId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind        = MapLuaRuntimeActionKind::PlayerPlayAnimation;
    action.animationId = *animationId;
    return action;
}

[[nodiscard]] MapLuaRuntimeAction MakePlayerLogoutAction()
{
    MapLuaRuntimeAction action;
    action.kind = MapLuaRuntimeActionKind::PlayerLogout;
    return action;
}

[[nodiscard]] MapLuaRuntimeAction MakePlayerQuitGameAction()
{
    MapLuaRuntimeAction action;
    action.kind = MapLuaRuntimeActionKind::PlayerQuitGame;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetMountStateAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint8_t> mountState =
        ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 0);
    if (!mountState.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind       = MapLuaRuntimeActionKind::PlayerSetMountState;
    action.mountState = *mountState;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetLoginDreamAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint8_t> code = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 0);
    if (!code.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind           = MapLuaRuntimeActionKind::PlayerSetLoginDream;
    action.loginDreamCode = *code;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerChangeSpeedAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<double> stopSpeed   = ReadNumberArgument(call.arguments, 0);
    std::optional<double> walkSpeed   = ReadNumberArgument(call.arguments, 1);
    std::optional<double> runSpeed    = ReadNumberArgument(call.arguments, 2);
    std::optional<double> activeSpeed = ReadNumberArgument(call.arguments, 3);
    if (!stopSpeed.has_value() || !walkSpeed.has_value() || !runSpeed.has_value() || !activeSpeed.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind        = MapLuaRuntimeActionKind::PlayerChangeSpeed;
    action.stopSpeed   = static_cast<float>(*stopSpeed);
    action.walkSpeed   = static_cast<float>(*walkSpeed);
    action.runSpeed    = static_cast<float>(*runSpeed);
    action.activeSpeed = static_cast<float>(*activeSpeed);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetSNpcAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    // The client returns one of its own 116 presets, so anything else is a
    // script defect rather than a companion.
    std::optional<std::uint32_t> actorClassId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    if (call.arguments.size() != 1 || !actorClassId.has_value() ||
        *actorClassId < kSnpcCompanionClassFirst || *actorClassId > kSnpcCompanionClassLast)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                  = MapLuaRuntimeActionKind::PlayerSetSNpc;
    action.companionActorClassId = *actorClassId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetSNpcNicknameAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::string> nickname = ReadStringArgument(call.arguments, 0);
    if (call.arguments.size() != 1 || !nickname.has_value() || nickname->empty() ||
        nickname->size() > kSnpcCompanionNicknameLimit)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind              = MapLuaRuntimeActionKind::PlayerSetSNpcNickname;
    action.companionNickname = std::move(*nickname);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSpawnTrustAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    // The resolver records (account, name, classId, jobId, level, gearItemId...).
    std::optional<std::string>   account = ReadStringArgument(call.arguments, 0);
    std::optional<std::string>   name    = ReadStringArgument(call.arguments, 1);
    std::optional<std::uint32_t> classId = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 2);
    std::optional<std::uint32_t> jobId   = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 3);
    std::optional<std::uint32_t> level   = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 4);
    if (call.arguments.size() < kTrustSpawnFixed || call.arguments.size() > kTrustSpawnFixed + kTrustMaxGearItems ||
        !account.has_value() || account->empty() || !name.has_value() || name->empty() || !classId.has_value() ||
        !jobId.has_value() || !level.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                 = MapLuaRuntimeActionKind::PlayerSpawnTrust;
    action.trustTemplateAccount = std::move(*account);
    action.trustTemplateName    = std::move(*name);
    action.trustClassId         = static_cast<std::uint8_t>(*classId);
    action.trustJobId           = static_cast<std::uint8_t>(*jobId);
    action.trustLevel           = static_cast<std::uint8_t>(*level);
    for (std::size_t index = kTrustSpawnFixed; index < call.arguments.size(); ++index)
    {
        const std::optional<std::uint32_t> itemId = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, index);
        if (!itemId.has_value())
        {
            return std::nullopt;
        }
        action.trustGearItemIds.push_back(*itemId);
    }
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerDespawnTrustAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> trustActorId = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    if (call.arguments.size() != 1U || !trustActorId.has_value() || *trustActorId == 0U)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind         = MapLuaRuntimeActionKind::PlayerDespawnTrust;
    action.trustActorId = *trustActorId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetTrustLoadoutAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    // The resolver records (trustActorId, classId, jobId, level, gearItemId...).
    std::optional<std::uint32_t> trustActorId = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    std::optional<std::uint32_t> classId      = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    std::optional<std::uint32_t> jobId        = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 2);
    std::optional<std::uint32_t> level        = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 3);
    if (call.arguments.size() < kTrustLoadFixed || call.arguments.size() > kTrustLoadFixed + kTrustMaxGearItems ||
        !trustActorId.has_value() || *trustActorId == 0U || !classId.has_value() || !jobId.has_value() || !level.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind         = MapLuaRuntimeActionKind::PlayerSetTrustLoadout;
    action.trustActorId = *trustActorId;
    action.trustClassId = static_cast<std::uint8_t>(*classId);
    action.trustJobId   = static_cast<std::uint8_t>(*jobId);
    action.trustLevel   = static_cast<std::uint8_t>(*level);
    for (std::size_t index = kTrustLoadFixed; index < call.arguments.size(); ++index)
    {
        const std::optional<std::uint32_t> itemId = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, index);
        if (!itemId.has_value())
        {
            return std::nullopt;
        }
        action.trustGearItemIds.push_back(*itemId);
    }
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerOrderTrustAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    // The resolver records (trustActorId, orderKind, targetActorId, radius).
    const std::optional<std::uint32_t> trustActorId = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    const std::optional<std::uint32_t> kind         = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    const std::optional<std::uint32_t> target       = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 2);
    const std::optional<double>        radius       = call.arguments.size() == 4U ? ReadNumberArgument(call.arguments, 3) : std::nullopt;
    if (call.arguments.size() != 4U || !trustActorId.has_value() || *trustActorId == 0U || !kind.has_value() ||
        *kind > static_cast<std::uint32_t>(TrustOrderKind::Guard) || !target.has_value() || !radius.has_value() ||
        !(*radius >= 0.0) || *radius > kTrustOrderMaxRadius)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                    = MapLuaRuntimeActionKind::PlayerOrderTrust;
    action.trustActorId            = *trustActorId;
    action.trustOrderKind          = static_cast<TrustOrderKind>(*kind);
    action.trustOrderTargetActorId = *target;
    action.trustOrderRadius        = static_cast<float>(*radius);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerLearnCommandAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> commandId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    if (call.arguments.size() != 1 || !commandId.has_value() || *commandId == 0)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind             = MapLuaRuntimeActionKind::PlayerLearnCommand;
    action.learnedCommandId = *commandId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerStartChocoboRentalAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint8_t> rentalMinutes =
        ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 0);
    if (!rentalMinutes.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::PlayerStartChocoboRental;
    action.rentalMinutes = *rentalMinutes;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerSetChocoboAppearanceAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint8_t> appearanceId =
        ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 0);
    if (!appearanceId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind              = MapLuaRuntimeActionKind::PlayerSetChocoboAppearance;
    action.chocoboAppearance = *appearanceId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerExamineAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            requesterActorId)
{
    const std::optional<std::uint32_t> targetActorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!targetActorId.has_value() || *targetActorId == 0 || requesterActorId == 0 ||
        *targetActorId == requesterActorId || call.arguments.size() != 1)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::PlayerExamine;
    action.actorId       = requesterActorId;
    action.targetActorId = *targetActorId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeTradeAcceptAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<bool> accepted = ReadBooleanArgument(call.arguments, 0);
    if (!accepted.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::TradeAccept;
    action.tradeAccepted = *accepted;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeTradeAddItemAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint16_t> tradeSlot =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 0);
    std::optional<lua::LuaCallbackArgument> itemRef =
        ReadItemRefArgument(call.arguments, 1);
    std::optional<std::uint32_t> quantity =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 2);
    if (!tradeSlot.has_value() || !itemRef.has_value() || !quantity.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                = MapLuaRuntimeActionKind::TradeAddItem;
    action.actorId             = itemRef->actorId;
    action.tradeSlot           = *tradeSlot;
    action.sourceItemPackageId = itemRef->itemRefPackageId;
    action.sourceItemSlot      = itemRef->itemRefSlot;
    action.quantity            = *quantity;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeTradeRemoveItemAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint16_t> tradeSlot =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 0);
    if (!tradeSlot.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind      = MapLuaRuntimeActionKind::TradeRemoveItem;
    action.tradeSlot = *tradeSlot;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeTradeClearItemsAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    if (!call.arguments.empty())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind = MapLuaRuntimeActionKind::TradeClearItems;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeTradeCloseAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    if (!call.arguments.empty())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind = MapLuaRuntimeActionKind::TradeCloseTransaction;
    return action;
}

// Persist before mutating the in-memory attunement set.
void ApplyUnlockAetheryteNode(
    const lua::LuaCallbackTableRecordedCall& call,
    CharacterCore*                           character)
{
    if (character == nullptr)
    {
        return;
    }

    std::optional<std::uint32_t> aetheryteId = ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!aetheryteId.has_value())
    {
        return;
    }

    if (std::find(
            character->unlockedAetherytes.begin(),
            character->unlockedAetherytes.end(),
            *aetheryteId) != character->unlockedAetherytes.end())
    {
        return;
    }

    const CharacterSaveResult saveResult = SaveAetheryteUnlock(character->id, *aetheryteId);
    if (!saveResult.Succeeded())
    {
        ShowWarningFmt(
            "aetheryte unlock persist failed for character {} aetheryte {}",
            character->id,
            *aetheryteId);
        return;
    }

    character->unlockedAetherytes.push_back(*aetheryteId);
}

// Persist before mutating the in-memory homepoint. A home point implies
// attunement, so Return can always reach it.
void ApplySetHomePoint(
    const lua::LuaCallbackTableRecordedCall& call,
    CharacterCore*                           character)
{
    if (character == nullptr)
    {
        return;
    }

    std::optional<std::uint32_t> aetheryteId = ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!aetheryteId.has_value())
    {
        return;
    }

    const CharacterSaveResult saveResult = SaveHomePoint(character->id, *aetheryteId);
    if (!saveResult.Succeeded())
    {
        ShowWarningFmt(
            "home point persist failed for character {} aetheryte {}",
            character->id,
            *aetheryteId);
        return;
    }

    // Zero rows means the row is absent or already holds this home point,
    // so there is nothing to attune either.
    if (saveResult.rowsAffected == 0)
    {
        return;
    }

    character->homepoint = *aetheryteId;
    ApplyUnlockAetheryteNode(call, character);
}

// Persist before mutating the in-memory secondary homepoint.
void ApplySetHomePointInn(
    const lua::LuaCallbackTableRecordedCall& call,
    CharacterCore*                           character)
{
    if (character == nullptr)
    {
        return;
    }

    std::optional<std::uint32_t> innId = ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!innId.has_value() || *innId > std::numeric_limits<std::uint8_t>::max())
    {
        return;
    }

    const std::uint8_t        inn        = static_cast<std::uint8_t>(*innId);
    const CharacterSaveResult saveResult = SaveHomePointInn(character->id, inn);
    if (!saveResult.Succeeded())
    {
        ShowWarningFmt(
            "inn home point persist failed for character {} inn {}",
            character->id,
            inn);
        return;
    }

    character->homepointInn = inn;
}

void ApplyPlayerPositionFields(
    MapLuaRuntimeStatus&                                 status,
    const std::vector<lua::LuaCallbackTableNumberField>& numberFields)
{
    std::optional<double> x        = FindNumberField(numberFields, "positionX");
    std::optional<double> y        = FindNumberField(numberFields, "positionY");
    std::optional<double> z        = FindNumberField(numberFields, "positionZ");
    std::optional<double> rotation = FindNumberField(numberFields, "rotation");

    if (!x.has_value() || !y.has_value() || !z.has_value() || !rotation.has_value())
    {
        return;
    }

    status.playerPosition = CharacterPosition{ *x, *y, *z, *rotation };
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeEquipmentSetAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::vector<std::uint16_t>> equipmentSlots =
        ReadUnsignedNumberTableArgument<std::uint16_t>(call.arguments, 0);
    std::optional<std::vector<std::uint16_t>> sourceSlots =
        ReadUnsignedNumberTableArgument<std::uint16_t>(call.arguments, 1);
    std::optional<std::uint16_t> sourcePackageId =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 2);
    if (!equipmentSlots.has_value() || !sourceSlots.has_value() || !sourcePackageId.has_value() || equipmentSlots->size() != sourceSlots->size())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                 = MapLuaRuntimeActionKind::EquipmentSet;
    action.sourceItemPackageId  = *sourcePackageId;
    action.equipmentSlots       = std::move(*equipmentSlots);
    action.equipmentSourceSlots = std::move(*sourceSlots);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerEquipAbilityAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    if (call.arguments.size() != 2)
    {
        return std::nullopt;
    }

    const std::optional<std::uint16_t> widgetSlot =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 0);
    const std::optional<std::uint32_t> commandId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    if (!widgetSlot.has_value() || !commandId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind              = MapLuaRuntimeActionKind::PlayerEquipAbility;
    action.abilityCommandId  = *commandId;
    action.abilityWidgetSlot = *widgetSlot;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerChangeEquipmentAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint16_t> equipSlot =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 0);
    if (!equipSlot.has_value() || *equipSlot >= kCharacterEquipmentCapacity ||
        call.arguments.size() < 3)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::PlayerChangeEquipment;
    action.inventorySlot = *equipSlot;
    if (call.arguments[1].type == lua::LuaCallbackArgumentType::Nil &&
        call.arguments[2].type == lua::LuaCallbackArgumentType::Nil)
    {
        return action;
    }

    const std::optional<std::uint16_t> packageId =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 1);
    const std::optional<std::uint16_t> sourceSlot =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 2);
    if (!packageId.has_value() || !sourceSlot.has_value())
    {
        return std::nullopt;
    }
    action.hasSourceItem       = true;
    action.sourceItemPackageId = *packageId;
    action.sourceItemSlot      = *sourceSlot;
    return action;
}

namespace
{

inline constexpr std::string_view kGetItemPackageFunction         = "getItemPackage";
inline constexpr std::string_view kStatusEffectsField             = "statusEffects";
inline constexpr std::string_view kHasStatusEffectFunction        = "hasStatusEffect";
inline constexpr std::string_view kHasStatusEffectsByFlagFunction = "hasStatusEffectByFlag";
inline constexpr std::string_view kGetStatusEffectByIdFunction    = "getStatusEffect";
inline constexpr std::string_view kGetRandomEffectByFlagFunction  = "getRandomEffectByFlag";
inline constexpr std::string_view kGetEffectsFunction             = "getEffects";
inline constexpr std::string_view kPlayerClassName                = "Player";
inline constexpr std::string_view kGetCursorTargetFunction        = "getCursorTarget";
inline constexpr std::string_view kGetActorInInstanceFunction     = "getActorInInstance";
inline constexpr std::string_view kPlayerGetVarFunction           = "getCharVar";
inline constexpr std::string_view kPlayerGetLocalVarFunction      = "getLocalVar";
inline constexpr std::string_view kGetStateFunction               = "getState";
inline constexpr std::string_view kGetMountStateFunction          = "getMountState";
inline constexpr std::string_view kGetTradeOfferingsFunction      = "getTradeOfferings";
inline constexpr std::string_view kIsTradingFunction              = "isTrading";
inline constexpr std::string_view kIsPartyLeaderFunction          = "isPartyLeader";
inline constexpr std::string_view kIsTradeAcceptedFunction        = "isTradeAccepted";
inline constexpr std::string_view kGetTradePartnerFunction        = "getTradePartner";
inline constexpr std::string_view kCurrentAreaField               = "currentArea";
inline constexpr std::string_view kTargetField                    = "target";

// Disciple predicates use weapon-derived mainSkill, not the active job.
struct DisciplineFlags
{
    bool war   = false;
    bool magic = false;
    bool hand  = false;
    bool land  = false;
};

[[nodiscard]] DisciplineFlags classifyDiscipline(ClassId classId)
{
    DisciplineFlags flags;
    flags.war   = classId == ClassId::Pug || classId == ClassId::Gla || classId == ClassId::Mrd || classId == ClassId::Arc || classId == ClassId::Lnc;
    flags.magic = classId == ClassId::Thm || classId == ClassId::Cnj;
    flags.hand  = classId >= ClassId::Crp && classId <= ClassId::Cul;
    flags.land  = classId >= ClassId::Min && classId <= ClassId::Fsh;
    return flags;
}

// Methods the handle resolver supplies; the descriptor declares them so its
// immutable player table exposes them to Lua before the resolver sees the call.
constexpr std::string_view kResolverDeclaredMethods[] = {
    "applyInventoryOperations",
    "beginSynthesis",
    "completeSynthesis",
    "beginLocalGuildleveSynthesis",
    "completeLocalGuildleveSynthesis",
    "getLocalGuildleveCraftResults",
    "publishSynthesisExperience",
    "cancelSynthesis",
    "getCraftingFacilityId",
    "purchaseCraftingFacility",
    "getCraftsmanship",
    "getMagicCraftsmanship",
    "getCraftControl",
    "getCraftingQualityAttribute",
    "getHqGearCraftChanceBonus",
    "getDoubleDownCraftChanceBonus",
    "getCraftingSynthesisExperience",
    "getCraftingQualityExperienceBonusPercent",
    "getCraftingSynthesisAbilityTable",
    "getRecentRecipes",
    "getAwardedRecipes",
    "addRecentRecipe",
    "addAwardedRecipe",
    "setCraftingOrb",
    "playCraftingStepResult",
    "playCraftingCompletion",
    "getCraftingRecipeRank",
    "isDyeRecipe",
    "getDyeIngredients",
    "getCraftingResultItemId",
    "setPendingLandGatheringSource",
    "setPendingFishingSource",
    "isFishingEnabled",
    "beginLandGatheringSession",
    "advanceLandGatheringSession",
    "cancelLandGatheringSession",
    "completeLandGatheringNode",
    "cancelActiveLandGatheringSession",
    "beginFishingSession",
    "advanceFishingSession",
    "cancelFishingSession",
    "completeFishingGatheringNode",
    "cancelActiveFishingSession",
    "findNearestGatheringPoint",
    "showGatheringPointHint",
    "showFishingAreaHint",
    "sendGatheredItemLines",
};

} // namespace

lua::LuaCallbackArgument BuildMapLuaPlayerDescriptor(
    const MapSession&                          session,
    std::uint32_t                              zoneId,
    std::uint16_t                              zoneDayMusic,
    const std::vector<MapLuaStaticActorEntry>& staticActors,
    const MapLuaCurrentTargetEntry*            currentTarget)
{
    double                                  playTime              = 0.0;
    double                                  initialTown           = 0.0;
    double                                  companionSkin         = 0.0;
    double                                  companionPersonality  = 0.0;
    double                                  companionCoordinate   = 0.0;
    double                                  companionActorClassId = 0.0;
    std::string                             companionNickname;
    double                                  effectiveZoneId        = static_cast<double>(zoneId);
    double                                  actorId                = 0.0;
    double                                  mainSkill              = 0.0;
    double                                  mainSkillLevel         = 0.0;
    double                                  guardian               = 0.0;
    double                                  tribe                  = 0.0;
    double                                  gcCurrent              = 0.0;
    double                                  gcRankLimsa            = 0.0;
    double                                  gcRankGridania         = 0.0;
    double                                  gcRankUldah            = 0.0;
    double                                  actorState             = 0.0;
    double                                  mountState             = 0.0;
    double                                  rentalExpireTime       = 0.0;
    bool                                    hasChocobo             = false;
    double                                  chocoboAppearance      = 0.0;
    double                                  hp                     = 0.0;
    double                                  hpMax                  = 0.0;
    double                                  positionX              = 0.000;
    double                                  positionY              = 0.000;
    double                                  positionZ              = 0.000;
    double                                  positionRotation       = 0.000;
    double                                  homepoint              = 0.0;
    double                                  homepointInn           = 0.0;
    double                                  anima                  = 0.0;
    double                                  bonusPointBudget       = 0.0;
    double                                  bonusPointCap          = 0.0;
    double                                  bonusPointStrength     = 0.0;
    double                                  bonusPointVitality     = 0.0;
    double                                  bonusPointDexterity    = 0.0;
    double                                  bonusPointIntelligence = 0.0;
    double                                  bonusPointMind         = 0.0;
    double                                  bonusPointPiety        = 0.0;
    std::vector<lua::LuaCallbackTableField> aetheryteTravelCostFields;
    std::vector<lua::LuaCallbackTableField> aetheryteGateCostFields;
    DisciplineFlags                         discipline;
    std::optional<std::string>              privateAreaName;
    double                                  privateAreaType = 0.0;

    if (session.character.has_value())
    {
        const CharacterCore& character = *session.character;
        playTime                       = static_cast<double>(character.playTime);
        initialTown                    = static_cast<double>(character.initialTown);
        companionSkin                  = static_cast<double>(character.companion.skin);
        companionPersonality           = static_cast<double>(character.companion.personality);
        companionCoordinate            = static_cast<double>(character.companion.coordinate);
        companionActorClassId          = static_cast<double>(kSnpcCompanionClassBase + character.companion.skin);
        companionNickname              = character.companion.nickname;
        effectiveZoneId                = static_cast<double>(character.EffectiveZoneId());
        actorId                        = static_cast<double>(character.id);
        mainSkill                      = static_cast<double>(character.parameters.mainSkill);
        mainSkillLevel                 = static_cast<double>(character.parameters.mainSkillLevel);
        discipline                     = classifyDiscipline(character.parameters.mainSkill);
        guardian                       = static_cast<double>(character.guardian);
        tribe                          = static_cast<double>(character.tribe);
        gcCurrent                      = static_cast<double>(character.gcCurrent);
        gcRankLimsa                    = static_cast<double>(character.gcRankLimsa);
        gcRankGridania                 = static_cast<double>(character.gcRankGridania);
        gcRankUldah                    = static_cast<double>(character.gcRankUldah);
        actorState                     = static_cast<double>(character.actorState);
        mountState                     = static_cast<double>(character.chocobo.mountState);
        rentalExpireTime               = static_cast<double>(character.chocobo.rentalExpireTime);
        hasChocobo                     = character.chocobo.hasChocobo;
        chocoboAppearance              = static_cast<double>(character.chocobo.chocoboAppearance.value_or(0));
        hp                             = static_cast<double>(character.parameters.hp);
        hpMax                          = static_cast<double>(character.parameters.hpMax);
        positionX                      = character.position.x;
        positionY                      = character.position.y;
        positionZ                      = character.position.z;
        positionRotation               = character.position.rotation;
        homepoint                      = static_cast<double>(character.homepoint);
        homepointInn                   = static_cast<double>(character.homepointInn);
        // Show the balance the teleport will spend, including completed intervals.
        anima                  = static_cast<double>(RecoverCharacterAnima(
                                                         character.anima,
                                                         character.animaRecoveryTime,
                                                         static_cast<std::uint32_t>(std::time(nullptr)))
                                                         .anima);
        bonusPointBudget       = static_cast<double>(session.bonusPointBudget);
        bonusPointCap          = static_cast<double>(session.bonusPointCap);
        bonusPointStrength     = static_cast<double>(character.attributeAllocation.strength);
        bonusPointVitality     = static_cast<double>(character.attributeAllocation.vitality);
        bonusPointDexterity    = static_cast<double>(character.attributeAllocation.dexterity);
        bonusPointIntelligence = static_cast<double>(character.attributeAllocation.intelligence);
        bonusPointMind         = static_cast<double>(character.attributeAllocation.mind);
        bonusPointPiety        = static_cast<double>(character.attributeAllocation.piety);

        const bool showAnimaCost    = ActiveMapSettings().teleportAnimaRequired;
        const auto appendTravelCost = [&](const std::uint32_t aetheryteId)
        {
            aetheryteTravelCostFields.push_back(
                lua::LuaCallbackTableField::NumberIndex(
                    static_cast<std::int32_t>(aetheryteId),
                    showAnimaCost ? GetAetheryteTravelCost(character, aetheryteId) : 0.0));
        };
        for (const auto& range : kAetheryteRegionRanges)
        {
            for (std::uint32_t id = range.first; id <= range.last; ++id)
            {
                appendTravelCost(id);
            }
        }
        for (const auto [parentId, childId] : AetheryteGatePairs())
        {
            const double gateCost =
                showAnimaCost ? GetAetheryteTravelCost(character, childId, parentId) : 0.0;
            aetheryteGateCostFields.push_back(
                lua::LuaCallbackTableField::NumberIndex(
                    static_cast<std::int32_t>(childId),
                    gateCost));
        }
        privateAreaName = character.currentPrivateArea;
        privateAreaType = static_cast<double>(character.currentPrivateAreaType);
    }

    lua::LuaCallbackTableFunction getPrivateAreaFunction =
        lua::LuaCallbackTableFunction::Nil("getPrivateArea");
    if (privateAreaName.has_value())
    {
        getPrivateAreaFunction = lua::LuaCallbackTableFunction::Table(
            "getPrivateArea",
            { lua::LuaCallbackTableField::String("name", *privateAreaName),
              lua::LuaCallbackTableField::Number("type", privateAreaType) },
            {});
    }

    std::vector<lua::LuaCallbackQuestLookupEntry> questEntries =
        MakeQuestLookupEntries(session, staticActors);
    std::vector<lua::LuaCallbackQuestLookupEntry> hasQuestEntries = questEntries;
    std::vector<lua::LuaCallbackQuestLookupEntry> addQuestEntries =
        MakeQuestTemplateLookupEntries(staticActors);
    // The world service owns leadership; this mirrors the last PartySync so the
    // handler can suppress a request the world would refuse anyway.
    const bool isPartyLeader =
        session.currentParty.has_value() &&
        session.currentParty->ownerActorId == session.sessionId;
    const bool                    isTrading       = session.activeTradeTransaction.has_value();
    const bool                    isTradeAccepted = isTrading && session.activeTradeTransaction->isAccepted;
    lua::LuaCallbackTableFunction getTradePartnerFunction =
        lua::LuaCallbackTableFunction::Nil(std::string(kGetTradePartnerFunction));
    if (isTrading)
    {
        getTradePartnerFunction = lua::LuaCallbackTableFunction::Table(
            std::string(kGetTradePartnerFunction),
            { lua::LuaCallbackTableField::Number(
                "actorId",
                static_cast<double>(
                    session.activeTradeTransaction->otherTraderActorId)) },
            { lua::LuaCallbackTableFunction::Boolean(
                  std::string(kIsTradingFunction),
                  session.activeTradeTransaction->otherTraderIsTrading),
              lua::LuaCallbackTableFunction::Boolean(
                  std::string(kIsTradeAcceptedFunction),
                  session.activeTradeTransaction->otherTraderAccepted) });
    }

    // Completed quest ids are kept in sync with saved writes.
    std::vector<std::int32_t> completedQuestIds;
    if (session.character.has_value())
    {
        const CharacterCore& character = *session.character;
        completedQuestIds.reserve(character.completedQuests.size());
        for (std::uint32_t completedQuestId : character.completedQuests)
        {
            if (completedQuestId <= static_cast<std::uint32_t>(
                                        std::numeric_limits<std::int32_t>::max()))
            {
                completedQuestIds.push_back(static_cast<std::int32_t>(completedQuestId));
            }
        }
    }

    // Preserve a seed for the write-through accessor before moving the source.
    std::vector<std::int32_t> completedQuestAccessorSeed = completedQuestIds;

    // Seed attunement accessors from persisted character state.
    std::vector<std::int32_t> unlockedAetheryteIds;
    if (session.character.has_value())
    {
        const CharacterCore& character = *session.character;
        unlockedAetheryteIds.reserve(character.unlockedAetherytes.size());
        for (std::uint32_t unlockedAetheryteId : character.unlockedAetherytes)
        {
            if (unlockedAetheryteId <= static_cast<std::uint32_t>(
                                           std::numeric_limits<std::int32_t>::max()))
            {
                unlockedAetheryteIds.push_back(static_cast<std::int32_t>(unlockedAetheryteId));
            }
        }
    }

    // Only rewarded commands are persisted; a class-level unlock answers false.
    std::vector<std::int32_t> acquiredCommandIds;
    if (session.character.has_value())
    {
        const CharacterCore& character = *session.character;
        acquiredCommandIds.reserve(character.acquiredCommands.size());
        for (std::uint32_t acquiredCommandId : character.acquiredCommands)
        {
            if (acquiredCommandId <= static_cast<std::uint32_t>(
                                         std::numeric_limits<std::int32_t>::max()))
            {
                acquiredCommandIds.push_back(static_cast<std::int32_t>(acquiredCommandId));
            }
        }
    }

    std::vector<std::int32_t>                            statusEffectIds;
    std::vector<lua::LuaCallbackStatusEffectLookupEntry> statusEffectEntries;
    if (session.character.has_value())
    {
        const CharacterCore& character = *session.character;
        statusEffectIds.reserve(character.statusEffects.size());
        statusEffectEntries.reserve(character.statusEffects.size());
        for (const CharacterStatusEffect& statusEffect : character.statusEffects)
        {
            if (statusEffect.statusId <= static_cast<std::uint32_t>(
                                             std::numeric_limits<std::int32_t>::max()))
            {
                statusEffectIds.push_back(static_cast<std::int32_t>(statusEffect.statusId));
            }

            lua::LuaCallbackStatusEffectLookupEntry entry;
            entry.statusEffectId = statusEffect.statusId;
            entry.statusId       = statusEffect.ClientStatusId().value_or(0);
            entry.duration       = statusEffect.duration;
            entry.magnitude      = statusEffect.magnitude;
            entry.tick           = statusEffect.tick;
            entry.tier           = statusEffect.tier;
            entry.extra          = statusEffect.extra;
            statusEffectEntries.push_back(entry);
        }
    }

    // Client linkshell indexes are zero-based.
    // A sole pending quest is the fallback for an unusable parameter tail.
    std::vector<std::int32_t> npcLsQuestByIndex;
    std::uint32_t             solePendingNpcLsQuestId = 0;
    std::uint32_t             pendingNpcLsCount       = 0;
    if (session.character.has_value())
    {
        for (const CharacterScenarioQuest& quest : session.character->scenarioQuests)
        {
            if (quest.npcLsFrom == 0)
            {
                continue;
            }

            ++pendingNpcLsCount;
            solePendingNpcLsQuestId = quest.questId;
            const std::size_t linkshellIndex =
                static_cast<std::size_t>(quest.npcLsFrom - 1);
            if (linkshellIndex >= npcLsQuestByIndex.size())
            {
                npcLsQuestByIndex.resize(linkshellIndex + 1, 0);
            }
            npcLsQuestByIndex[linkshellIndex] = static_cast<std::int32_t>(quest.questId);
        }
    }
    if (pendingNpcLsCount != 1)
    {
        solePendingNpcLsQuestId = 0;
    }

    // Expired variables are omitted; zero expiry never lapses.
    // Double preserves the full local variable integer range.
    const std::time_t                           now = std::time(nullptr);
    std::vector<std::pair<std::string, double>> characterVarEntries;
    if (session.character.has_value())
    {
        characterVarEntries.reserve(session.character->vars.size());
        for (const CharacterVar& var : session.character->vars)
        {
            if (var.expiry != 0 && static_cast<std::time_t>(var.expiry) <= now)
            {
                continue;
            }

            characterVarEntries.emplace_back(var.name, static_cast<double>(var.value));
        }
    }

    std::vector<std::pair<std::string, double>> localVarEntries;
    localVarEntries.reserve(session.localVars.size());
    for (const auto& [name, value] : session.localVars)
    {
        localVarEntries.emplace_back(name, static_cast<double>(value));
    }

    // Preserve copies for write-through accessor seeds.
    std::vector<std::pair<std::string, double>> characterVarAccessorSeed =
        characterVarEntries;
    std::vector<std::pair<std::string, double>> localVarAccessorSeed =
        localVarEntries;

    double activeContentAreaId = 0.0;
    for (const MapContentAreaState& contentArea : session.contentAreas)
    {
        if (contentArea.ownerSessionId == session.sessionId && !contentArea.isFinished)
        {
            activeContentAreaId = static_cast<double>(contentArea.contentAreaId);
            break;
        }
    }

    const MapDirectorState* guildleveDirector = nullptr;
    for (const MapDirectorState& director : session.directors)
    {
        if (director.isOwned && director.guildleve.has_value())
        {
            guildleveDirector = &director;
            break;
        }
    }

    std::vector<lua::LuaCallbackTableField> fields = {
        lua::LuaCallbackTableField::Number("actorId", actorId),
        lua::LuaCallbackTableField::String(
            "actorName",
            session.character.has_value() ? session.character->name : std::string()),
        lua::LuaCallbackTableField::String(
            "className",
            std::string(kPlayerClassName)),
        lua::LuaCallbackTableField::Table(
            std::string(kCurrentAreaField),
            MakeZoneObjectFunctions(
                static_cast<std::uint32_t>(effectiveZoneId),
                session.nextDirectorId,
                session.nextContentAreaId,
                activeContentAreaId)),
        lua::LuaCallbackTableField::Number("hp", hp),
        lua::LuaCallbackTableField::Number("hpMax", hpMax),
        lua::LuaCallbackTableField::Number(
            "mp",
            session.character.has_value() ? session.character->parameters.mp : 0),
        lua::LuaCallbackTableField::Number(
            "mpMax",
            session.character.has_value() ? session.character->parameters.mpMax : 0),
        lua::LuaCallbackTableField::Number(
            "tp",
            session.character.has_value() ? session.character->parameters.tp : 0),
        lua::LuaCallbackTableField::Table(
            "currentParty",
            { lua::LuaCallbackTableFunction::RecordGlobalCallWithLeadingNumber(
                std::string(kAddMemberFunction),
                actorId) }),
        lua::LuaCallbackTableField::Table(
            "aetheryteTravelCosts",
            std::move(aetheryteTravelCostFields)),
        lua::LuaCallbackTableField::Table(
            "aetheryteGateCosts",
            std::move(aetheryteGateCostFields)),
        lua::LuaCallbackTableField::Number("rentalExpireTime", rentalExpireTime),
        lua::LuaCallbackTableField::Boolean("hasChocobo", hasChocobo),
        lua::LuaCallbackTableField::Number("gcCurrent", gcCurrent),
        lua::LuaCallbackTableField::Number("skirmishTimer", session.character.has_value() ? session.character->timers.GetValue(CharacterTimerSlot::Skirmish) : 0U),
        lua::LuaCallbackTableField::Number("pendingCaravanCargo", session.pendingCaravanResult ? session.pendingCaravanResult->cargo : 0),
        lua::LuaCallbackTableField::Number("pendingCaravanCompany", session.pendingCaravanResult ? session.pendingCaravanResult->company : 0),
        lua::LuaCallbackTableField::Number("pendingCaravanOffset", session.pendingCaravanResult ? session.pendingCaravanResult->nameOffset : 0),
        lua::LuaCallbackTableField::Number("pendingCaravanKills", session.pendingCaravanResult ? session.pendingCaravanResult->killCount : 0),
        lua::LuaCallbackTableField::Number("pendingCaravanSeals", session.pendingCaravanResult ? session.pendingCaravanResult->seals : 0),
        lua::LuaCallbackTableField::Number("pendingCaravanGreens", session.pendingCaravanResult ? session.pendingCaravanResult->greens : 0),
        lua::LuaCallbackTableField::Number("pendingCaravanRunCargo", session.pendingCaravanResult ? session.pendingCaravanResult->runCargo : 0),
        lua::LuaCallbackTableField::Number("gcRankLimsa", gcRankLimsa),
        lua::LuaCallbackTableField::Number("gcRankGridania", gcRankGridania),
        lua::LuaCallbackTableField::Number("gcRankUldah", gcRankUldah),
        lua::LuaCallbackTableField::Table(
            "charaWork",
            { lua::LuaCallbackTableField::Table(
                "parameterSave",
                { lua::LuaCallbackTableField::Table(
                      "state_mainSkill",
                      { lua::LuaCallbackTableField::NumberIndex(0, mainSkill) }),
                  lua::LuaCallbackTableField::Number(
                      "state_mainSkillLevel",
                      mainSkillLevel) }) }),
        lua::LuaCallbackTableField::Table(
            "playerWork",
            { lua::LuaCallbackTableField::Number("initialTown", initialTown),
              lua::LuaCallbackTableField::Number("guardian", guardian),
              lua::LuaCallbackTableField::Number("tribe", tribe) }),
        lua::LuaCallbackTableField::Table(
            std::string(kStatusEffectsField),
            { lua::LuaCallbackTableFunction::BooleanForNumberArgumentSet(
                  std::string(kHasStatusEffectFunction),
                  std::move(statusEffectIds)),
              lua::LuaCallbackTableFunction::Boolean(
                  std::string(kHasStatusEffectsByFlagFunction),
                  false),
              lua::LuaCallbackTableFunction::StatusEffectLookupById(
                  std::string(kGetStatusEffectByIdFunction),
                  std::move(statusEffectEntries)),
              lua::LuaCallbackTableFunction::Nil(
                  std::string(kGetRandomEffectByFlagFunction)),
              lua::LuaCallbackTableFunction::RecordCall(
                  std::string(kAddStatusEffectFunction)),
              lua::LuaCallbackTableFunction::RecordCall(
                  std::string(kRemoveStatusEffectFunction)),
              lua::LuaCallbackTableFunction::RecordCall(
                  std::string(kReplaceEffectFunction)),
              lua::LuaCallbackTableFunction::Nil(
                  std::string(kGetEffectsFunction)) })
    };

    if (session.currentTarget != 0 && session.currentTarget != kInvalidActorId)
    {
        fields.push_back(lua::LuaCallbackTableField::Number(
            std::string(kTargetField),
            static_cast<double>(session.currentTarget)));
    }

    lua::LuaCallbackTableFunction getCursorTarget =
        lua::LuaCallbackTableFunction::Nil(std::string(kGetCursorTargetFunction));
    if (currentTarget != nullptr)
    {
        std::vector<lua::LuaCallbackTableField> targetFields = {
            lua::LuaCallbackTableField::Number(
                "actorId",
                static_cast<double>(currentTarget->actorId)),
            lua::LuaCallbackTableField::String(
                "actorName",
                currentTarget->actorName),
            lua::LuaCallbackTableField::String(
                "className",
                currentTarget->className),
            lua::LuaCallbackTableField::Number(
                "actorClassId",
                static_cast<double>(currentTarget->actorClassId)),
            lua::LuaCallbackTableField::Number(
                "positionX",
                currentTarget->position.x),
            lua::LuaCallbackTableField::Number(
                "positionY",
                currentTarget->position.y),
            lua::LuaCallbackTableField::Number(
                "positionZ",
                currentTarget->position.z),
            lua::LuaCallbackTableField::Number(
                "rotation",
                currentTarget->position.rotation),
            lua::LuaCallbackTableField::Number("hp", currentTarget->hp),
            lua::LuaCallbackTableField::Number("hpMax", currentTarget->hpMax),
            lua::LuaCallbackTableField::Number("mp", currentTarget->mp),
            lua::LuaCallbackTableField::Number("mpMax", currentTarget->mpMax),
            lua::LuaCallbackTableField::Number("tp", currentTarget->tp),
            lua::LuaCallbackTableField::Table(
                std::string(kStatusEffectsField),
                {},
                { lua::LuaCallbackTableFunction::RecordCallWithOwnerActorId(
                      std::string(kAddStatusEffectFunction),
                      static_cast<double>(currentTarget->actorId)),
                  lua::LuaCallbackTableFunction::RecordCallWithOwnerActorId(
                      std::string(kRemoveStatusEffectFunction),
                      static_cast<double>(currentTarget->actorId)) })
        };
        std::vector<lua::LuaCallbackTableFunction> targetFunctions = {
            lua::LuaCallbackTableFunction::Number(
                "getID",
                static_cast<double>(currentTarget->actorId)),
            lua::LuaCallbackTableFunction::String(
                "getName",
                currentTarget->actorName),
            lua::LuaCallbackTableFunction::Number(
                "getActorClassId",
                static_cast<double>(currentTarget->actorClassId)),
            lua::LuaCallbackTableFunction::Table(
                "getPos",
                { lua::LuaCallbackTableField::NumberIndex(0, currentTarget->position.x),
                  lua::LuaCallbackTableField::NumberIndex(1, currentTarget->position.y),
                  lua::LuaCallbackTableField::NumberIndex(2, currentTarget->position.z),
                  lua::LuaCallbackTableField::NumberIndex(3, currentTarget->position.rotation),
                  lua::LuaCallbackTableField::NumberIndex(4, currentTarget->zoneId) },
                {}),
            lua::LuaCallbackTableFunction::RecordCallWithOwnerActorId(
                std::string(kMoveToFunction),
                static_cast<double>(currentTarget->actorId))
        };
        if (currentTarget->className == "Player")
        {
            targetFunctions.push_back(lua::LuaCallbackTableFunction::Number(
                "getHP", currentTarget->hp));
            targetFunctions.push_back(lua::LuaCallbackTableFunction::Number(
                "getMaxHP", currentTarget->hpMax));
            targetFunctions.push_back(lua::LuaCallbackTableFunction::Boolean(
                "isAlive", currentTarget->isAlive));
            targetFunctions.push_back(lua::LuaCallbackTableFunction::Boolean(
                "isDead", !currentTarget->isAlive));
            targetFunctions.push_back(lua::LuaCallbackTableFunction::NumberForStringArgumentMap(
                std::string(kPlayerGetVarFunction), currentTarget->characterVars));
            targetFunctions.push_back(lua::LuaCallbackTableFunction::NumberForStringArgumentMap(
                std::string(kPlayerGetLocalVarFunction), currentTarget->localVars));
            for (std::string_view functionName : {
                     kSetHpFunction,
                     kSetMpFunction,
                     kSetTpFunction,
                     kAddStatusEffectFunction,
                     kRemoveStatusEffectFunction,
                     kSetModFunction,
                     kGraphicChangeFunction,
                     kSendAppearanceFunction,
                     kRaiseFunction })
            {
                targetFunctions.push_back(
                    lua::LuaCallbackTableFunction::RecordCallWithOwnerActorId(
                        std::string(functionName),
                        static_cast<double>(currentTarget->actorId)));
            }
        }
        else
        {
            for (std::string_view functionName : {
                     kSetMpFunction,
                     kSetTpFunction })
            {
                targetFunctions.push_back(
                    lua::LuaCallbackTableFunction::RecordCallWithOwnerActorId(
                        std::string(functionName),
                        static_cast<double>(currentTarget->actorId)));
            }
        }
        getCursorTarget = lua::LuaCallbackTableFunction::Table(
            std::string(kGetCursorTargetFunction),
            std::move(targetFields),
            std::move(targetFunctions));
    }

    std::vector<lua::LuaCallbackTableFunction> functions;
    // The pushes below, plus one per resolver-declared method.
    functions.reserve(155 + std::size(kResolverDeclaredMethods));
    functions.push_back(
        std::move(getCursorTarget));
    functions.push_back(
        lua::LuaCallbackTableFunction::Number("getPlaytime", playTime));
    // The UTC second at dispatch, the unit CharVar expiry uses; quests store it for timers.
    functions.push_back(
        lua::LuaCallbackTableFunction::Number("getServerTime", static_cast<double>(std::time(nullptr))));
    functions.push_back(
        lua::LuaCallbackTableFunction::Number("getInitialTown", initialTown));
    functions.push_back(
        lua::LuaCallbackTableFunction::Number("getChocoboAppearance", chocoboAppearance));
    // Read-only raw work, the same value the special-event publishers send.
    functions.push_back(
        lua::LuaCallbackTableFunction::Number(
            "getSpecialEventWork",
            static_cast<double>(ActiveSpecialEventWork())));
    functions.push_back(
        lua::LuaCallbackTableFunction::Number("getSNpcSkin", companionSkin));
    functions.push_back(
        lua::LuaCallbackTableFunction::Number("getSNpcPersonality", companionPersonality));
    functions.push_back(
        lua::LuaCallbackTableFunction::Number("getSNpcCoordinate", companionCoordinate));
    // Scripts read the preset back as a class id so no script writes 1070000.
    functions.push_back(
        lua::LuaCallbackTableFunction::Number("getSNpcActorClassId", companionActorClassId));
    functions.push_back(
        lua::LuaCallbackTableFunction::Number("getZoneId", effectiveZoneId));
    functions.push_back(
        lua::LuaCallbackTableFunction::Number(
            "getContentGroupId",
            static_cast<double>(session.currentContentGroupId)));
    functions.push_back(lua::LuaCallbackTableFunction::Nil("isReadyForPositionChange"));
    functions.push_back(
        lua::LuaCallbackTableFunction::Number("getHP", hp));
    functions.push_back(
        lua::LuaCallbackTableFunction::Number("getMaxHP", hpMax));
    functions.push_back(
        lua::LuaCallbackTableFunction::Number("getAnima", anima));
    functions.push_back(
        // classId 0 is the active class/job's own level; any other id is that
        // class's level regardless of which class is currently active. The
        // resolver dispatches getClassLevel directly, so this only reserves
        // the table key.
        lua::LuaCallbackTableFunction::Nil("getClassLevel"));
    // The handle resolver supplies these methods; the descriptor must expose
    // their keys as well as the descriptor-free player surface.
    functions.push_back(lua::LuaCallbackTableFunction::Nil("getLevel"));
    functions.push_back(lua::LuaCallbackTableFunction::Nil("getClass"));
    functions.push_back(lua::LuaCallbackTableFunction::Nil("getJob"));
    functions.push_back(lua::LuaCallbackTableFunction::Nil("getMP"));
    functions.push_back(lua::LuaCallbackTableFunction::Nil("addMP"));
    functions.push_back(lua::LuaCallbackTableFunction::Nil("addHP"));
    functions.push_back(lua::LuaCallbackTableFunction::Nil("addTP"));
    functions.push_back(lua::LuaCallbackTableFunction::Nil("getHPP"));
    functions.push_back(lua::LuaCallbackTableFunction::Nil("delHP"));
    functions.push_back(lua::LuaCallbackTableFunction::Nil("getMod"));
    functions.push_back(lua::LuaCallbackTableFunction::Nil("addMod"));
    functions.push_back(lua::LuaCallbackTableFunction::Nil("subtractMod"));
    functions.push_back(lua::LuaCallbackTableFunction::Nil("hasItemEquippedInSlot"));
    functions.push_back(
        lua::LuaCallbackTableFunction::Table(
            "getBonusPointAllocation",
            { lua::LuaCallbackTableField::Number("budget", bonusPointBudget),
              lua::LuaCallbackTableField::Number("cap", bonusPointCap),
              lua::LuaCallbackTableField::Number("strength", bonusPointStrength),
              lua::LuaCallbackTableField::Number("vitality", bonusPointVitality),
              lua::LuaCallbackTableField::Number("dexterity", bonusPointDexterity),
              lua::LuaCallbackTableField::Number("intelligence", bonusPointIntelligence),
              lua::LuaCallbackTableField::Number("mind", bonusPointMind),
              lua::LuaCallbackTableField::Number("piety", bonusPointPiety) },
            {}));
    functions.push_back(
        lua::LuaCallbackTableFunction::Number("getID", actorId));
    functions.push_back(
        lua::LuaCallbackTableFunction::String(
            "getName",
            session.character.has_value() ? session.character->name : std::string()));
    functions.push_back(
        lua::LuaCallbackTableFunction::String("getSNpcNickname", companionNickname));
    functions.push_back(
        lua::LuaCallbackTableFunction::Boolean(
            "isAlive",
            session.playerState != PlayerLifeState::KO));
    functions.push_back(
        lua::LuaCallbackTableFunction::Boolean(
            "isDead",
            session.playerState == PlayerLifeState::KO));
    functions.push_back(
        lua::LuaCallbackTableFunction::Number(std::string(kGetStateFunction), actorState));
    functions.push_back(
        lua::LuaCallbackTableFunction::Number(
            std::string(kGetMountStateFunction),
            mountState));
    functions.push_back(
        // getPos indexes x, y, z, rotation, and zoneId from zero.
        lua::LuaCallbackTableFunction::Table(
            "getPos",
            { lua::LuaCallbackTableField::NumberIndex(0, positionX),
              lua::LuaCallbackTableField::NumberIndex(1, positionY),
              lua::LuaCallbackTableField::NumberIndex(2, positionZ),
              lua::LuaCallbackTableField::NumberIndex(3, positionRotation),
              lua::LuaCallbackTableField::NumberIndex(4, effectiveZoneId) },
            {}));
    functions.push_back(
        std::move(getPrivateAreaFunction));
    functions.push_back(
        // Event kinds are command 0, talk 1, push 2, emote 3, and diagnostic 127.
        lua::LuaCallbackTableFunction::Number(
            "getEventType",
            static_cast<double>(session.currentEventType)));
    functions.push_back(
        lua::LuaCallbackTableFunction::String(
            "getEventName",
            session.currentEventName));
    // Leading numeric update param of the CURRENT event (nil otherwise) so
    // content reads == 1; the stamp rejects a prior event's params when a
    // resume path carries none.
    double eventResult    = 0.0;
    bool   hasEventResult = false;
    if (!session.lastEventUpdateLuaParams.empty() &&
        session.lastEventUpdateEventOwner == session.currentEventOwner &&
        session.lastEventUpdateEventName == session.currentEventName)
    {
        const MapLuaRuntimeParamDecodeResult decoded =
            DecodeLuaParams(session.lastEventUpdateLuaParams);
        if (!decoded.arguments.empty() &&
            decoded.arguments.front().type == MapLuaRuntimeActionArgumentType::Number)
        {
            eventResult    = decoded.arguments.front().numberValue;
            hasEventResult = true;
        }
    }
    functions.push_back(
        hasEventResult
            ? lua::LuaCallbackTableFunction::Number("getEventResult", eventResult)
            : lua::LuaCallbackTableFunction::Nil("getEventResult"));
    functions.push_back(
        lua::LuaCallbackTableFunction::Boolean("isSceneCancelled", IsSceneCancelled(session)));
    functions.push_back(
        lua::LuaCallbackTableFunction::BooleanForQuestLookupByNameOrId(
            "hasQuest",
            std::move(hasQuestEntries)));
    functions.push_back(
        lua::LuaCallbackTableFunction::BooleanForNumberArgumentSet(
            "hasCompletedQuest",
            std::move(completedQuestIds)));
    functions.push_back(
        lua::LuaCallbackTableFunction::NumberForNumberArgumentMap(
            "getNpcLsQuestForIndex",
            std::move(npcLsQuestByIndex)));
    functions.push_back(
        lua::LuaCallbackTableFunction::Number(
            "getSolePendingNpcLsQuest",
            static_cast<double>(solePendingNpcLsQuestId)));
    functions.push_back(
        lua::LuaCallbackTableFunction::NumberForStringArgumentMap(
            std::string(kPlayerGetVarFunction),
            std::move(characterVarEntries)));
    functions.push_back(
        lua::LuaCallbackTableFunction::NumberForStringArgumentMap(
            std::string(kPlayerGetLocalVarFunction),
            std::move(localVarEntries)));
    functions.push_back(
        lua::LuaCallbackTableFunction::Boolean("isDiscipleOfWar", discipline.war));
    functions.push_back(
        lua::LuaCallbackTableFunction::Boolean("isDiscipleOfMagic", discipline.magic));
    functions.push_back(
        lua::LuaCallbackTableFunction::Boolean("isDiscipleOfHand", discipline.hand));
    functions.push_back(
        lua::LuaCallbackTableFunction::Boolean("isDiscipleOfLand", discipline.land));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetHomePointFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetHomePointInnFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetFavoredAetheryteFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetGrandCompanyFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kInductGrandCompanyRecruitFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::Number("getHomePoint", homepoint));
    functions.push_back(
        lua::LuaCallbackTableFunction::Number("getHomePointInn", homepointInn));
    lua::LuaCallbackTableFunction guildleveDirectorFunction =
        lua::LuaCallbackTableFunction::Nil("getGuildleveDirector");
    if (guildleveDirector != nullptr)
    {
        guildleveDirectorFunction = lua::LuaCallbackTableFunction::Table(
            "getGuildleveDirector",
            { lua::LuaCallbackTableField::Number(
                  "actorId",
                  guildleveDirector->actorId),
              lua::LuaCallbackTableField::Number(
                  "guildleveId",
                  guildleveDirector->guildleve->guildleveId),
              lua::LuaCallbackTableField::Number(
                  "selectedDifficulty",
                  guildleveDirector->guildleve->selectedDifficulty),
              lua::LuaCallbackTableField::Number(
                  "completionTime",
                  guildleveDirector->guildleve->completionTime),
              lua::LuaCallbackTableField::Number(
                  "attemptCount", guildleveDirector->guildleve->attemptCount) },
            MakeDirectorFunctions(
                guildleveDirector->actorId,
                true));
    }
    functions.push_back(std::move(guildleveDirectorFunction));
    functions.push_back(
        lua::LuaCallbackTableFunction::BooleanForNumberArgumentSet(
            "hasAetheryteNodeUnlocked",
            std::move(unlockedAetheryteIds)));
    // Traits share command acquisition, so hasTrait reads the same id set
    // scripts query through hasCommand.
    functions.push_back(
        lua::LuaCallbackTableFunction::BooleanForNumberArgumentSet(
            "hasTrait",
            acquiredCommandIds));
    functions.push_back(
        lua::LuaCallbackTableFunction::BooleanForNumberArgumentSet(
            "hasCommand",
            std::move(acquiredCommandIds)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kUnlockAetheryteNodeFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCallAndAddQuestLookup(
            std::string(kPlayerAddQuestFunction),
            std::move(addQuestEntries)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kPlayerCompleteQuestFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kPlayerAbandonQuestFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kPlayerRemoveCompletedQuestFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetHpFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetMaxHpFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kPushActionResultFunction)));
    functions.push_back(lua::LuaCallbackTableFunction::RecordCall("setMovementSpeed"));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSendMessageFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSendGameMessageFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSendKeyItemObtainedFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kBroadcastGameMessageFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(
            std::string(kSendGameMessageCustomSenderFunction)));
    functions.push_back(
        // Uses the display-id sender packet.
        lua::LuaCallbackTableFunction::RecordCall(
            std::string(kSendGameMessageLocalizedDisplayNameFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSendUserDataFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kAddDirectorFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetLoginDirectorFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::ActorLookupByName(
            "getDirector",
            MakeDirectorLookupEntries(session)));
    functions.push_back(
        lua::LuaCallbackTableFunction::ActorLookupById(
            std::string(kGetActorInInstanceFunction),
            MakeActorLookupEntries(staticActors)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kRunEventFunctionFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kKickEventFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(
            std::string(kKickCommandEventFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kChangeMusicFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCallWithLeadingNumber(
            std::string(kResetMusicFunction),
            static_cast<double>(zoneDayMusic)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(
            std::string(kBlockInformationRequestsFunction)));
    functions.push_back(
        // These actions emit one packet for the player's actor.
        lua::LuaCallbackTableFunction::RecordCall(std::string(kPlayAnimationFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(
            std::string(kSetNpcLinkshellStateFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(
            std::string(kSimulateBattleNpcKillFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kReloadGlobalFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kReloadScriptFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetCalamityModeFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kLogoutFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kQuitGameFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kDisengageFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetAwayFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetGearHiddenFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetActionQueueEnabledFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kEngageFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kChangeStateFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetBattleModeFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kPlayerAddExpFunction)));
    functions.push_back(lua::LuaCallbackTableFunction::RecordCall("claimCaravanReward"));
    functions.push_back(lua::LuaCallbackTableFunction::RecordCall("releaseCofferLoot"));
    functions.push_back(lua::LuaCallbackTableFunction::RecordCall("sendGuildleveLine"));
    functions.push_back(lua::LuaCallbackTableFunction::RecordCall("sendGuildleveAttention"));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kPlayerSetVarFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kPlayerIncrementVarFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(
            std::string(kPlayerSetVarExpirationFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(
            std::string(kPlayerClearVarsWithPrefixFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kPlayerSetLocalVarFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kGraphicChangeFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSendAppearanceFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetMpFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetMaxMpFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetTpFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetClassJobFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kChangeJobFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(
            std::string(kSetBonusPointAllocationFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(
            std::string(kResetBonusPointAllocationFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kAddStatusEffectFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kRemoveStatusEffectFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kRaiseFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kOfferRaiseFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kResetRecastsFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kResolveRaiseOfferFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kResolvePartyTeleportOfferFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordGlobalCallWithLeadingNumber(
            std::string(kSetModFunction),
            actorId));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetMountStateFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetLoginDreamFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kChangeSpeedFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(
            std::string(kStartChocoboRentalFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(
            std::string(kSetChocoboAppearanceFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetSNpcFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(
            std::string(kSetSNpcNicknameFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(
            std::string(kGrantNpcLinkshellFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kLearnCommandFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kExaminePlayerFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kChangeEquipmentFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(
            std::string(kEquipAbilityFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kDoEmoteFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kEndEventFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetEventStatusFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSpawnRetainerFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kDespawnRetainerFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::Table(
            std::string(kGetTradeOfferingsFunction),
            { lua::LuaCallbackTableField::Number(
                  "packageId",
                  static_cast<double>(kTradeOfferingPackageId)),
              lua::LuaCallbackTableField::Number(
                  "capacity",
                  static_cast<double>(kTradeOfferingPackageCapacity)) },
            {}));
    functions.push_back(
        lua::LuaCallbackTableFunction::Boolean(
            std::string(kIsPartyLeaderFunction),
            isPartyLeader));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kSetPartySignFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::Boolean(
            std::string(kIsTradingFunction),
            isTrading));
    functions.push_back(
        lua::LuaCallbackTableFunction::Boolean(
            std::string(kIsTradeAcceptedFunction),
            isTradeAccepted));
    functions.push_back(
        std::move(getTradePartnerFunction));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kAcceptTradeFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kAddTradeItemFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kRemoveTradeItemFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(std::string(kClearTradeItemsFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::RecordCall(
            std::string(kCloseTradeTransactionFunction)));
    functions.push_back(
        lua::LuaCallbackTableFunction::Table(
            "getZone",
            MakeZoneObjectFunctions(
                static_cast<std::uint32_t>(effectiveZoneId),
                session.nextDirectorId,
                session.nextContentAreaId,
                activeContentAreaId)));
    functions.push_back(
        lua::LuaCallbackTableFunction::QuestLookupByNameOrId(
            "getQuest",
            std::move(questEntries)));
    functions.push_back(
        lua::LuaCallbackTableFunction::ItemPackageLookupById(
            std::string(kGetItemPackageFunction),
            MakeItemPackageLookupEntries(session),
            { std::string(kItemPackageAddItemFunction),
              std::string(kItemPackageAddItemsFunction),
              std::string(kItemPackageRemoveItemFunction),
              std::string(kItemPackageRemoveItemAtSlotFunction),
              std::string(kItemPackageRepairItemFunction),
              std::string(kItemPackageRepairItemNpcFunction),
              std::string(kItemPackageRepairItemsNpcFunction) }));
    functions.push_back(
        lua::LuaCallbackTableFunction::Table(
            "getEquipment",
            { lua::LuaCallbackTableFunction::RecordCall(std::string(kEquipmentSetFunction)) }));

    // These methods dispatch through the player handle resolver. Declare them
    // in the descriptor so its immutable player table exposes the methods to
    // Lua before the resolver receives the call.
    for (std::string_view name : kResolverDeclaredMethods)
    {
        functions.push_back(
            lua::LuaCallbackTableFunction::RecordCall(std::string(name)));
    }

    lua::LuaCallbackArgument playerArgument =
        lua::LuaCallbackArgument::Table(std::move(fields), std::move(functions));
    // Add same-hook read-after-write accessors over the variable snapshots.
    playerArgument.installVarAccessors      = true;
    playerArgument.varAccessorCharacterVars = std::move(characterVarAccessorSeed);
    playerArgument.varAccessorLocalVars     = std::move(localVarAccessorSeed);
    // Add same-hook read-after-write completed quest accessors.
    playerArgument.installCompletedQuestAccessors = true;
    playerArgument.completedQuestAccessorSeed     = std::move(completedQuestAccessorSeed);
    return playerArgument;
}

} // namespace bahamut::map
