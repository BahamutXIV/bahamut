#include "zone_in_dispatch.h"

#include "actor/character_state.h"
#include "inventory/item_persistence.h"
#include "map_runtime.h"
#include "map_settings.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/s2c/0x0005_set_map.h"
#include "protocol/game/s2c/0x0006_mass_delete_actor_start.h"
#include "protocol/game/s2c/0x0007_delete_all_actors.h"
#include "protocol/game/s2c/0x000c_set_music.h"
#include "protocol/game/s2c/0x000d_set_weather.h"
#include "protocol/game/s2c/0x0010_set_dalamud.h"
#include "protocol/game/s2c/0x00e2_unknown_0xe2.h"
#include "protocol/game/s2c/0x00e3_set_actor_quest_graphic.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/0x0136_set_event_status.h"
#include "protocol/game/s2c/0x016d_inventory_begin_change.h"
#include "protocol/game/s2c/0x016e_inventory_end_change.h"
#include "protocol/game/s2c/0x017b_change_shadow_actor_flag.h"
#include "protocol/game/s2c/0x0193_set_control_state.h"
#include "protocol/game/s2c/game_message_variants.h"
#include "protocol/game/s2c/mass_delete_actor.h"

#include <array>
#include <optional>
#include <utility>

namespace bahamut::map
{
namespace
{

inline constexpr std::uint16_t kInstanceEntryTextId = 34108;

inline constexpr std::array<std::uint16_t, 6> kZoneInItemPackageOrder = {
    kCharacterItemPackageNormal,
    kCharacterItemPackageCurrencyCrystals,
    kCharacterItemPackageKeyItems,
    kCharacterItemPackageBazaar,
    kCharacterItemPackageMeldRequest,
    kCharacterItemPackageLoot
};

ZoneInDispatchIntent makeIntent(
    ZoneInDispatchIntentKind kind,
    const ZoneInPlan&        plan,
    std::uint32_t            argument      = 0,
    std::uint16_t            itemPackageId = 0)
{
    ZoneInDispatchIntent intent{
        kind,
        plan.sessionId,
        plan.characterId,
        plan.zoneId,
        plan.spawnType,
        plan.loginDirectorActorId,
        plan.kind == ZoneInKind::Login,
        itemPackageId,
        argument
    };

    intent.speedProfile    = plan.speedProfile;
    intent.speedMultiplier = plan.speedMultiplier;
    intent.netStatus       = plan.netStatus;
    intent.loginDreamCode  = plan.loginDreamCode;

    if (plan.areaKind == ZoneAreaKind::PrivateArea)
    {
        intent.privateArea     = plan.privateArea;
        intent.privateAreaType = plan.privateAreaType;
    }

    return intent;
}

void addSendZoneInPackets(std::vector<ZoneInDispatchIntent>& intents, const ZoneInPlan& plan)
{
    intents.push_back(makeIntent(ZoneInDispatchIntentKind::SetActorIsZoningPacket, plan));
    intents.push_back(makeIntent(
        ZoneInDispatchIntentKind::SetDalamudPacket, plan, ArrivalDalamudLevel()));
    // Login carries mode 1 and zone changes mode 4: xivl-decomp:docs/resource/music-song-names.md#packet-observations
    intents.push_back(makeIntent(
        ZoneInDispatchIntentKind::SetMusicPacket,
        plan,
        plan.kind == ZoneInKind::Login ? protocol::map::kSetMusicEffectImmediate : protocol::map::kSetMusicEffectFadeIn));
    intents.push_back(makeIntent(
        ZoneInDispatchIntentKind::SetWeatherPacket, plan, ArrivalWeatherTransition()));
    intents.push_back(makeIntent(ZoneInDispatchIntentKind::SetMapPacket, plan));
    intents.push_back(makeIntent(ZoneInDispatchIntentKind::PlayerSpawnPackets, plan));
    intents.push_back(makeIntent(ZoneInDispatchIntentKind::InventoryBeginChangePacket, plan));

    for (std::uint16_t packageId : kZoneInItemPackageOrder)
    {
        intents.push_back(makeIntent(ZoneInDispatchIntentKind::ItemPackagePackets, plan, 0, packageId));
    }

    intents.push_back(makeIntent(ZoneInDispatchIntentKind::EquipmentUpdatePackets, plan));
    intents.push_back(makeIntent(ZoneInDispatchIntentKind::InventoryEndChangePacket, plan));
    intents.push_back(makeIntent(ZoneInDispatchIntentKind::PlayerInitPackets, plan));
    intents.push_back(makeIntent(ZoneInDispatchIntentKind::AreaMasterSpawnPackets, plan));
    intents.push_back(makeIntent(ZoneInDispatchIntentKind::DebugActorSpawnPackets, plan));
    intents.push_back(makeIntent(ZoneInDispatchIntentKind::WorldMasterSpawnPackets, plan));
    intents.push_back(makeIntent(ZoneInDispatchIntentKind::SendInstanceUpdate, plan));
}

void addPostZoneInSessionWork(std::vector<ZoneInDispatchIntent>& intents, const ZoneInPlan& plan)
{
    intents.push_back(makeIntent(ZoneInDispatchIntentKind::SavePlayerPosition, plan));
    intents.push_back(makeIntent(ZoneInDispatchIntentKind::ClearInstance, plan));
    intents.push_back(makeIntent(ZoneInDispatchIntentKind::ForceInstanceUpdate, plan));
    intents.push_back(makeIntent(ZoneInDispatchIntentKind::UnlockUpdates, plan));
    intents.push_back(makeIntent(ZoneInDispatchIntentKind::CallLuaOnZoneIn, plan));
}

void addTransferKeepListMassDelete(std::vector<ZoneInDispatchIntent>& intents, const ZoneInPlan& plan)
{
    const std::uint32_t appendInstanceText =
        plan.areaKind == ZoneAreaKind::PrivateArea ? 1U : 0U;
    intents.push_back(
        makeIntent(ZoneInDispatchIntentKind::TransferKeepListMassDelete, plan, appendInstanceText));
}

[[nodiscard]] std::optional<protocol::SubPacket> buildPacketForIntent(
    const ZoneInDispatchIntent& intent,
    const ZoneDefinition&       zone,
    const CharacterCore*        character,
    const ZonePrivateArea*      privateArea)
{
    switch (intent.kind)
    {
        case ZoneInDispatchIntentKind::DeleteAllActorsPacket:
            return protocol::map::BuildDeleteAllActorsPacket(intent.actorId);
        case ZoneInDispatchIntentKind::MassDeleteActorStartPacket:
            return protocol::map::BuildMassDeleteActorStartPacket(intent.actorId);
        case ZoneInDispatchIntentKind::MassDeleteActorExemptChunkPacket:
            return protocol::map::BuildMassDeleteActorX11Packet(
                intent.actorId,
                intent.massDeleteExemptActorIds);
        case ZoneInDispatchIntentKind::MassDeleteActorEndPacket:
            return protocol::map::BuildDeleteAllActorsPacket(intent.actorId);
        case ZoneInDispatchIntentKind::Unknown0xE2Packet:
            return protocol::map::BuildUnknown0xE2Packet(
                intent.actorId,
                static_cast<std::uint8_t>(intent.argument & 0xFF));
        case ZoneInDispatchIntentKind::WorldMasterInstanceEntryTextPacket:
            return protocol::map::BuildGameMessageWithoutActorPacket(
                kWorldMasterActorId,
                kWorldMasterActorId,
                kInstanceEntryTextId,
                protocol::map::kMessageTypeSystem);
        case ZoneInDispatchIntentKind::SetControlStatePacket:
            return protocol::map::BuildSetControlStatePacket(
                intent.actorId,
                protocol::map::kSetControlStateSubOpInitGate,
                protocol::map::kSetControlStateSessionInitArg);
        case ZoneInDispatchIntentKind::QuestEnpcSetEventStatusPacket:
            return protocol::map::BuildSetEventStatusPacket(
                intent.questEnpcSourceActorId,
                intent.argument != 0,
                intent.questEnpcEventConditionType,
                intent.questEnpcConditionName);
        case ZoneInDispatchIntentKind::QuestEnpcQuestGraphicPacket:
            return protocol::map::BuildSetActorQuestGraphicPacket(
                intent.questEnpcSourceActorId,
                static_cast<std::int32_t>(intent.argument));
        case ZoneInDispatchIntentKind::SetActorIsZoningPacket:
            return protocol::map::BuildChangeShadowActorFlagPacket(intent.actorId, intent.argument != 0);
        case ZoneInDispatchIntentKind::SetDalamudPacket:
            return protocol::map::BuildSetDalamudPacket(
                intent.actorId,
                static_cast<std::uint8_t>(intent.argument & 0xFF));
        case ZoneInDispatchIntentKind::SetMusicPacket:
            return protocol::map::BuildSetMusicPacket(
                intent.actorId,
                MapRuntime::CurrentContextMusic(character, privateArea, zone.dayMusic),
                static_cast<std::uint16_t>(intent.argument & 0xFFFF));
        case ZoneInDispatchIntentKind::SetWeatherPacket:
            return protocol::map::BuildSetWeatherPacket(
                intent.actorId,
                ArrivalWeatherId(),
                static_cast<std::uint16_t>(intent.argument & 0xFFFF));
        case ZoneInDispatchIntentKind::SetMapPacket:
            return protocol::map::BuildSetMapPacket(intent.actorId, zone.regionId, zone.id);
        case ZoneInDispatchIntentKind::InventoryBeginChangePacket:
            return protocol::map::BuildInventoryBeginChangePacket(intent.actorId, true);
        case ZoneInDispatchIntentKind::InventoryEndChangePacket:
            return protocol::map::BuildInventoryEndChangePacket(intent.actorId);
        case ZoneInDispatchIntentKind::PlayerSpawnPackets:
        case ZoneInDispatchIntentKind::ItemPackagePackets:
        case ZoneInDispatchIntentKind::EquipmentUpdatePackets:
        case ZoneInDispatchIntentKind::PlayerInitPackets:
        case ZoneInDispatchIntentKind::AreaMasterSpawnPackets:
        case ZoneInDispatchIntentKind::DebugActorSpawnPackets:
        case ZoneInDispatchIntentKind::WorldMasterSpawnPackets:
        case ZoneInDispatchIntentKind::SendInstanceUpdate:
        case ZoneInDispatchIntentKind::SavePlayerPosition:
        case ZoneInDispatchIntentKind::ClearInstance:
        case ZoneInDispatchIntentKind::ForceInstanceUpdate:
        case ZoneInDispatchIntentKind::UnlockUpdates:
        case ZoneInDispatchIntentKind::CallLuaOnZoneIn:
        case ZoneInDispatchIntentKind::TransferKeepListMassDelete:
            return std::nullopt;
    }

    return std::nullopt;
}

void failPacketPlan(ZoneInDispatchPacketPlan& packetPlan, ZoneInDispatchError error)
{
    packetPlan.clientSends.clear();
    packetPlan.runtimeActions.clear();
    packetPlan.deferredIntents.clear();
    packetPlan.error = error;
}

[[nodiscard]] std::optional<ZoneInDispatchRuntimeAction> makeRuntimeAction(
    const ZoneInDispatchIntent& intent)
{
    ZoneInDispatchRuntimeAction action;
    action.sessionId = intent.sessionId;
    action.actorId   = intent.actorId;
    action.zoneId    = intent.zoneId;
    action.argument  = intent.argument;

    switch (intent.kind)
    {
        case ZoneInDispatchIntentKind::SendInstanceUpdate:
            action.kind  = ZoneInDispatchRuntimeActionKind::SendInstanceUpdate;
            action.force = false;
            return action;
        case ZoneInDispatchIntentKind::ForceInstanceUpdate:
            action.kind  = ZoneInDispatchRuntimeActionKind::SendInstanceUpdate;
            action.force = true;
            return action;
        case ZoneInDispatchIntentKind::SavePlayerPosition:
            action.kind = ZoneInDispatchRuntimeActionKind::SavePlayerPosition;
            return action;
        case ZoneInDispatchIntentKind::ClearInstance:
            action.kind = ZoneInDispatchRuntimeActionKind::ClearInstance;
            return action;
        case ZoneInDispatchIntentKind::UnlockUpdates:
            action.kind = ZoneInDispatchRuntimeActionKind::UnlockUpdates;
            return action;
        case ZoneInDispatchIntentKind::CallLuaOnZoneIn:
            action.kind = ZoneInDispatchRuntimeActionKind::CallLuaOnZoneIn;
            return action;
        case ZoneInDispatchIntentKind::TransferKeepListMassDelete:
            action.kind = ZoneInDispatchRuntimeActionKind::TransferKeepListMassDelete;
            return action;
        case ZoneInDispatchIntentKind::DeleteAllActorsPacket:
        case ZoneInDispatchIntentKind::MassDeleteActorStartPacket:
        case ZoneInDispatchIntentKind::MassDeleteActorExemptChunkPacket:
        case ZoneInDispatchIntentKind::MassDeleteActorEndPacket:
        case ZoneInDispatchIntentKind::Unknown0xE2Packet:
        case ZoneInDispatchIntentKind::WorldMasterInstanceEntryTextPacket:
        case ZoneInDispatchIntentKind::SetControlStatePacket:
        case ZoneInDispatchIntentKind::QuestEnpcSetEventStatusPacket:
        case ZoneInDispatchIntentKind::QuestEnpcQuestGraphicPacket:
        case ZoneInDispatchIntentKind::SetActorIsZoningPacket:
        case ZoneInDispatchIntentKind::SetDalamudPacket:
        case ZoneInDispatchIntentKind::SetMusicPacket:
        case ZoneInDispatchIntentKind::SetWeatherPacket:
        case ZoneInDispatchIntentKind::SetMapPacket:
        case ZoneInDispatchIntentKind::PlayerSpawnPackets:
        case ZoneInDispatchIntentKind::InventoryBeginChangePacket:
        case ZoneInDispatchIntentKind::ItemPackagePackets:
        case ZoneInDispatchIntentKind::EquipmentUpdatePackets:
        case ZoneInDispatchIntentKind::InventoryEndChangePacket:
        case ZoneInDispatchIntentKind::PlayerInitPackets:
        case ZoneInDispatchIntentKind::AreaMasterSpawnPackets:
        case ZoneInDispatchIntentKind::DebugActorSpawnPackets:
        case ZoneInDispatchIntentKind::WorldMasterSpawnPackets:
            return std::nullopt;
    }

    return std::nullopt;
}

[[nodiscard]] bool appendPlayerSpawnEntries(
    ZoneInDispatchPacketPlan&   packetPlan,
    const ZoneInDispatchIntent& intent,
    const ZoneDefinition&       zone,
    const CharacterCore*        character,
    const AchievementSummary*   achievementSummary)
{
    if (character == nullptr)
    {
        packetPlan.deferredIntents.push_back(intent);
        return true;
    }

    if (character->id != intent.actorId)
    {
        failPacketPlan(packetPlan, ZoneInDispatchError::PacketBuildFailed);
        return false;
    }

    PlayerSpawnContext context;
    context.achievementSummary      = achievementSummary;
    context.spawnType               = intent.spawnType;
    context.loginDirectorActorId    = intent.loginDirectorActorId;
    context.isFirstSelfSpawn        = intent.isFirstSelfSpawn;
    context.isInn                   = zone.isInn;
    context.unlockAllCutscenes      = ActiveMapSettings().unendingJourneyUnlocked;
    context.speedProfile            = intent.speedProfile;
    context.speedMultiplier         = intent.speedMultiplier;
    context.netStatus               = intent.netStatus;
    context.loginDreamCode          = intent.loginDreamCode;
    PlayerSpawnPlan playerSpawnPlan = BuildInitialSelfPlayerSpawnPlan(*character, context);
    if (!playerSpawnPlan.Succeeded())
    {
        failPacketPlan(packetPlan, ZoneInDispatchError::PacketBuildFailed);
        return false;
    }

    bool hasDeferredEntry = false;
    for (const PlayerSpawnEntry& playerSpawnEntry : playerSpawnPlan.entries)
    {
        if (playerSpawnEntry.packet.has_value())
        {
            packetPlan.clientSends.push_back(*playerSpawnEntry.packet);
        }
        else
        {
            hasDeferredEntry = true;
        }
    }

    if (hasDeferredEntry)
    {
        packetPlan.deferredIntents.push_back(intent);
    }

    return true;
}

[[nodiscard]] bool appendItemPackageEntries(
    ZoneInDispatchPacketPlan&   packetPlan,
    const ZoneInDispatchIntent& intent,
    const CharacterCore*        character)
{
    if (character == nullptr)
    {
        packetPlan.deferredIntents.push_back(intent);
        return true;
    }

    if (character->id != intent.actorId)
    {
        failPacketPlan(packetPlan, ZoneInDispatchError::PacketBuildFailed);
        return false;
    }

    const CharacterItemPackage* itemPackage = FindCharacterItemPackage(*character, intent.itemPackageId);
    if (itemPackage == nullptr)
    {
        failPacketPlan(packetPlan, ZoneInDispatchError::MissingItemPackage);
        return false;
    }

    ItemPackagePlan itemPackagePlan = BuildFullItemPackagePlan(intent.actorId, *itemPackage);
    if (!itemPackagePlan.Succeeded())
    {
        failPacketPlan(packetPlan, ZoneInDispatchError::PacketBuildFailed);
        return false;
    }

    for (const ItemPackageEntry& itemPackageEntry : itemPackagePlan.entries)
    {
        if (!itemPackageEntry.packet.has_value())
        {
            failPacketPlan(packetPlan, ZoneInDispatchError::PacketBuildFailed);
            return false;
        }

        packetPlan.clientSends.push_back(*itemPackageEntry.packet);
    }

    return true;
}

[[nodiscard]] bool appendEquipmentUpdateEntries(
    ZoneInDispatchPacketPlan&   packetPlan,
    const ZoneInDispatchIntent& intent,
    const CharacterCore*        character)
{
    if (character == nullptr)
    {
        packetPlan.deferredIntents.push_back(intent);
        return true;
    }

    if (character->id != intent.actorId)
    {
        failPacketPlan(packetPlan, ZoneInDispatchError::PacketBuildFailed);
        return false;
    }

    EquipmentUpdatePlan equipmentPlan =
        BuildFullEquipmentUpdatePlan(intent.actorId, character->activeEquipment);
    if (!equipmentPlan.Succeeded())
    {
        failPacketPlan(packetPlan, ZoneInDispatchError::PacketBuildFailed);
        return false;
    }

    for (const EquipmentUpdateEntry& equipmentEntry : equipmentPlan.entries)
    {
        if (!equipmentEntry.packet.has_value())
        {
            failPacketPlan(packetPlan, ZoneInDispatchError::PacketBuildFailed);
            return false;
        }

        packetPlan.clientSends.push_back(*equipmentEntry.packet);
    }

    return true;
}

[[nodiscard]] bool appendPlayerInitEntries(
    ZoneInDispatchPacketPlan&     packetPlan,
    const ZoneInDispatchIntent&   intent,
    const CharacterCore*          character,
    std::uint32_t                 currentUnixTimeUtc,
    const PlayerInitSessionFacts& facts)
{
    if (character == nullptr)
    {
        packetPlan.deferredIntents.push_back(intent);
        return true;
    }

    if (character->id != intent.actorId)
    {
        failPacketPlan(packetPlan, ZoneInDispatchError::PacketBuildFailed);
        return false;
    }

    PlayerInitPlan playerInitPlan =
        BuildInitialPlayerInitPlan(*character, currentUnixTimeUtc, facts);
    if (!playerInitPlan.Succeeded())
    {
        failPacketPlan(packetPlan, ZoneInDispatchError::PacketBuildFailed);
        return false;
    }

    bool hasDeferredEntry = false;
    for (const PlayerInitEntry& playerInitEntry : playerInitPlan.entries)
    {
        if (playerInitEntry.packet.has_value())
        {
            packetPlan.clientSends.push_back(*playerInitEntry.packet);
        }
        else
        {
            hasDeferredEntry = true;
        }
    }

    if (hasDeferredEntry)
    {
        packetPlan.deferredIntents.push_back(intent);
    }

    return true;
}

[[nodiscard]] bool appendSystemActorSpawnEntries(
    ZoneInDispatchPacketPlan& packetPlan,
    SystemActorSpawnPlan      systemActorPlan)
{
    if (!systemActorPlan.Succeeded())
    {
        failPacketPlan(packetPlan, ZoneInDispatchError::PacketBuildFailed);
        return false;
    }

    for (const SystemActorSpawnEntry& systemActorEntry : systemActorPlan.entries)
    {
        if (!systemActorEntry.packet.has_value())
        {
            failPacketPlan(packetPlan, ZoneInDispatchError::PacketBuildFailed);
            return false;
        }

        packetPlan.clientSends.push_back(*systemActorEntry.packet);
    }

    return true;
}

} // namespace

bool ZoneInDispatchPlan::Succeeded() const
{
    return error == ZoneInDispatchError::None;
}

bool ZoneInDispatchPacketPlan::Succeeded() const
{
    return error == ZoneInDispatchError::None;
}

std::uint16_t ArrivalWeatherId()
{
    return ActiveMapSettings().arrivalWeatherDalamud ? protocol::map::kSetWeatherDalamud
                                                     : protocol::map::kSetWeatherClear;
}

std::uint16_t ArrivalWeatherTransition()
{
    return ActiveMapSettings().arrivalWeatherDalamud ? protocol::map::kSetWeatherTransitionArrival
                                                     : protocol::map::kSetWeatherTransitionImmediate;
}

std::uint8_t ArrivalDalamudLevel()
{
    return ActiveMapSettings().arrivalDalamudMoon ? protocol::map::kSetDalamudMoonLevel
                                                  : protocol::map::kSetDalamudHiddenLevel;
}

ZoneInDispatchPlan BuildZoneInDispatchPlan(const ZoneInPlan& plan)
{
    if (!plan.Succeeded())
    {
        return { ZoneInDispatchError::FailedZoneInPlan, {} };
    }

    ZoneInDispatchPlan dispatchPlan;
    // Two arrival recipes: the wipe-and-reload one (upfront DeleteAllActors,
    // _0xE2 0x10, no keep-list mass delete) whenever the client still holds the
    // destination geometry, and the plain keep-list one, which only completes on
    // a destination the client has to load fresh.
    const bool useWipeReloadRecipe =
        plan.kind == ZoneInKind::ContentTransfer ||
        (plan.kind == ZoneInKind::Transfer && plan.residentGeometry);

    if (plan.kind == ZoneInKind::ContentTransfer)
    {
        dispatchPlan.intents.push_back(
            makeIntent(ZoneInDispatchIntentKind::WorldMasterInstanceEntryTextPacket, plan));
    }

    if (plan.kind == ZoneInKind::Transfer || plan.kind == ZoneInKind::ContentTransfer)
    {
        if (useWipeReloadRecipe)
        {
            dispatchPlan.intents.push_back(
                makeIntent(ZoneInDispatchIntentKind::DeleteAllActorsPacket, plan));
        }

        const std::uint32_t zoneChangeState =
            useWipeReloadRecipe
                ? kContentTransferZoneChangeState
                : plan.zoneChangeState;
        dispatchPlan.intents.push_back(
            makeIntent(ZoneInDispatchIntentKind::Unknown0xE2Packet, plan, zoneChangeState));
    }

    addSendZoneInPackets(dispatchPlan.intents, plan);
    addPostZoneInSessionWork(dispatchPlan.intents, plan);

    if (plan.kind == ZoneInKind::Transfer && !plan.residentGeometry)
    {
        addTransferKeepListMassDelete(dispatchPlan.intents, plan);
    }

    if (plan.kind == ZoneInKind::Transfer && plan.residentGeometry &&
        plan.areaKind == ZoneAreaKind::PrivateArea)
    {
        dispatchPlan.intents.push_back(
            makeIntent(ZoneInDispatchIntentKind::WorldMasterInstanceEntryTextPacket, plan));
    }

    return dispatchPlan;
}

ZoneInDispatchPacketPlan BuildZoneInDispatchPackets(
    const std::vector<ZoneInDispatchIntent>& intents,
    const ZoneRegistry&                      zoneRegistry,
    const CharacterCore*                     character,
    const AchievementSummary*                achievementSummary,
    std::uint32_t                            currentUnixTimeUtc,
    const ZonePrivateAreaRegistry*           zonePrivateAreaRegistry,
    const PlayerInitSessionFacts&            facts)
{
    ZoneInDispatchPacketPlan packetPlan;

    for (const ZoneInDispatchIntent& intent : intents)
    {
        const ZoneDefinition* zone = zoneRegistry.GetZone(intent.zoneId);
        if (zone == nullptr)
        {
            failPacketPlan(packetPlan, ZoneInDispatchError::MissingZone);
            return packetPlan;
        }

        const ZonePrivateArea* privateArea = nullptr;
        if (zonePrivateAreaRegistry != nullptr && intent.privateArea.has_value())
        {
            privateArea = zonePrivateAreaRegistry->GetPrivateArea(
                intent.zoneId, *intent.privateArea, intent.privateAreaType);
        }

        if (intent.kind == ZoneInDispatchIntentKind::PlayerSpawnPackets)
        {
            if (!appendPlayerSpawnEntries(packetPlan, intent, *zone, character, achievementSummary))
            {
                return packetPlan;
            }

            continue;
        }

        if (intent.kind == ZoneInDispatchIntentKind::ItemPackagePackets)
        {
            if (!appendItemPackageEntries(packetPlan, intent, character))
            {
                return packetPlan;
            }

            continue;
        }

        if (intent.kind == ZoneInDispatchIntentKind::EquipmentUpdatePackets)
        {
            if (!appendEquipmentUpdateEntries(packetPlan, intent, character))
            {
                return packetPlan;
            }

            continue;
        }

        if (intent.kind == ZoneInDispatchIntentKind::PlayerInitPackets)
        {
            if (!appendPlayerInitEntries(
                    packetPlan, intent, character, currentUnixTimeUtc, facts))
            {
                return packetPlan;
            }

            continue;
        }

        if (intent.kind == ZoneInDispatchIntentKind::AreaMasterSpawnPackets)
        {
            SystemActorSpawnPlan areaMasterPlan =
                privateArea != nullptr
                    ? BuildAreaMasterSpawnPlan(*zone, *privateArea)
                    : BuildAreaMasterSpawnPlan(*zone);
            if (!appendSystemActorSpawnEntries(packetPlan, std::move(areaMasterPlan)))
            {
                return packetPlan;
            }

            continue;
        }

        if (intent.kind == ZoneInDispatchIntentKind::DebugActorSpawnPackets)
        {
            if (!appendSystemActorSpawnEntries(packetPlan, BuildDebugActorSpawnPlan()))
            {
                return packetPlan;
            }

            continue;
        }

        if (intent.kind == ZoneInDispatchIntentKind::WorldMasterSpawnPackets)
        {
            if (!appendSystemActorSpawnEntries(packetPlan, BuildWorldMasterSpawnPlan()))
            {
                return packetPlan;
            }

            continue;
        }

        std::optional<protocol::SubPacket> packet = buildPacketForIntent(intent, *zone, character, privateArea);
        if (packet.has_value())
        {
            packetPlan.clientSends.push_back(std::move(*packet));
            continue;
        }

        std::optional<ZoneInDispatchRuntimeAction> runtimeAction = makeRuntimeAction(intent);
        if (runtimeAction.has_value())
        {
            packetPlan.runtimeActions.push_back(*runtimeAction);
            continue;
        }

        switch (intent.kind)
        {
            case ZoneInDispatchIntentKind::DeleteAllActorsPacket:
            case ZoneInDispatchIntentKind::MassDeleteActorStartPacket:
            case ZoneInDispatchIntentKind::MassDeleteActorExemptChunkPacket:
            case ZoneInDispatchIntentKind::MassDeleteActorEndPacket:
            case ZoneInDispatchIntentKind::Unknown0xE2Packet:
            case ZoneInDispatchIntentKind::WorldMasterInstanceEntryTextPacket:
            case ZoneInDispatchIntentKind::SetControlStatePacket:
            case ZoneInDispatchIntentKind::QuestEnpcSetEventStatusPacket:
            case ZoneInDispatchIntentKind::QuestEnpcQuestGraphicPacket:
            case ZoneInDispatchIntentKind::SetActorIsZoningPacket:
            case ZoneInDispatchIntentKind::SetDalamudPacket:
            case ZoneInDispatchIntentKind::SetMusicPacket:
            case ZoneInDispatchIntentKind::SetWeatherPacket:
            case ZoneInDispatchIntentKind::SetMapPacket:
            case ZoneInDispatchIntentKind::InventoryBeginChangePacket:
            case ZoneInDispatchIntentKind::InventoryEndChangePacket:
                failPacketPlan(packetPlan, ZoneInDispatchError::PacketBuildFailed);
                return packetPlan;
            case ZoneInDispatchIntentKind::PlayerSpawnPackets:
            case ZoneInDispatchIntentKind::ItemPackagePackets:
            case ZoneInDispatchIntentKind::EquipmentUpdatePackets:
            case ZoneInDispatchIntentKind::PlayerInitPackets:
            case ZoneInDispatchIntentKind::AreaMasterSpawnPackets:
            case ZoneInDispatchIntentKind::DebugActorSpawnPackets:
            case ZoneInDispatchIntentKind::WorldMasterSpawnPackets:
            case ZoneInDispatchIntentKind::SendInstanceUpdate:
            case ZoneInDispatchIntentKind::SavePlayerPosition:
            case ZoneInDispatchIntentKind::ClearInstance:
            case ZoneInDispatchIntentKind::ForceInstanceUpdate:
            case ZoneInDispatchIntentKind::UnlockUpdates:
            case ZoneInDispatchIntentKind::CallLuaOnZoneIn:
            case ZoneInDispatchIntentKind::TransferKeepListMassDelete:
                packetPlan.deferredIntents.push_back(intent);
                break;
        }
    }

    return packetPlan;
}

} // namespace bahamut::map
