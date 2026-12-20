#include "map_runtime.h"

#include "battle/combat_status.h"
#include "battle/combo_presentation.h"
#include "data/enums/class_name.h"
#include "data/item_compatibility.h"
#include "data/starter_profiles.h"
#include "hash/murmur2.h"
#include "inventory/item_lookup.h"
#include "inventory/item_package.h"
#include "inventory/item_persistence.h"
#include "inventory/retainer_storage.h"
#include "lua/fishing_catalog.h"
#include "map_runtime_internal.h"
#include "map_runtime_inventory.h"
#include "map_runtime_movement.h"
#include "parameter_data.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/game/s2c/0x013d_set_display_name.h"
#include "protocol/game/s2c/0x0146_inventory_set_begin.h"
#include "protocol/game/s2c/0x0147_inventory_set_end.h"
#include "protocol/game/s2c/0x016d_inventory_begin_change.h"
#include "protocol/game/s2c/0x016e_inventory_end_change.h"
#include "protocol/game/s2c/0x01a4_set_current_job.h"
#include "protocol/game/s2c/inventory_remove.h"
#include "protocol/sub_packet.h"
#include "utils/charutils.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

using bahamut::data::StarterClassLoadout;
using bahamut::data::StarterLoadoutItem;
using runtime_detail::ActiveEquipmentCompatibleWithClassJob;
using runtime_detail::AppendClassChangedGameMessage;
using runtime_detail::AppendClassCommandProperties;
using runtime_detail::AppendEquipmentChange;
using runtime_detail::AppendEquipmentGameMessage;
using runtime_detail::AppendEventPacket;
using runtime_detail::BuildContextualCommandPacket;
using runtime_detail::BuildEquipmentAppearance;
using runtime_detail::BuildEquipmentChanges;
using runtime_detail::ClassIdForEquipmentMainSkill;
using runtime_detail::ClassIdForEquipmentSlot;
using runtime_detail::HasMapServerOpcode;
using runtime_detail::HasStarterArcherArrowsMarker;
using runtime_detail::IsCommonEquipmentSlot;
using runtime_detail::kCommonEquipmentClassId;
using runtime_detail::kItemEquippedTextId;
using runtime_detail::kItemRemovedTextId;
using runtime_detail::kStarterArcherArrowsVar;
using runtime_detail::kUnableToUnequipTextId;
using runtime_detail::kUndergarmentEquipSlot;
using runtime_detail::kUndershirtEquipSlot;
using runtime_detail::LoadEquipmentForClass;
using runtime_detail::LoadHotbarForClass;
using runtime_detail::LuaInventoryOperationActionName;
using runtime_detail::MakeLuaInventoryOperations;
using runtime_detail::PrepareClassHotbar;
using runtime_detail::RemoveShieldBlockedByMainHand;
using runtime_detail::SetEquipmentEntry;
using runtime_detail::ToEventRuntimeError;

[[nodiscard]] bool HasUsableSynthesisTool(
    const CharacterCore&  character,
    const IMapLuaRuntime* luaRuntime,
    std::uint16_t         toolSlot)
{
    const ClassId classId = character.parameters.mainSkill;
    if (luaRuntime == nullptr || toolSlot > 1 || classId < ClassId::Crp || classId > ClassId::Cul)
    {
        return false;
    }

    const auto equipped = std::find_if(
        character.activeEquipment.entries.begin(),
        character.activeEquipment.entries.end(),
        [toolSlot](const CharacterEquipmentEntry& entry)
        {
            return entry.equipSlot == toolSlot && entry.serverItemId != 0;
        });
    if (equipped == character.activeEquipment.entries.end())
    {
        return false;
    }

    const CharacterItemPackage* normalItems = nullptr;
    for (const CharacterItemPackage& itemPackage : character.itemPackages)
    {
        if (itemPackage.packageId == kCharacterItemPackageNormal)
        {
            normalItems = &itemPackage;
            break;
        }
    }
    if (normalItems == nullptr)
    {
        return false;
    }

    const auto owned = std::find_if(
        normalItems->items.begin(),
        normalItems->items.end(),
        [serverItemId = equipped->serverItemId](const CharacterInventoryItem& item)
        {
            return item.serverItemId == serverItemId;
        });
    if (owned == normalItems->items.end())
    {
        return false;
    }

    const std::optional<MapLuaItemEntry> item = luaRuntime->FindItemData(owned->itemId);
    if (!item.has_value() || item->mainSkill != static_cast<std::int32_t>(ClassIdValue(classId)) ||
        item->category != "Normal/ToolItem")
    {
        return false;
    }

    return owned->modifiers.has_value()
               ? owned->modifiers->durability > 0
               : item->durability > 0;
}

namespace runtime_detail
{

// Catalog 4100000-4109999 holds the shields; one worn to 0 durability blocks nothing.
[[nodiscard]] std::optional<EquippedShieldBlock> FindEquippedShield(
    const CharacterCore&  character,
    const IMapLuaRuntime* luaRuntime)
{
    constexpr std::uint16_t kOffHandSlot = 1;
    constexpr std::uint32_t kShieldFirst = 4100000U;
    constexpr std::uint32_t kShieldLast  = 4109999U;
    if (luaRuntime == nullptr)
    {
        return std::nullopt;
    }

    const auto equipped = std::find_if(
        character.activeEquipment.entries.begin(),
        character.activeEquipment.entries.end(),
        [](const CharacterEquipmentEntry& entry)
        {
            return entry.equipSlot == kOffHandSlot && entry.serverItemId != 0;
        });
    const CharacterItemPackage* normalItems =
        FindCharacterItemPackage(character, kCharacterItemPackageNormal);
    if (equipped == character.activeEquipment.entries.end() || normalItems == nullptr)
    {
        return std::nullopt;
    }

    const auto owned = std::find_if(
        normalItems->items.begin(),
        normalItems->items.end(),
        [serverItemId = equipped->serverItemId](const CharacterInventoryItem& item)
        {
            return item.serverItemId == serverItemId;
        });
    if (owned == normalItems->items.end() || owned->itemId < kShieldFirst || owned->itemId > kShieldLast)
    {
        return std::nullopt;
    }

    const std::optional<MapLuaItemEntry> item = luaRuntime->FindItemData(owned->itemId);
    if (!item.has_value() ||
        (owned->modifiers.has_value() && item->durability > 0 && owned->modifiers->durability == 0))
    {
        return std::nullopt;
    }

    return EquippedShieldBlock{ item->effectRate, item->effectMagnitude };
}

[[nodiscard]] std::int32_t EquippedOffhandToolKind(
    const CharacterCore&  character,
    const IMapLuaRuntime* luaRuntime)
{
    if (luaRuntime == nullptr)
    {
        return 0;
    }
    const auto equipped = std::find_if(
        character.activeEquipment.entries.begin(),
        character.activeEquipment.entries.end(),
        [](const CharacterEquipmentEntry& entry)
        {
            return entry.equipSlot == 1 && entry.serverItemId != 0;
        });
    if (equipped == character.activeEquipment.entries.end())
    {
        return 0;
    }
    const CharacterItemPackage* normal =
        FindCharacterItemPackage(character, kCharacterItemPackageNormal);
    const auto ownedIndex = FindNormalItemIndex(character, equipped->serverItemId);
    if (normal == nullptr || !ownedIndex.has_value())
    {
        return 0;
    }
    const CharacterInventoryItem& owned    = normal->items[*ownedIndex];
    const auto                    itemData = luaRuntime->FindItemData(owned.itemId);
    if (owned.quantity == 0 || !itemData.has_value() ||
        itemData->category != "Normal/ToolItem" ||
        itemData->mainSkill != static_cast<std::int32_t>(ClassIdValue(character.parameters.mainSkill)))
    {
        return 0;
    }
    return itemData->kind;
}

[[nodiscard]] bool IsFishingEnabled(
    const CharacterCore&  character,
    const IMapLuaRuntime* luaRuntime)
{
    const auto catalog = luaRuntime != nullptr ? luaRuntime->GetFishingCatalog() : nullptr;
    if (catalog == nullptr)
    {
        return false;
    }
    const std::uint32_t zoneId = character.EffectiveZoneId();
    return std::any_of(
        catalog->Areas().begin(), catalog->Areas().end(), [catalog, zoneId](const fishing::FishingArea& area)
        {
            return area.zoneId == zoneId &&
                   (catalog->IsAreaUsable(area, fishing::FishingMode::Rod) ||
                    catalog->IsAreaUsable(area, fishing::FishingMode::Spearfishing));
        });
}

[[nodiscard]] std::optional<protocol::SubPacket> BuildContextualCommandPacket(
    const CharacterCore&  character,
    const IMapLuaRuntime* luaRuntime)
{
    const auto values = ContextualCommandProperties(
        character.parameters.mainSkill,
        EquippedOffhandToolKind(character, luaRuntime),
        IsFishingEnabled(character, luaRuntime));
    return protocol::map::BuildSetActorPropertyValuesPacket(
        character.id, "charaWork/command", values);
}

[[nodiscard]] bool AppendClassCommandProperties(
    std::vector<protocol::SubPacket>& sends,
    const CharacterCore&              character,
    const IMapLuaRuntime*             luaRuntime,
    const CommandAcquisition&         acquisition)
{
    const auto contextualValues = ContextualCommandProperties(
        character.parameters.mainSkill,
        EquippedOffhandToolKind(character, luaRuntime),
        IsFishingEnabled(character, luaRuntime));
    std::vector<protocol::map::SetActorPropertyValue> starterValues = {
        protocol::map::MakeSetActorPropertyUInt32(
            hash::MurmurHash2("charaWork.command[12]"),
            SynthesizeStarterCommand(character.parameters.mainSkill))
    };
    starterValues.insert(starterValues.end(), contextualValues.begin(), contextualValues.end());
    auto starterPacket = protocol::map::BuildSetActorPropertyValuesPacket(
        character.id, "charaWork/command", starterValues);
    const auto layoutValues = AdditionalActionProperties(
        PrepareAdditionalActionLayout(character, acquisition));
    auto layoutPacket = protocol::map::BuildSetActorPropertyValuesPacket(
        character.id, "charaWork/command", layoutValues);
    if (!starterPacket.has_value() || !layoutPacket.has_value())
    {
        return false;
    }
    sends.push_back(std::move(*starterPacket));
    sends.push_back(std::move(*layoutPacket));
    return true;
}

[[nodiscard]] std::span<const StarterLoadoutItem> StarterRaceLoadout(
    std::uint8_t tribe)
{
    static constexpr std::array<StarterLoadoutItem, 2> kHyurMidlanderMale        = { { { 8040001, kUndershirtEquipSlot }, { 8060001, kUndergarmentEquipSlot } } };
    static constexpr std::array<StarterLoadoutItem, 2> kHyurMidlanderFemale      = { { { 8040002, kUndershirtEquipSlot }, { 8060002, kUndergarmentEquipSlot } } };
    static constexpr std::array<StarterLoadoutItem, 2> kHyurHighlanderMale       = { { { 8040003, kUndershirtEquipSlot }, { 8060003, kUndergarmentEquipSlot } } };
    static constexpr std::array<StarterLoadoutItem, 2> kElezenWildwoodMale       = { { { 8040004, kUndershirtEquipSlot }, { 8060004, kUndergarmentEquipSlot } } };
    static constexpr std::array<StarterLoadoutItem, 2> kElezenWildwoodFemale     = { { { 8040006, kUndershirtEquipSlot }, { 8060006, kUndergarmentEquipSlot } } };
    static constexpr std::array<StarterLoadoutItem, 2> kElezenDuskwightMale      = { { { 8040005, kUndershirtEquipSlot }, { 8060005, kUndergarmentEquipSlot } } };
    static constexpr std::array<StarterLoadoutItem, 2> kElezenDuskwightFemale    = { { { 8040007, kUndershirtEquipSlot }, { 8060007, kUndergarmentEquipSlot } } };
    static constexpr std::array<StarterLoadoutItem, 2> kLalafellPlainsfolkMale   = { { { 8040008, kUndershirtEquipSlot }, { 8060008, kUndergarmentEquipSlot } } };
    static constexpr std::array<StarterLoadoutItem, 2> kLalafellPlainsfolkFemale = { { { 8040010, kUndershirtEquipSlot }, { 8060010, kUndergarmentEquipSlot } } };
    static constexpr std::array<StarterLoadoutItem, 2> kLalafellDunesfolkMale    = { { { 8040009, kUndershirtEquipSlot }, { 8060009, kUndergarmentEquipSlot } } };
    static constexpr std::array<StarterLoadoutItem, 2> kLalafellDunesfolkFemale  = { { { 8040011, kUndershirtEquipSlot }, { 8060011, kUndergarmentEquipSlot } } };
    static constexpr std::array<StarterLoadoutItem, 2> kMiqoteSeeker             = { { { 8040012, kUndershirtEquipSlot }, { 8060012, kUndergarmentEquipSlot } } };
    static constexpr std::array<StarterLoadoutItem, 2> kMiqoteKeeper             = { { { 8040013, kUndershirtEquipSlot }, { 8060013, kUndergarmentEquipSlot } } };
    static constexpr std::array<StarterLoadoutItem, 2> kRoegadynSeaWolf          = { { { 8040014, kUndershirtEquipSlot }, { 8060014, kUndergarmentEquipSlot } } };
    static constexpr std::array<StarterLoadoutItem, 2> kRoegadynHellsguard       = { { { 8040015, kUndershirtEquipSlot }, { 8060015, kUndergarmentEquipSlot } } };

    switch (tribe)
    {
        case 1:
            return kHyurMidlanderMale;
        case 2:
            return kHyurMidlanderFemale;
        case 3:
            return kHyurHighlanderMale;
        case 4:
            return kElezenWildwoodMale;
        case 5:
            return kElezenWildwoodFemale;
        case 6:
            return kElezenDuskwightMale;
        case 7:
            return kElezenDuskwightFemale;
        case 8:
            return kLalafellPlainsfolkMale;
        case 9:
            return kLalafellPlainsfolkFemale;
        case 10:
            return kLalafellDunesfolkMale;
        case 11:
            return kLalafellDunesfolkFemale;
        case 12:
            return kMiqoteSeeker;
        case 13:
            return kMiqoteKeeper;
        case 14:
            return kRoegadynSeaWolf;
        case 15:
            return kRoegadynHellsguard;
        default:
            return {};
    }
}

[[nodiscard]] bool IsCommonEquipmentSlot(std::uint16_t equipSlot)
{
    return equipSlot == kUndershirtEquipSlot || equipSlot == kUndergarmentEquipSlot;
}

[[nodiscard]] std::optional<ClassId> ClassIdForEquipmentMainSkill(
    std::int32_t mainSkill)
{
    switch (static_cast<ClassId>(mainSkill))
    {
        case ClassId::Pug:
        case ClassId::Gla:
        case ClassId::Mrd:
        case ClassId::Arc:
        case ClassId::Lnc:
        case ClassId::Thm:
        case ClassId::Cnj:
        case ClassId::Crp:
        case ClassId::Bsm:
        case ClassId::Arm:
        case ClassId::Gsm:
        case ClassId::Ltw:
        case ClassId::Wvr:
        case ClassId::Alc:
        case ClassId::Cul:
        case ClassId::Min:
        case ClassId::Btn:
        case ClassId::Fsh:
            return static_cast<ClassId>(mainSkill);
        default:
            // Equip-category group 10 is the shield group, not a class/job.
            return std::nullopt;
    }
}

} // namespace runtime_detail

[[nodiscard]] bool IsItemCompatibleWithClassJob(
    const CharacterCore&   character,
    ClassId                classId,
    ClassId                jobId,
    const MapLuaItemEntry& item)
{
    if (item.levelType == 1)
    {
        const std::optional<std::uint16_t> level =
            character.classLevels.GetLevelForClassId(classId);
        if (!level.has_value() || item.equipmentLevel < 0 ||
            static_cast<std::int32_t>(*level) < item.equipmentLevel)
        {
            return false;
        }
    }

    // Shield group 10 carries no class; the compatibility cells below admit
    // its wearers, Conjury and Thaumaturgy included (retail item 4100106).
    if (item.mainSkill != 0 && item.mainSkill != 10)
    {
        const std::optional<ClassId> itemClass =
            ClassIdForEquipmentMainSkill(item.mainSkill);
        if (!itemClass.has_value() || *itemClass != classId)
        {
            return false;
        }
    }

    if (jobId != kNoClassId && !CharacterJobMatchesClass(classId, jobId))
    {
        return false;
    }

    // Retail compatibility cells use the active class or job skill id. A
    // zero cell and an unknown key are both ineligible.
    const std::uint8_t skillId = ClassIdValue<std::uint8_t>(jobId != kNoClassId ? jobId : classId);
    return IsItemCompatibilitySkillEligible(item.compatibility, skillId);
}

namespace runtime_detail
{

namespace
{

// Catalog equip point 37 holds every fist, axe, polearm and staff, 38 every
// bow; neither leaves a hand free for a shield.
[[nodiscard]] bool isTwoHandedMainHandItem(const MapLuaItemEntry& item)
{
    return item.equipPoint == 37 || item.equipPoint == 38;
}

} // namespace

[[nodiscard]] bool ActiveEquipmentCompatibleWithClassJob(
    const CharacterCore&  character,
    ClassId               classId,
    ClassId               jobId,
    const IMapLuaRuntime* luaRuntime)
{
    if (luaRuntime == nullptr)
    {
        return true;
    }

    bool twoHandedMainHand = false;
    bool offHandShield     = false;
    for (const CharacterEquipmentEntry& entry : character.activeEquipment.entries)
    {
        if (entry.itemId == 0)
        {
            continue;
        }

        const std::optional<MapLuaItemEntry> item =
            luaRuntime->FindItemData(entry.itemId);
        if (item.has_value() &&
            !IsItemCompatibleWithClassJob(character, classId, jobId, *item))
        {
            return false;
        }
        if (item.has_value())
        {
            twoHandedMainHand = twoHandedMainHand || (entry.equipSlot == 0U && isTwoHandedMainHandItem(*item));
            offHandShield     = offHandShield || (entry.equipSlot == 1U && item->mainSkill == 10);
        }
    }

    return !(twoHandedMainHand && offHandShield);
}

[[nodiscard]] std::optional<CharacterEquipmentEntry> RemoveShieldBlockedByMainHand(
    CharacterEquipment&   equipment,
    const IMapLuaRuntime& luaRuntime)
{
    const auto slotEntry = [&equipment](std::uint16_t equipSlot)
    {
        return std::ranges::find_if(
            equipment.entries,
            [equipSlot](const CharacterEquipmentEntry& entry)
            {
                return entry.equipSlot == equipSlot && entry.itemId != 0;
            });
    };
    const auto mainHand = slotEntry(0U);
    const auto offHand  = slotEntry(1U);
    if (mainHand == equipment.entries.end() || offHand == equipment.entries.end())
    {
        return std::nullopt;
    }

    const std::optional<MapLuaItemEntry> mainItem = luaRuntime.FindItemData(mainHand->itemId);
    const std::optional<MapLuaItemEntry> offItem  = luaRuntime.FindItemData(offHand->itemId);
    if (!mainItem.has_value() || !isTwoHandedMainHandItem(*mainItem) ||
        !offItem.has_value() || offItem->mainSkill != 10)
    {
        return std::nullopt;
    }

    CharacterEquipmentEntry removed = *offHand;
    equipment.entries.erase(offHand);
    return removed;
}

} // namespace runtime_detail

namespace
{

// The catalog reserves this id band for key items.
constexpr std::uint32_t kKeyItemIdBegin = 2000000U;
constexpr std::uint32_t kKeyItemIdEnd   = 3000000U;

} // namespace

[[nodiscard]] bool IsItemCompatibleWithEquipmentSlot(
    std::uint16_t          equipSlot,
    const MapLuaItemEntry& item)
{
    if (item.itemId == 0U)
    {
        return false;
    }

    // Catalog rows that are not equipment (consumables, key items) can never
    // become equipment. Synthetic rows used by focused runtime tests carry no
    // catalog backing and keep their narrow carve-out below.
    if (!item.isEquipment)
    {
        return equipSlot == 0U && item.mainSkill == 0 &&
               item.equipPoint == 0 && item.category.empty();
    }

    // Soul crystals and other key items live in the 2,000,000 range and
    // can never become equipment through a forged normal-item request.
    if (item.itemId >= kKeyItemIdBegin && item.itemId < kKeyItemIdEnd)
    {
        return false;
    }

    // Client equip points identify either one equipment slot or one of the
    // main/offhand category groups. Multi-slot graphics still use the item's
    // primary inventory slot.
    switch (item.equipPoint)
    {
        case 36:
        case 37:
        case 38:
        case 39:
            return equipSlot == 0U;
        case 2:
        case 40:
            return equipSlot == 1U;
        case 5:
            return equipSlot == 4U;
        case 6:
            return equipSlot == 5U;
        case 9:
            return equipSlot == 8U;
        case 10:
            return equipSlot == 9U;
        case 11:
        case 42:
        case 43:
            return equipSlot == 10U;
        case 12:
            return equipSlot == 11U;
        case 13:
        case 44:
            return equipSlot == 12U;
        case 14:
            return equipSlot == 13U;
        case 15:
            return equipSlot == 14U;
        case 16:
            return equipSlot == 15U;
        case 17:
            return equipSlot == 16U;
        case 45:
            return equipSlot == 19U;
        case 47:
            return equipSlot == 17U;
        case 49:
            return equipSlot == 21U || equipSlot == 22U;
        default:
            // Synthetic rows used by focused runtime tests carry no category
            // or equip point. Production catalog rows fail closed.
            return equipSlot == 0U && item.mainSkill == 0 &&
                   item.equipPoint == 0 && item.category.empty();
    }
}

namespace
{

struct EquipPointCoverage
{
    std::int32_t  equipPoint;
    std::uint64_t slotMask;
};

constexpr std::uint64_t equipSlotBit(std::uint16_t equipSlot)
{
    return std::uint64_t{ 1 } << equipSlot;
}

// Server slots (script slot minus one) from
// xivl-client-scripts:docs/equip-point-coverage-contract.md. Every other
// catalog point covers only its own slot, and points 37 to 40 keep the
// two-handed main hand rule, since slots 2 and 3 hold no item.
constexpr std::array kEquipPointCoverage = {
    EquipPointCoverage{ 42, equipSlotBit(8) | equipSlotBit(10) },
    EquipPointCoverage{ 43, equipSlotBit(10) | equipSlotBit(12) | equipSlotBit(13) | equipSlotBit(14) },
    EquipPointCoverage{ 44, equipSlotBit(12) | equipSlotBit(14) },
};

} // namespace

[[nodiscard]] std::uint64_t CoveredEquipmentSlotMask(const MapLuaItemEntry& item)
{
    const auto found = std::ranges::find(kEquipPointCoverage, item.equipPoint, &EquipPointCoverage::equipPoint);
    return found == kEquipPointCoverage.end() ? 0U : found->slotMask;
}

namespace runtime_detail
{

[[nodiscard]] std::uint16_t ClassIdForEquipmentSlot(
    const CharacterCore& character,
    std::uint16_t        equipSlot)
{
    return IsCommonEquipmentSlot(equipSlot)
               ? kCommonEquipmentClassId
               : static_cast<std::uint16_t>(character.parameters.mainSkill);
}

void SetEquipmentEntry(
    CharacterEquipment&        equipment,
    ClassId                    classId,
    std::uint16_t              equipSlot,
    std::uint64_t              serverItemId,
    std::uint32_t              itemId,
    std::optional<std::size_t> normalItemIndex)
{
    equipment.classId = classId;
    const auto found  = std::find_if(
        equipment.entries.begin(),
        equipment.entries.end(),
        [equipSlot](const CharacterEquipmentEntry& entry)
        {
            return entry.equipSlot == equipSlot;
        });

    CharacterEquipmentEntry entry;
    entry.equipSlot       = equipSlot;
    entry.serverItemId    = serverItemId;
    entry.itemId          = itemId;
    entry.normalItemIndex = normalItemIndex;
    if (found != equipment.entries.end())
    {
        *found = std::move(entry);
        return;
    }

    equipment.entries.push_back(std::move(entry));
    std::sort(
        equipment.entries.begin(),
        equipment.entries.end(),
        [](const CharacterEquipmentEntry& left, const CharacterEquipmentEntry& right)
        {
            return left.equipSlot < right.equipSlot;
        });
}

[[nodiscard]] std::vector<CharacterEquipmentEntry> BuildEquipmentChanges(
    const CharacterEquipment& previous,
    const CharacterEquipment& current)
{
    std::vector<CharacterEquipmentEntry> changes;
    for (std::uint16_t equipSlot = 0; equipSlot < kCharacterEquipmentCapacity; ++equipSlot)
    {
        const auto previousEntry = std::find_if(
            previous.entries.begin(),
            previous.entries.end(),
            [equipSlot](const CharacterEquipmentEntry& entry)
            {
                return entry.equipSlot == equipSlot;
            });
        const auto currentEntry = std::find_if(
            current.entries.begin(),
            current.entries.end(),
            [equipSlot](const CharacterEquipmentEntry& entry)
            {
                return entry.equipSlot == equipSlot;
            });
        if (currentEntry == current.entries.end())
        {
            if (previousEntry != previous.entries.end())
            {
                CharacterEquipmentEntry removed;
                removed.equipSlot = equipSlot;
                changes.push_back(std::move(removed));
            }
            continue;
        }
        if (previousEntry == previous.entries.end() ||
            previousEntry->serverItemId != currentEntry->serverItemId ||
            previousEntry->itemId != currentEntry->itemId)
        {
            changes.push_back(*currentEntry);
        }
    }
    return changes;
}

[[nodiscard]] std::optional<CharacterEquipment> LoadEquipmentForClass(
    const CharacterCore& character,
    ClassId              classId)
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(
        std::string(kGetCharacterEquipmentSql),
        character.id,
        ClassIdValue<std::uint8_t>(classId));
    if (rset == nullptr)
    {
        return std::nullopt;
    }

    const CharacterItemPackage* normalItems = nullptr;
    for (const CharacterItemPackage& itemPackage : character.itemPackages)
    {
        if (itemPackage.packageId == kCharacterItemPackageNormal)
        {
            normalItems = &itemPackage;
            break;
        }
    }
    CharacterEquipment equipment;
    equipment.classId = classId;
    while (rset->Next())
    {
        if (rset->IsNull("equip_slot") || rset->IsNull("item_instance_id"))
        {
            return std::nullopt;
        }
        const std::uint16_t equipSlot = rset->Get<std::uint16_t>("equip_slot");
        if (equipSlot >= kCharacterEquipmentCapacity)
        {
            return std::nullopt;
        }

        CharacterEquipmentEntry entry;
        entry.equipSlot    = equipSlot;
        entry.serverItemId = rset->Get<std::uint64_t>("item_instance_id");
        if (normalItems != nullptr)
        {
            for (std::size_t index = 0; index < normalItems->items.size(); ++index)
            {
                const CharacterInventoryItem& item = normalItems->items[index];
                if (item.serverItemId == entry.serverItemId)
                {
                    entry.itemId          = item.itemId;
                    entry.normalItemIndex = index;
                    break;
                }
            }
        }
        if (!entry.normalItemIndex.has_value())
        {
            continue;
        }
        equipment.entries.push_back(std::move(entry));
    }
    return equipment;
}

[[nodiscard]] std::optional<CharacterHotbar> LoadHotbarForClass(
    std::uint32_t characterId,
    ClassId       classId)
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(
        std::string(kGetCharacterHotbarSql),
        characterId,
        ClassIdValue<std::uint8_t>(classId));
    if (rset == nullptr)
    {
        return std::nullopt;
    }

    CharacterHotbar hotbar;
    hotbar.classId = classId;
    while (rset->Next())
    {
        if (rset->IsNull("hotbar_slot") || rset->IsNull("command_id") ||
            rset->IsNull("recast_time"))
        {
            return std::nullopt;
        }
        CharacterHotbarEntry entry;
        entry.hotbarSlot        = rset->Get<std::uint16_t>("hotbar_slot");
        const auto savedCommand = rset->Get<std::uint32_t>("command_id");
        // Saved rows may carry the client command prefix; entries hold the
        // low16 identity (PackedCommand re-adds the prefix), as login does.
        const auto savedPrefix = savedCommand & 0xFFFF0000U;
        if (savedPrefix != 0U && savedPrefix != kCharacterHotbarCommandPrefix)
        {
            return std::nullopt;
        }
        entry.commandId  = savedCommand & 0xFFFFU;
        entry.recastTime = rset->Get<std::uint32_t>("recast_time");
        if (entry.hotbarSlot >= kHotbarSlotCount || entry.commandId == 0U || IsUnknownAcquirableCommand(entry.commandId))
        {
            return std::nullopt;
        }
        hotbar.entries.push_back(entry);
    }
    return hotbar;
}

void ApplyItemGraphic(
    CharacterAppearance&   appearance,
    ClassId                classId,
    std::uint16_t          equipSlot,
    const MapLuaItemEntry& item)
{
    const std::uint32_t graphic = item.PackedGraphic();
    switch (equipSlot)
    {
        case 0:
            appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::MainHand)] = graphic;
            // An authored extra graphic is the off-hand model. Hand-to-hand weapons without
            // one are a right/left pair (the next weapon id); without the left fist the
            // client has no model for the off hand and T-poses.
            if (const std::uint32_t extra = item.PackedExtraGraphic(); extra != 0U)
            {
                appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::OffHand)] = extra;
            }
            else if (item.itemId >= 4020000U && item.itemId <= 4029999U && item.graphicWeaponId != 0U)
            {
                appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::OffHand)] =
                    PackItemGraphic(item.graphicWeaponId + 1U, item.graphicEquipmentId, item.graphicVariantId, 0U);
            }
            break;
        case 1:
            appearance.appearanceIds[static_cast<std::size_t>(
                classId == ClassId::Wvr || classId == ClassId::Gsm
                    ? CharacterAppearanceSlot::SpOffHand
                    : CharacterAppearanceSlot::OffHand)] = graphic;
            if (classId == ClassId::Alc)
            {
                // The mortar is drawn with its next model in the special off-hand slot as well
                // as the normal one.
                appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::SpOffHand)] =
                    PackItemGraphic(item.graphicWeaponId + 1U, item.graphicEquipmentId, item.graphicVariantId, 0U);
            }
            break;
        case 4:
            appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::Throwing)] = graphic;
            break;
        case 5:
            appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::Pack)] = graphic;
            break;
        case 6:
            appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::Pouch)] = graphic;
            break;
        case 8:
            appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::HeadGear)] = graphic;
            break;
        case 9:
        case 10:
            appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::BodyGear)] = graphic;
            break;
        case 11:
        case 12:
            appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::LegsGear)] = graphic;
            break;
        case 13:
            appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::HandsGear)] = graphic;
            break;
        case 14:
            appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::FeetGear)] = graphic;
            break;
        case 15:
            appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::WaistGear)] = graphic;
            break;
        case 16:
            appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::NeckGear)] = graphic;
            break;
        case 17:
            appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::LeftEar)]  = graphic;
            appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::RightEar)] = graphic;
            break;
        case 19:
            appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::RightWrist)] = graphic;
            appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::LeftWrist)]  = graphic;
            break;
        case 21:
            appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::RightRingFinger)] = graphic;
            break;
        case 22:
            appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::LeftRingFinger)] = graphic;
            break;
        default:
            break;
    }
}

[[nodiscard]] std::optional<CharacterAppearance> BuildEquipmentAppearance(
    CharacterAppearance       next,
    ClassId                   classId,
    const CharacterEquipment& equipment,
    const IMapLuaRuntime&     luaRuntime,
    bool                      requireItemData)
{
    for (std::size_t slot = static_cast<std::size_t>(CharacterAppearanceSlot::MainHand);
         slot <= static_cast<std::size_t>(CharacterAppearanceSlot::LeftIndexFinger);
         ++slot)
    {
        next.appearanceIds[slot] = 0;
    }

    const auto applySlot = [&](std::uint16_t equipSlot)
    {
        const auto found = std::find_if(
            equipment.entries.begin(),
            equipment.entries.end(),
            [equipSlot](const CharacterEquipmentEntry& entry)
            {
                return entry.equipSlot == equipSlot;
            });
        if (found == equipment.entries.end())
        {
            return true;
        }
        const std::optional<MapLuaItemEntry> item = luaRuntime.FindItemData(found->itemId);
        if (!item.has_value())
        {
            return !requireItemData;
        }
        ApplyItemGraphic(next, classId, equipSlot, *item);
        return true;
    };

    constexpr std::array<std::uint16_t, 18> kAppearanceEquipOrder = {
        9, 11, 0, 1, 4, 5, 6, 8, 10, 12, 13, 14, 15, 16, 17, 19, 21, 22
    };
    for (const std::uint16_t equipSlot : kAppearanceEquipOrder)
    {
        if (!applySlot(equipSlot))
        {
            return std::nullopt;
        }
    }

    const std::uint32_t bareExtremity = PackItemGraphic(0, 1, 0, 0);
    const bool          hasHands      = std::any_of(
        equipment.entries.begin(),
        equipment.entries.end(),
        [](const CharacterEquipmentEntry& entry)
        {
            return entry.equipSlot == 13;
        });
    const bool hasFeet = std::any_of(
        equipment.entries.begin(),
        equipment.entries.end(),
        [](const CharacterEquipmentEntry& entry)
        {
            return entry.equipSlot == 14;
        });
    if (!hasHands)
    {
        next.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::HandsGear)] =
            bareExtremity;
    }
    if (!hasFeet)
    {
        next.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::FeetGear)] =
            bareExtremity;
    }

    const std::size_t spMain = static_cast<std::size_t>(CharacterAppearanceSlot::SpMainHand);
    const std::size_t spOff  = static_cast<std::size_t>(CharacterAppearanceSlot::SpOffHand);
    switch (static_cast<ClassId>(classId))
    {
        case ClassId::Crp:
            next.appearanceIds[spMain] = PackItemGraphic(898, 4, 0, 0);
            next.appearanceIds[spOff]  = PackItemGraphic(898, 4, 0, 0);
            break;
        case ClassId::Bsm:
            next.appearanceIds[spMain] = PackItemGraphic(899, 1, 0, 0);
            next.appearanceIds[spOff]  = PackItemGraphic(899, 1, 0, 0);
            break;
        case ClassId::Arm:
            next.appearanceIds[spMain] = PackItemGraphic(899, 2, 0, 0);
            next.appearanceIds[spOff]  = PackItemGraphic(899, 2, 0, 0);
            break;
        case ClassId::Gsm:
            next.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::OffHand)] =
                PackItemGraphic(729, 1, 0, 0);
            next.appearanceIds[spMain] = PackItemGraphic(898, 1, 0, 0);
            break;
        case ClassId::Ltw:
            next.appearanceIds[spMain] = PackItemGraphic(898, 3, 0, 0);
            next.appearanceIds[spOff]  = PackItemGraphic(898, 3, 0, 0);
            break;
        case ClassId::Alc:
            next.appearanceIds[spMain] = PackItemGraphic(900, 1, 0, 0);
            break;
        case ClassId::Cul:
            next.appearanceIds[spMain] = PackItemGraphic(900, 2, 0, 0);
            next.appearanceIds[spOff]  = PackItemGraphic(898, 2, 0, 0);
            break;
        default:
            break;
    }
    return next;
}

[[nodiscard]] bool PersistedEquipmentAppearanceMatches(
    const CharacterAppearance& left,
    const CharacterAppearance& right)
{
    constexpr std::array<CharacterAppearanceSlot, 15> kPersistedSlots = {
        CharacterAppearanceSlot::MainHand,
        CharacterAppearanceSlot::OffHand,
        CharacterAppearanceSlot::HeadGear,
        CharacterAppearanceSlot::BodyGear,
        CharacterAppearanceSlot::HandsGear,
        CharacterAppearanceSlot::LegsGear,
        CharacterAppearanceSlot::FeetGear,
        CharacterAppearanceSlot::WaistGear,
        CharacterAppearanceSlot::NeckGear,
        CharacterAppearanceSlot::LeftWrist,
        CharacterAppearanceSlot::RightWrist,
        CharacterAppearanceSlot::LeftRingFinger,
        CharacterAppearanceSlot::RightRingFinger,
        CharacterAppearanceSlot::LeftEar,
        CharacterAppearanceSlot::RightEar,
    };
    return std::ranges::all_of(
        kPersistedSlots,
        [&left, &right](CharacterAppearanceSlot slot)
        {
            return left.GetId(slot) == right.GetId(slot);
        });
}

[[nodiscard]] bool AppendEquipmentChange(
    MapRuntimeResult&                                       result,
    const MapLuaRuntimeStatus&                              status,
    const CharacterCore&                                    character,
    std::span<const CharacterEquipmentEntry>                changedEntries,
    std::span<const protocol::map::InventoryItemPacketData> sourceItems)
{
    const CharacterItemPackage* normalItems = nullptr;
    for (const CharacterItemPackage& itemPackage : character.itemPackages)
    {
        if (itemPackage.packageId == kCharacterItemPackageNormal)
        {
            normalItems = &itemPackage;
            break;
        }
    }

    std::optional<protocol::SubPacket> begin =
        protocol::map::BuildInventoryBeginChangePacket(character.id);
    EquipmentUpdatePlan                plan = normalItems == nullptr
                                                  ? BuildEquipmentChangeUpdatePlan(character.id, changedEntries)
                                                  : BuildEquipmentChangeUpdatePlan(
                                                        character.id,
                                                        changedEntries,
                                                        *normalItems);
    std::optional<protocol::SubPacket> end =
        protocol::map::BuildInventoryEndChangePacket(character.id);
    std::optional<protocol::SubPacket> sourceSetBegin;
    std::optional<protocol::SubPacket> sourceItemPacket;
    std::optional<protocol::SubPacket> sourceSetEnd;
    if (!sourceItems.empty())
    {
        sourceSetBegin = protocol::map::BuildInventorySetBeginPacket(
            character.id,
            GetCharacterItemPackageCapacity(kCharacterItemPackageNormal).value(),
            kCharacterItemPackageNormal);
        sourceItemPacket = sourceItems.size() == 1
                               ? protocol::map::BuildInventoryListX01Packet(
                                     character.id,
                                     sourceItems.front())
                               : protocol::map::BuildInventoryListX08Packet(
                                     character.id,
                                     sourceItems);
        sourceSetEnd     = protocol::map::BuildInventorySetEndPacket(character.id);
    }
    const bool hasSourceUpdate = !sourceItems.empty();
    if (!begin.has_value() || !plan.Succeeded() || !end.has_value() ||
        (hasSourceUpdate &&
         (!sourceSetBegin.has_value() || !sourceItemPacket.has_value() ||
          !sourceSetEnd.has_value())))
    {
        SetLuaActionFailure(result, status, "PlayerChangeEquipment");
        return false;
    }
    result.clientSends.push_back(std::move(*begin));
    if (hasSourceUpdate)
    {
        result.clientSends.push_back(std::move(*sourceSetBegin));
        result.clientSends.push_back(std::move(*sourceItemPacket));
    }
    for (EquipmentUpdateEntry& entry : plan.entries)
    {
        result.clientSends.push_back(std::move(*entry.packet));
    }
    if (hasSourceUpdate)
    {
        result.clientSends.push_back(std::move(*sourceSetEnd));
    }
    result.clientSends.push_back(std::move(*end));
    return true;
}

inline constexpr std::uint16_t kClassChangedTextId = 30103;

[[nodiscard]] bool AppendEquipmentGameMessage(
    MapRuntime&                runtime,
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    std::uint32_t              characterId,
    std::uint16_t              textId,
    std::uint16_t              equipSlot,
    std::uint32_t              itemId,
    std::uint8_t               quality)
{
    std::array<MapLuaRuntimeActionArgument, 6> arguments{};
    const std::array<std::uint32_t, 6>         values = {
        static_cast<std::uint32_t>(equipSlot) + 1U,
        itemId,
        quality,
        0U,
        0U,
        1U
    };
    for (std::size_t index = 0; index < arguments.size(); ++index)
    {
        arguments[index].type        = MapLuaRuntimeActionArgumentType::Number;
        arguments[index].numberValue = static_cast<double>(values[index]);
    }
    const std::optional<std::vector<std::uint8_t>> encodedParams =
        EncodeLuaRuntimeActionParams(arguments);
    if (!encodedParams.has_value())
    {
        return FailLuaAction(result, status, "PlayerChangeEquipment");
    }
    return AppendLuaActionResult(
        result,
        status,
        runtime.SendGameMessageWithActor(
            status.sessionId,
            kWorldMasterActorId,
            characterId,
            kWorldMasterActorId,
            textId,
            protocol::map::kMessageTypeSystem,
            *encodedParams),
        "PlayerChangeEquipment");
}

[[nodiscard]] bool AppendClassChangedGameMessage(
    MapRuntime&                runtime,
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    std::uint32_t              characterId,
    ClassId                    classId)
{
    if (auto* session = runtime.Sessions().FindSessionByCharacterId(characterId))
    {
        ClearNativeCombo(runtime, *session, result.clientSends);
    }
    std::array<MapLuaRuntimeActionArgument, 4> arguments{};
    arguments[0].type        = MapLuaRuntimeActionArgumentType::Number;
    arguments[0].numberValue = 0.0;
    arguments[1].type        = MapLuaRuntimeActionArgumentType::Number;
    arguments[1].numberValue = 0.0;
    arguments[2].type        = MapLuaRuntimeActionArgumentType::ActorId;
    arguments[2].actorId     = characterId;
    arguments[3].type        = MapLuaRuntimeActionArgumentType::Number;
    arguments[3].numberValue = static_cast<double>(classId);
    const std::optional<std::vector<std::uint8_t>> encodedParams =
        EncodeLuaRuntimeActionParams(arguments);
    if (!encodedParams.has_value())
    {
        return FailLuaAction(result, status, "PlayerChangeEquipment");
    }
    return AppendLuaActionResult(
        result,
        status,
        runtime.SendGameMessageWithActor(
            status.sessionId,
            kWorldMasterActorId,
            characterId,
            kWorldMasterActorId,
            kClassChangedTextId,
            protocol::map::kMessageTypeSystem,
            *encodedParams),
        "PlayerChangeEquipment");
}

[[nodiscard]] EventRuntimeError ToEventRuntimeError(InventoryOperationError error)
{
    switch (error)
    {
        case InventoryOperationError::None:
            return EventRuntimeError::None;
        case InventoryOperationError::MissingItemPackage:
        case InventoryOperationError::UnknownPackage:
            return EventRuntimeError::MissingItemPackage;
        case InventoryOperationError::InvalidQuality:
        case InventoryOperationError::InvalidOperation:
        case InventoryOperationError::InvalidRepairTarget:
        case InventoryOperationError::StaleRepairTarget:
        case InventoryOperationError::PacketBuildFailed:
            return EventRuntimeError::PacketBuildFailed;
        case InventoryOperationError::InsufficientResource:
            return EventRuntimeError::PacketBuildFailed;
        case InventoryOperationError::Full:
            return EventRuntimeError::InventoryFull;
        case InventoryOperationError::AlreadyHasUnique:
            return EventRuntimeError::AlreadyHasUnique;
    }

    return EventRuntimeError::PacketBuildFailed;
}

[[nodiscard]] bool IsLuaInventoryOperationAction(const MapLuaRuntimeAction& action)
{
    switch (action.kind)
    {
        case MapLuaRuntimeActionKind::ItemPackageAddItem:
        case MapLuaRuntimeActionKind::ItemPackageAddItems:
        case MapLuaRuntimeActionKind::ItemPackageRemoveItem:
        case MapLuaRuntimeActionKind::ItemPackageRemoveItemAtSlot:
            return true;
        default:
            return false;
    }
}

[[nodiscard]] std::string_view LuaInventoryOperationActionName(
    std::span<const MapLuaRuntimeAction> actions)
{
    if (actions.size() != 1)
    {
        return "ItemPackageOperations";
    }

    switch (actions.front().kind)
    {
        case MapLuaRuntimeActionKind::ItemPackageAddItem:
            return "ItemPackageAddItem";
        case MapLuaRuntimeActionKind::ItemPackageAddItems:
            return "ItemPackageAddItems";
        case MapLuaRuntimeActionKind::ItemPackageRemoveItem:
            return "ItemPackageRemoveItem";
        case MapLuaRuntimeActionKind::ItemPackageRemoveItemAtSlot:
            return "ItemPackageRemoveItemAtSlot";
        case MapLuaRuntimeActionKind::ItemPackageRepairItem:
            return "ItemPackageRepairItem";
        case MapLuaRuntimeActionKind::ItemPackageRepairItemNpc:
            return "ItemPackageRepairItemNpc";
        default:
            return "ItemPackageOperations";
    }
}

[[nodiscard]] InventoryOperation MakeInventoryOperation(
    const MapLuaRuntimeAction& action)
{
    InventoryOperation operation;
    operation.packageId   = action.itemPackageId;
    operation.itemId      = action.itemId;
    operation.quantity    = action.quantity;
    operation.quality     = action.quality;
    operation.slot        = action.inventorySlot;
    operation.maxStack    = action.maxStack;
    operation.isRare      = action.isRare;
    operation.isExclusive = action.isExclusive;

    switch (action.kind)
    {
        case MapLuaRuntimeActionKind::ItemPackageAddItem:
            operation.kind = InventoryOperationKind::AddItem;
            break;
        case MapLuaRuntimeActionKind::ItemPackageRemoveItem:
            operation.kind = InventoryOperationKind::RemoveItem;
            break;
        case MapLuaRuntimeActionKind::ItemPackageRemoveItemAtSlot:
            operation.kind = InventoryOperationKind::RemoveItemAtSlot;
            break;
        default:
            break;
    }

    return operation;
}

[[nodiscard]] std::vector<InventoryOperation> MakeLuaInventoryOperations(
    std::span<const MapLuaRuntimeAction> actions,
    const IMapLuaRuntime*                luaRuntime)
{
    std::vector<InventoryOperation> operations;
    operations.reserve(actions.size());
    for (const MapLuaRuntimeAction& action : actions)
    {
        if (action.kind != MapLuaRuntimeActionKind::ItemPackageAddItems)
        {
            InventoryOperation operation = MakeInventoryOperation(action);
            if (action.kind == MapLuaRuntimeActionKind::ItemPackageAddItem && luaRuntime != nullptr)
            {
                if (std::optional<MapLuaItemEntry> item = luaRuntime->FindItemData(action.itemId))
                {
                    operation.maxStack    = item->maxStack;
                    operation.isRare      = item->isRare;
                    operation.isExclusive = item->isExclusive;
                    if (item->durability > 0)
                    {
                        CharacterItemModifiers modifiers;
                        modifiers.durability = item->durability;
                        operation.modifiers  = modifiers;
                    }
                }
            }
            operations.push_back(operation);
            continue;
        }

        for (std::size_t itemIndex = 0; itemIndex < action.batchItemIds.size(); ++itemIndex)
        {
            InventoryOperation operation;
            operation.kind      = InventoryOperationKind::AddItem;
            operation.packageId = action.itemPackageId;
            operation.itemId    = action.batchItemIds[itemIndex];
            operation.quantity  = itemIndex < action.batchQuantities.size() ? action.batchQuantities[itemIndex] : 1;
            operation.quality   = itemIndex < action.batchQualities.size() ? action.batchQualities[itemIndex] : 1;
            if (luaRuntime != nullptr)
            {
                if (std::optional<MapLuaItemEntry> item = luaRuntime->FindItemData(operation.itemId))
                {
                    operation.maxStack    = item->maxStack;
                    operation.isRare      = item->isRare;
                    operation.isExclusive = item->isExclusive;
                    if (item->durability > 0)
                    {
                        CharacterItemModifiers modifiers;
                        modifiers.durability = item->durability;
                        operation.modifiers  = modifiers;
                    }
                }
            }
            operations.push_back(operation);
        }
    }

    return operations;
}

} // namespace runtime_detail

[[nodiscard]] EventRuntimeResult ApplyInventoryOperationsWithPersistence(
    MapSessionContainer&                sessions,
    MapSession&                         session,
    std::uint32_t                       actorId,
    std::span<const InventoryOperation> operations)
{
    const NormalInventoryOwner owner(session);
    CharacterCore              copy = *session.character;

    InventoryOperationResult transaction =
        ApplyInventoryOperations(copy, actorId, operations);
    EventRuntimeResult result;
    if (!transaction.Succeeded())
    {
        result.error = ToEventRuntimeError(transaction.error);
        return result;
    }

    if (session.synthesisTransaction && !session.synthesisTransaction->transaction.PreservesClaims(copy))
    {
        result.error = EventRuntimeError::InvalidArgument;
        return result;
    }
    if (transaction.stateChanges.empty())
    {
        result.clientSends = std::move(transaction.clientSends);
        return result;
    }

    const CharacterTransactionResult saved = RunCharacterTransaction(
        owner.characterId,
        [&]()
        {
            return WriteItemChangesInCurrentTransaction(owner.characterId, transaction.stateChanges);
        });
    MapSession* live = owner.Find(sessions);
    if (live == nullptr)
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return result;
    }
    if (saved.outcome != InventorySaveResult::Saved)
    {
        if (saved.outcome == InventorySaveResult::Unknown)
        {
            RequireInventoryReload(*live, copy);
        }
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = saved.save.error;
        return result;
    }

    // Copy-assign so callers holding package references across the save keep valid addresses.
    ApplyAirshipInventory(*live->character, copy, 0);
    result.clientSends = std::move(transaction.clientSends);
    return result;
}

namespace runtime_detail
{

[[nodiscard]] bool IsStarterOpeningZone(const CharacterCore& character)
{
    const std::uint32_t zoneId = character.EffectiveZoneId();
    return (character.initialTown == 1 && zoneId == 193) || (character.initialTown == 2 && zoneId == 166) || (character.initialTown == 3 && zoneId == 184);
}

// Slots that a worn multi-slot piece covers. Starter reload treats them as
// filled instead of equipping starter gear underneath the piece.
[[nodiscard]] std::uint64_t WornCoveredSlotMask(
    const CharacterCore&  character,
    const IMapLuaRuntime* luaRuntime)
{
    std::uint64_t mask = 0U;
    if (luaRuntime == nullptr)
    {
        return mask;
    }
    for (const CharacterEquipmentEntry& entry : character.activeEquipment.entries)
    {
        const std::optional<MapLuaItemEntry> worn =
            entry.itemId != 0U ? luaRuntime->FindItemData(entry.itemId) : std::nullopt;
        if (worn.has_value())
        {
            mask |= CoveredEquipmentSlotMask(*worn);
        }
    }
    return mask;
}

[[nodiscard]] bool MissingStarterEquipmentSlot(
    const CharacterCore&                character,
    std::span<const StarterLoadoutItem> loadout,
    const IMapLuaRuntime*               luaRuntime)
{
    const std::uint64_t covered = WornCoveredSlotMask(character, luaRuntime);
    for (const StarterLoadoutItem& item : loadout)
    {
        // PACK can be empty after ammunition consumption.
        if (item.equipSlot == 5 || (covered >> item.equipSlot & 1U) != 0U)
        {
            continue;
        }
        const auto found = std::find_if(
            character.activeEquipment.entries.begin(),
            character.activeEquipment.entries.end(),
            [&item](const CharacterEquipmentEntry& entry)
            {
                return entry.equipSlot == item.equipSlot;
            });
        if (found == character.activeEquipment.entries.end())
        {
            return true;
        }
    }

    return false;
}

[[nodiscard]] EventRuntimeResult EnsureStarterLoadoutItem(
    CharacterCore&            character,
    std::uint32_t             actorId,
    const StarterLoadoutItem& loadoutItem,
    const IMapLuaRuntime*     luaRuntime,
    std::size_t&              slot,
    std::vector<ItemChange>&  saveChanges)
{
    EventRuntimeResult    result;
    CharacterItemPackage* normalPackage =
        FindCharacterItemPackage(character, kCharacterItemPackageNormal);
    if (normalPackage == nullptr)
    {
        result.error = EventRuntimeError::MissingItemPackage;
        return result;
    }

    std::optional<std::size_t> existingSlot =
        FindItemSlot(*normalPackage, loadoutItem.itemId);
    if (existingSlot.has_value())
    {
        slot = *existingSlot;
        return result;
    }

    InventoryOperation operation;
    operation.kind      = InventoryOperationKind::AddItem;
    operation.packageId = kCharacterItemPackageNormal;
    operation.itemId    = loadoutItem.itemId;
    operation.quantity  = loadoutItem.quantity;
    operation.quality   = 1;
    if (luaRuntime != nullptr)
    {
        if (const std::optional<MapLuaItemEntry> item =
                luaRuntime->FindItemData(loadoutItem.itemId))
        {
            operation.maxStack    = item->maxStack;
            operation.isRare      = item->isRare;
            operation.isExclusive = item->isExclusive;
            if (item->durability > 0)
            {
                CharacterItemModifiers modifiers;
                modifiers.durability = item->durability;
                operation.modifiers  = modifiers;
            }
        }
    }
    InventoryOperationResult added =
        ApplyInventoryOperations(
            character,
            actorId,
            std::span<const InventoryOperation>(&operation, 1));
    if (!added.Succeeded())
    {
        result.error = ToEventRuntimeError(added.error);
        return result;
    }
    saveChanges.insert(saveChanges.end(), added.stateChanges.begin(), added.stateChanges.end());

    normalPackage = FindCharacterItemPackage(character, kCharacterItemPackageNormal);
    if (normalPackage == nullptr)
    {
        result.error = EventRuntimeError::MissingItemPackage;
        return result;
    }

    existingSlot = FindItemSlot(*normalPackage, loadoutItem.itemId);
    if (!existingSlot.has_value())
    {
        result.error = EventRuntimeError::PacketBuildFailed;
        return result;
    }

    slot = *existingSlot;
    return result;
}

[[nodiscard]] EventRuntimeResult ApplyStarterLoadoutReload(
    CharacterCore&        character,
    std::uint32_t         actorId,
    const IMapLuaRuntime* luaRuntime,
    bool                  inventoryReady,
    InventorySaveResult&  resultCode)
{
    EventRuntimeResult result;
    const bool         needsArrowMarker = character.parameters.mainSkill == ClassId::Arc &&
                                          !HasStarterArcherArrowsMarker(character);
    const CharacterVar arrowMarker{ std::string(kStarterArcherArrowsVar), 1, 0 };
    if (character.playTime != 0 && needsArrowMarker &&
        !MissingStarterEquipmentSlot(character, StarterClassLoadout(ClassIdValue<std::uint16_t>(character.parameters.mainSkill)), luaRuntime) &&
        !MissingStarterEquipmentSlot(character, StarterRaceLoadout(character.tribe), luaRuntime))
    {
        // A lost save reply here needs no hold: no items are written, the marker's
        // readers need playTime == 0, and the next SessionBegin reloads saved rows.
        const CharacterSaveResult saved = SetCharacterVar(character.id, arrowMarker.name, arrowMarker.value, arrowMarker.expiry);
        if (!saved.Succeeded())
        {
            result.error                    = EventRuntimeError::CharacterRepositoryFailed;
            result.characterRepositoryError = saved.error;
            return result;
        }
        std::erase_if(character.vars, [](const CharacterVar& var)
                      {
                          return var.name == kStarterArcherArrowsVar;
                      });
        character.vars.push_back(arrowMarker);
        return result;
    }
    if (character.playTime == 0 || !IsStarterOpeningZone(character) || character.parameters.mainSkillLevel > 1)
    {
        return result;
    }

    const std::span<const StarterLoadoutItem> classLoadout =
        StarterClassLoadout(ClassIdValue<std::uint16_t>(character.parameters.mainSkill));
    const std::span<const StarterLoadoutItem> raceLoadout =
        StarterRaceLoadout(character.tribe);
    if (classLoadout.empty() || raceLoadout.empty() ||
        (!MissingStarterEquipmentSlot(character, classLoadout, luaRuntime) &&
         !MissingStarterEquipmentSlot(character, raceLoadout, luaRuntime)))
    {
        return result;
    }

    if (!inventoryReady)
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return result;
    }
    CharacterCore           copy = character;
    std::vector<ItemChange> saveChanges;
    const std::uint64_t     coveredSlots = WornCoveredSlotMask(copy, luaRuntime);
    const auto              prepareItem  = [&](const StarterLoadoutItem& loadoutItem) -> bool
    {
        if ((coveredSlots >> loadoutItem.equipSlot & 1U) != 0U)
        {
            return true;
        }
        const auto equipped = std::find_if(
            copy.activeEquipment.entries.begin(), copy.activeEquipment.entries.end(), [&loadoutItem](const CharacterEquipmentEntry& entry)
            {
                return entry.equipSlot == loadoutItem.equipSlot && entry.serverItemId != 0;
            });
        if (equipped != copy.activeEquipment.entries.end())
        {
            return true;
        }
        std::size_t slot = 0;
        result           = EnsureStarterLoadoutItem(
            copy, actorId, loadoutItem, luaRuntime, slot, saveChanges);
        if (!result.Succeeded())
        {
            return false;
        }
        const CharacterItemPackage* normal =
            FindCharacterItemPackage(copy, kCharacterItemPackageNormal);
        if (normal == nullptr || slot >= normal->items.size())
        {
            result.error = EventRuntimeError::MissingItemPackage;
            return false;
        }
        const CharacterInventoryItem& item = normal->items[slot];
        ItemChange                    equip;
        equip.kind      = ItemChangeKind::EquipItem;
        equip.packageId = ClassIdForEquipmentSlot(copy, loadoutItem.equipSlot);
        equip.slot      = loadoutItem.equipSlot;
        equip.item      = item;
        saveChanges.push_back(equip);
        SetEquipmentEntry(copy.activeEquipment, copy.parameters.mainSkill, loadoutItem.equipSlot, item.serverItemId, item.itemId, slot);
        return true;
    };
    for (const auto loadout : { classLoadout, raceLoadout })
    {
        for (const StarterLoadoutItem& item : loadout)
        {
            if (item.equipSlot == 5 && !needsArrowMarker)
            {
                continue;
            }
            if (!prepareItem(item))
            {
                return result;
            }
        }
    }
    RefreshEquipmentItemReferences(copy);
    if (luaRuntime != nullptr)
    {
        copy.appearance = BuildEquipmentAppearance(
                              copy.appearance, copy.parameters.mainSkill, copy.activeEquipment, *luaRuntime, false)
                              .value();
    }
    const CharacterTransactionResult saved = SaveItemChangesWithLoadout(
        character.id, saveChanges, copy.appearance, needsArrowMarker ? &arrowMarker : nullptr);
    resultCode = saved.outcome;
    if (!saved.save.Succeeded())
    {
        if (resultCode == InventorySaveResult::Unknown)
        {
            // The caller holds the session. The grant may be saved, so a retry
            // must not reuse the ids the copy generated.
            character.nextGeneratedServerItemIdFloor = std::max(
                character.nextGeneratedServerItemIdFloor, copy.nextGeneratedServerItemIdFloor);
        }
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = saved.save.error;
        return result;
    }
    if (needsArrowMarker)
    {
        std::erase_if(copy.vars, [](const CharacterVar& var)
                      {
                          return var.name == kStarterArcherArrowsVar;
                      });
        copy.vars.push_back(arrowMarker);
    }
    character = std::move(copy);
    return result;
}

} // namespace runtime_detail

bool AirshipInventoryReady(const MapSession& session)
{
    return session.airshipInventoryStatus == AirshipInventoryStatus::Current && !session.armoireHold && !session.normalLootInventoryUnknown && !session.resourceMedicineInventoryUnknown && !session.materiaConversionInventoryUnknown && !session.synthesisReloadPending && !session.guildleveRewardReloadPending && !session.craftingFacilityReloadPending && !session.guildleveItemReloadPending && !session.foodReloadPending && !session.foodUseSaving && !session.bazaarPurchaseSaving && !session.questOutcomeReload && !session.questOutcomeSaving;
}

std::vector<protocol::SubPacket> ReconcileRetainerTransfer(MapSession& session)
{
    std::vector<protocol::SubPacket> published;
    if (!session.pendingRetainerTransfer || !session.character.has_value())
    {
        return published;
    }
    RetainerTransferTransaction& retainerTransaction = *session.pendingRetainerTransfer;
    static_cast<void>(SaveRetainerTransfer(retainerTransaction));
    if (retainerTransaction.resultCode == InventorySaveResult::Unknown)
    {
        return published;
    }
    if (retainerTransaction.resultCode == InventorySaveResult::Saved)
    {
        RetainerStorage held;
        held.retainerId = retainerTransaction.retainerId;
        held.itemPackages.push_back(retainerTransaction.retainerBefore);
        ApplyRetainerTransfer(*session.character, held, retainerTransaction);
        // The retainer view goes only to the binding the transaction was made for:
        // the actor id is reused by later summons, which show another retainer.
        const bool                                      sameBinding = session.currentSpawnedRetainer.has_value() &&
                                                                      session.currentSpawnedRetainer->retainerId == retainerTransaction.retainerId &&
                                                                      session.currentSpawnedRetainer->actorId == session.pendingRetainerTransferActorId;
        std::optional<std::vector<protocol::SubPacket>> sends       = BuildRetainerTransferPackets(*session.character, sameBinding ? session.pendingRetainerTransferActorId : 0U, retainerTransaction);
        if (sends.has_value())
        {
            published = std::move(*sends);
        }
        else
        {
            ShowWarningFmt("retainer transfer saved for character {} but its package update could not be built", retainerTransaction.characterId);
        }
    }
    session.pendingRetainerTransfer.reset();
    session.pendingRetainerTransferActorId = 0;
    session.airshipInventoryStatus         = AirshipInventoryStatus::Current;
    return published;
}

void RequireInventoryReload(MapSession& live, const CharacterCore& pending)
{
    // A lost save reply is not a rollback; reload applies the saved rows.
    live.character->nextGeneratedServerItemIdFloor = std::max(
        live.character->nextGeneratedServerItemIdFloor, pending.nextGeneratedServerItemIdFloor);
    live.airshipInventoryStatus = AirshipInventoryStatus::CacheResyncRequired;
}

void MapRuntime::TickInventoryReload()
{
    const OperationScope operation(*this);
    for (const std::uint32_t sessionId : sessions_.SessionIds())
    {
        Movement().ReconcileAirshipTravelTransaction(sessionId);
        MapSession* session = sessions_.GetSession(sessionId);
        if (session && session->freshAirshipReloadStatus &&
            (session->airshipPendingHeld || session->incomingZoneAdmissionReloadPending) &&
            !Movement().inFlightSessionBegins_.contains(sessionId))
        {
            auto resumed = Movement().RecoverFreshAirshipLogin(sessionId);
            if (resumed.error == MapRuntimeError::None)
            {
                AppendPendingSessionSends(sessionId, std::move(resumed.clientSends), resumed.scope);
                QueuePendingBackendSends(sessionId, resumed);

                QueueZoneInSendsForSession(resumed, sessionId);
            }
            session = sessions_.GetSession(sessionId);
        }
        if (session && session->incomingZoneAdmissionReloadPending && !session->airshipPendingHeld &&
            !session->freshAirshipReloadStatus &&
            !Movement().inFlightSessionBegins_.contains(sessionId))
        {
            auto                         resumed = ProcessSessionBegin({ sessionId, session->isLogin, session->character->activeLinkshellCrest, session->worldRegistrationGeneration, session->incomingZoneRequestContext, session->incomingZoneRequestId, session->admissionStatus, session->incomingSourceAdmissionStatus }, session->ipcScope);
            const QueuedZoneRequestScope resumedRequests(*this, resumed);
            if (resumed.error == MapRuntimeError::None)
            {
                AppendPendingSessionSends(sessionId, std::move(resumed.clientSends), resumed.scope);
                QueuePendingBackendSends(sessionId, resumed);

                QueueZoneInSendsForSession(resumed, sessionId);
            }
            else
            {
                for (const auto& message : resumed.backendSends)
                {
                    if (const auto* request = std::get_if<bahamut::ipc::WorldRequestZoneChange>(&message))
                    {
                        Movement().DiscardQueuedZoneChangeRequest(*request);
                    }
                }
            }
            session = sessions_.GetSession(sessionId);
        }
        if (session != nullptr && session->playerTitleSelectionHeld)
        {
            AppendPendingSessionSends(sessionId, RecoverHeldPlayerTitleSelection(*session));
        }
        if (session != nullptr && session->pendingRetainerTransfer)
        {
            AppendPendingSessionSends(sessionId, ReconcileRetainerTransfer(*session));
            continue;
        }
        if (session == nullptr || !session->character ||
            session->airshipInventoryStatus != AirshipInventoryStatus::CacheResyncRequired)
        {
            continue;
        }
        // A failed fenced read keeps the hold; the next update retries it.
        AirshipRepositoryResult recovered = Movement().EnsureAirshipRecovered(sessionId);
        AppendPendingSessionSends(sessionId, std::move(recovered.clientSends));
    }
    // A marker outlives its session only until the next update.
    for (auto held = chocoboIssuanceRecoveries_.begin(); held != chocoboIssuanceRecoveries_.end();)
    {
        const MapSession* live = sessions_.FindSessionByCharacterId(held->first);
        held                   = live == nullptr || live->registrationGeneration != held->second
                                     ? chocoboIssuanceRecoveries_.erase(held)
                                     : std::next(held);
    }
    for (auto held = grandCompanyPromotionRecoveries_.begin(); held != grandCompanyPromotionRecoveries_.end();)
    {
        const MapSession* live = sessions_.FindSessionByCharacterId(held->first);
        held                   = live == nullptr || live->registrationGeneration != held->second
                                     ? grandCompanyPromotionRecoveries_.erase(held)
                                     : std::next(held);
    }
}

namespace
{

constexpr std::uint64_t slotBit(std::uint16_t equipSlot)
{
    return std::uint64_t{ 1 } << equipSlot;
}

// Saves one equipment change in a character transaction and returns the error
// to report, or nullopt once it saved and `session` still owns the
// character. A lost save reply holds the live set for reload; a class
// change is not held because reload does not restore class, job or hotbar.
[[nodiscard]] std::optional<CharacterRepositoryError> saveEquipmentChangeForSession(
    MapSessionContainer&            sessions,
    MapSession*&                    session,
    const CharacterEquipmentChange& change,
    const CharacterCore&            pending)
{
    const NormalInventoryOwner       owner(*session);
    const CharacterTransactionResult saved = RunCharacterTransaction(
        change.characterId,
        [&]()
        {
            return SaveEquipmentChangeInCurrentTransaction(change);
        });
    session = owner.Find(sessions);
    if (saved.outcome == InventorySaveResult::Saved)
    {
        return session != nullptr ? std::nullopt : std::optional(CharacterRepositoryError::TransactionFailed);
    }
    if (saved.outcome == InventorySaveResult::Unknown && session != nullptr && !change.changesClass)
    {
        RequireInventoryReload(*session, pending);
    }
    return saved.save.error == CharacterRepositoryError::None ? CharacterRepositoryError::TransactionFailed
                                                              : saved.save.error;
}

// An equipped item stays in its bag slot, so removing a worn entry needs no
// bag room. Takes out every worn entry that shares a slot with an incoming
// piece, in either direction: the incoming piece covers its slot, or it sits
// in a slot a worn piece covers.
[[nodiscard]] std::vector<CharacterEquipmentEntry> removeCoverageConflicts(
    CharacterEquipment&            equipment,
    std::span<const std::uint16_t> incomingSlots,
    const IMapLuaRuntime&          luaRuntime)
{
    std::uint64_t incomingSlotMask    = 0U;
    std::uint64_t incomingCoveredMask = 0U;
    for (const CharacterEquipmentEntry& entry : equipment.entries)
    {
        if (entry.itemId == 0U || std::ranges::find(incomingSlots, entry.equipSlot) == incomingSlots.end())
        {
            continue;
        }
        incomingSlotMask |= slotBit(entry.equipSlot);
        const std::optional<MapLuaItemEntry> item = luaRuntime.FindItemData(entry.itemId);
        if (item.has_value())
        {
            incomingCoveredMask |= CoveredEquipmentSlotMask(*item);
        }
    }

    std::vector<CharacterEquipmentEntry> removed;
    std::erase_if(
        equipment.entries,
        [&](const CharacterEquipmentEntry& entry)
        {
            if (entry.itemId == 0U || std::ranges::find(incomingSlots, entry.equipSlot) != incomingSlots.end())
            {
                return false;
            }
            bool conflicts = (incomingCoveredMask & slotBit(entry.equipSlot)) != 0U;
            if (!conflicts)
            {
                const std::optional<MapLuaItemEntry> worn = luaRuntime.FindItemData(entry.itemId);
                conflicts                                 = worn.has_value() && (CoveredEquipmentSlotMask(*worn) & incomingSlotMask) != 0U;
            }
            if (conflicts)
            {
                removed.push_back(entry);
            }
            return conflicts;
        });
    return removed;
}

// Takes out every worn entry whose slot another worn piece covers, so the
// covering piece wins in a set that predates the coverage rule.
[[nodiscard]] std::vector<CharacterEquipmentEntry> removeCoveredPieces(
    CharacterEquipment&   equipment,
    const IMapLuaRuntime& luaRuntime)
{
    std::vector<std::uint64_t> coverage;
    for (const CharacterEquipmentEntry& entry : equipment.entries)
    {
        const std::optional<MapLuaItemEntry> worn =
            entry.itemId != 0U ? luaRuntime.FindItemData(entry.itemId) : std::nullopt;
        // A piece never covers its own slot for this purpose.
        coverage.push_back(worn.has_value() ? CoveredEquipmentSlotMask(*worn) & ~slotBit(entry.equipSlot) : 0U);
    }
    std::uint64_t covered = 0U;
    for (const std::uint64_t mask : coverage)
    {
        covered |= mask;
    }

    std::vector<CharacterEquipmentEntry> removed;
    std::erase_if(
        equipment.entries,
        [&](const CharacterEquipmentEntry& entry)
        {
            const bool isCovered = entry.itemId != 0U && (covered & slotBit(entry.equipSlot)) != 0U;
            if (isCovered)
            {
                removed.push_back(entry);
            }
            return isCovered;
        });
    return removed;
}

} // namespace

EventRuntimeResult MapRuntimeInventory::InventoryBeginChange(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    bool          clearItemPackage)
{
    EventRuntimeResult result;
    MapSession*        session = MapRuntime::ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildInventoryBeginChangePacket(actorId, clearItemPackage);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeInventory::InventoryRemoveSlots(
    std::uint32_t                  sessionId,
    std::uint32_t                  actorId,
    std::span<const std::uint16_t> slots)
{
    EventRuntimeResult result;
    MapSession*        session = MapRuntime::ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    if (slots.empty())
    {
        return result;
    }

    std::optional<protocol::SubPacket> begin =
        protocol::map::BuildInventoryBeginChangePacket(actorId);
    if (!AppendEventPacket(result, std::move(begin)))
    {
        return result;
    }

    std::size_t offset = 0;
    while (offset < slots.size())
    {
        std::optional<protocol::SubPacket> packet;
        const std::size_t                  remaining = slots.size() - offset;
        if (remaining >= protocol::map::kInventoryRemoveX64Capacity)
        {
            packet = protocol::map::BuildInventoryRemoveX64Packet(actorId, slots, offset);
            offset += protocol::map::kInventoryRemoveX64Capacity;
        }
        else if (remaining >= protocol::map::kInventoryRemoveX32Capacity)
        {
            packet = protocol::map::BuildInventoryRemoveX32Packet(actorId, slots, offset);
            offset += protocol::map::kInventoryRemoveX32Capacity;
        }
        else if (remaining >= protocol::map::kInventoryRemoveX16Capacity)
        {
            packet = protocol::map::BuildInventoryRemoveX16Packet(actorId, slots, offset);
            offset += protocol::map::kInventoryRemoveX16Capacity;
        }
        else if (remaining > 1)
        {
            packet = protocol::map::BuildInventoryRemoveX08Packet(actorId, slots, offset);
            offset += std::min(remaining, protocol::map::kInventoryRemoveX08Capacity);
        }
        else
        {
            packet = protocol::map::BuildInventoryRemoveX01Packet(actorId, slots[offset]);
            ++offset;
        }

        if (!AppendEventPacket(result, std::move(packet)))
        {
            return result;
        }
    }

    std::optional<protocol::SubPacket> end =
        protocol::map::BuildInventoryEndChangePacket(actorId);
    AppendEventPacket(result, std::move(end));
    return result;
}

EventRuntimeResult MapRuntimeInventory::InventoryEndChange(
    std::uint32_t sessionId,
    std::uint32_t actorId)
{
    EventRuntimeResult result;
    MapSession*        session = MapRuntime::ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildInventoryEndChangePacket(actorId);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeInventory::ItemPackageRemoveItemAtSlot(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint16_t packageId,
    std::uint16_t slot,
    std::uint32_t quantity)
{
    EventRuntimeResult result;
    MapSession*        session = MapRuntime::ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }
    if (!AirshipInventoryReady(*session))
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return result;
    }

    InventoryOperation operation;
    operation.kind      = InventoryOperationKind::RemoveItemAtSlot;
    operation.packageId = packageId;
    operation.quantity  = quantity;
    operation.slot      = slot;
    return ApplyInventoryOperationsWithPersistence(
        runtime_.sessions_,
        *session,
        actorId,
        std::span<const InventoryOperation>(&operation, 1));
}

EventRuntimeResult MapRuntimeInventory::ItemPackageRemoveItem(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint16_t packageId,
    std::uint32_t itemId,
    std::uint32_t quantity,
    std::uint16_t quality)
{
    EventRuntimeResult result;
    MapSession*        session = MapRuntime::ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }
    if (!AirshipInventoryReady(*session))
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return result;
    }

    InventoryOperation operation;
    operation.kind      = InventoryOperationKind::RemoveItem;
    operation.packageId = packageId;
    operation.itemId    = itemId;
    operation.quantity  = quantity;
    operation.quality   = quality;
    return ApplyInventoryOperationsWithPersistence(
        runtime_.sessions_,
        *session,
        actorId,
        std::span<const InventoryOperation>(&operation, 1));
}

EventRuntimeResult MapRuntimeInventory::ItemPackageAddItem(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint16_t packageId,
    std::uint32_t itemId,
    std::uint32_t quantity,
    std::uint16_t quality)
{
    EventRuntimeResult result;
    MapSession*        session = MapRuntime::ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }
    if (!AirshipInventoryReady(*session))
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return result;
    }

    InventoryOperation operation;
    operation.kind      = InventoryOperationKind::AddItem;
    operation.packageId = packageId;
    operation.itemId    = itemId;
    operation.quantity  = quantity;
    operation.quality   = quality;
    if (runtime_.luaRuntime_ != nullptr)
    {
        if (const auto item = runtime_.luaRuntime_->FindItemData(itemId))
        {
            operation.maxStack = item->maxStack;
            if (item->durability > 0)
            {
                CharacterItemModifiers modifiers;
                modifiers.durability = item->durability;
                operation.modifiers  = modifiers;
            }
        }
    }
    return ApplyInventoryOperationsWithPersistence(
        runtime_.sessions_,
        *session,
        actorId,
        std::span<const InventoryOperation>(&operation, 1));
}

EventRuntimeResult MapRuntimeInventory::ItemPackagePurchaseItem(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint16_t packageId,
    std::uint32_t itemId,
    std::uint32_t quantity,
    std::uint16_t quality,
    std::uint32_t currencyItemId,
    std::uint32_t price)
{
    EventRuntimeResult result;
    MapSession*        session = MapRuntime::ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }
    if (!AirshipInventoryReady(*session))
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return result;
    }

    InventoryOperation item;
    item.kind      = InventoryOperationKind::AddItem;
    item.packageId = packageId;
    item.itemId    = itemId;
    item.quantity  = quantity;
    item.quality   = quality;
    if (runtime_.luaRuntime_ != nullptr)
    {
        if (const std::optional<MapLuaItemEntry> catalog = runtime_.luaRuntime_->FindItemData(itemId))
        {
            item.maxStack    = catalog->maxStack;
            item.isRare      = catalog->isRare;
            item.isExclusive = catalog->isExclusive;
            if (catalog->durability > 0)
            {
                CharacterItemModifiers modifiers;
                modifiers.durability = catalog->durability;
                item.modifiers       = modifiers;
            }
        }
    }

    CharacterCore            copy = *session->character;
    InventoryOperationResult pending =
        ApplyShopPurchaseTransaction(copy, actorId, item, currencyItemId, price);
    if (!pending.Succeeded())
    {
        result.error = ToEventRuntimeError(pending.error);
        return result;
    }
    if (session->synthesisTransaction && !session->synthesisTransaction->transaction.PreservesClaims(copy))
    {
        result.error = EventRuntimeError::InvalidArgument;
        return result;
    }
    if (!pending.Changed())
    {
        return result;
    }

    const NormalInventoryOwner       owner(*session);
    const CharacterTransactionResult saved = RunCharacterTransaction(
        copy.id,
        [&]()
        {
            return WriteItemChangesInCurrentTransaction(copy.id, pending.stateChanges);
        });
    session = owner.Find(runtime_.sessions_);
    if (session == nullptr)
    {
        result.error = EventRuntimeError::InvalidArgument;
        return result;
    }
    if (saved.outcome == InventorySaveResult::Saved)
    {
        ApplyAirshipInventory(*session->character, copy, 0);
        result.clientSends = std::move(pending.clientSends);
        return result;
    }
    // A lost save reply is not a rollback. Live state keeps the old rows and
    // TickInventoryReload applies whichever outcome was saved.
    if (saved.outcome == InventorySaveResult::Unknown)
    {
        RequireInventoryReload(*session, copy);
    }
    result.error                    = EventRuntimeError::CharacterRepositoryFailed;
    result.characterRepositoryError = saved.save.error == CharacterRepositoryError::None
                                          ? CharacterRepositoryError::TransactionFailed
                                          : saved.save.error;
    return result;
}

EventRuntimeResult MapRuntimeInventory::EquipmentSet(
    std::uint32_t                  sessionId,
    std::uint32_t                  actorId,
    std::span<const std::uint16_t> equipmentSlots,
    std::span<const std::uint16_t> sourceSlots,
    std::uint16_t                  sourcePackageId)
{
    EventRuntimeResult result;
    MapSession*        session = MapRuntime::ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }
    if (session->tonicMedicineRaisePending)
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return result;
    }
    if (!AirshipInventoryReady(*session))
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return result;
    }

    if (runtime_.luaRuntime_ == nullptr ||
        sourcePackageId != kCharacterItemPackageNormal ||
        equipmentSlots.size() != sourceSlots.size())
    {
        result.error = EventRuntimeError::InvalidArgument;
        return result;
    }

    CharacterItemPackage* itemPackage =
        FindCharacterItemPackage(*session->character, sourcePackageId);
    if (itemPackage == nullptr)
    {
        result.error = EventRuntimeError::InvalidArgument;
        return result;
    }

    std::vector<MapLuaItemEntry> requestedData;
    for (std::size_t index = 0; index < equipmentSlots.size(); ++index)
    {
        const std::uint16_t equipSlot  = equipmentSlots[index];
        const std::uint16_t sourceSlot = sourceSlots[index];
        if (equipSlot >= kCharacterEquipmentCapacity || sourceSlot >= itemPackage->items.size())
        {
            result.error = EventRuntimeError::InvalidArgument;
            return result;
        }

        const CharacterInventoryItem& item = itemPackage->items[sourceSlot];
        if (item.serverItemId == 0)
        {
            result.error = EventRuntimeError::InvalidArgument;
            return result;
        }
        const std::optional<MapLuaItemEntry> itemData =
            runtime_.luaRuntime_->FindItemData(item.itemId);
        const std::optional<ClassId> itemClass =
            ClassIdForEquipmentMainSkill(
                itemData.has_value() ? itemData->mainSkill : 0);
        if (!itemData.has_value() ||
            !IsItemCompatibleWithEquipmentSlot(equipSlot, *itemData) ||
            (equipSlot == 0U && itemData->mainSkill > 0 &&
             (!itemClass.has_value() ||
              *itemClass != session->character->parameters.mainSkill)) ||
            !IsItemCompatibleWithClassJob(
                *session->character,
                session->character->parameters.mainSkill,
                session->character->currentJob,
                *itemData))
        {
            result.error = EventRuntimeError::InvalidArgument;
            return result;
        }
        requestedData.push_back(*itemData);
    }

    // A set piece sitting in a slot another set piece covers stays in the bag.
    std::vector<bool> applied(equipmentSlots.size(), true);
    for (std::size_t index = 0; index < equipmentSlots.size(); ++index)
    {
        for (std::size_t other = 0; other < equipmentSlots.size(); ++other)
        {
            if (equipmentSlots[other] != equipmentSlots[index] &&
                (CoveredEquipmentSlotMask(requestedData[other]) & slotBit(equipmentSlots[index])) != 0U)
            {
                applied[index] = false;
            }
        }
    }
    std::vector<std::uint16_t> appliedSlots;
    for (std::size_t index = 0; index < equipmentSlots.size(); ++index)
    {
        if (applied[index])
        {
            appliedSlots.push_back(equipmentSlots[index]);
        }
    }

    CharacterCore refreshedCharacter = *session->character;
    RefreshEquipmentItemReferences(refreshedCharacter);
    CharacterEquipment nextEquipment = std::move(refreshedCharacter.activeEquipment);
    for (std::size_t index = 0; index < equipmentSlots.size(); ++index)
    {
        if (!applied[index])
        {
            continue;
        }
        const std::uint16_t           equipSlot  = equipmentSlots[index];
        const std::uint16_t           sourceSlot = sourceSlots[index];
        const CharacterInventoryItem& item       = itemPackage->items[sourceSlot];

        SetEquipmentEntry(
            nextEquipment,
            session->character->parameters.mainSkill,
            equipSlot,
            item.serverItemId,
            item.itemId,
            FindNormalItemIndex(*session->character, item.serverItemId));
    }
    // A request that does not name the shield hand reconciles a two-handed
    // main hand with a worn shield instead of failing the set check below.
    std::optional<CharacterEquipmentEntry> clearedShield;
    if (std::ranges::find(equipmentSlots, std::uint16_t{ 1 }) == equipmentSlots.end())
    {
        clearedShield = RemoveShieldBlockedByMainHand(nextEquipment, *runtime_.luaRuntime_);
    }
    std::vector<CharacterEquipmentEntry> removedEntries =
        removeCoverageConflicts(nextEquipment, appliedSlots, *runtime_.luaRuntime_);
    if (clearedShield.has_value())
    {
        removedEntries.insert(removedEntries.begin(), *clearedShield);
    }

    CharacterCore nextCharacter   = *session->character;
    nextCharacter.activeEquipment = nextEquipment;
    if (session->synthesisTransaction && !session->synthesisTransaction->transaction.PreservesClaims(nextCharacter))
    {
        result.error = EventRuntimeError::InvalidArgument;
        return result;
    }
    if (!ActiveEquipmentCompatibleWithClassJob(
            nextCharacter,
            session->character->parameters.mainSkill,
            session->character->currentJob,
            runtime_.luaRuntime_))
    {
        result.error = EventRuntimeError::InvalidArgument;
        return result;
    }

    std::optional<CharacterAppearance> nextAppearance = BuildEquipmentAppearance(
        session->character->appearance,
        session->character->parameters.mainSkill,
        nextEquipment,
        *runtime_.luaRuntime_);
    if (!nextAppearance.has_value())
    {
        result.error = EventRuntimeError::PacketBuildFailed;
        return result;
    }

    if (!runtime_.RecalculateCharacterStats(nextCharacter))
    {
        result.error = EventRuntimeError::InvalidArgument;
        return result;
    }

    std::vector<ItemChange> equips;
    for (std::size_t index = 0; index < equipmentSlots.size(); ++index)
    {
        if (!applied[index])
        {
            continue;
        }
        const std::uint16_t           equipSlot = equipmentSlots[index];
        const CharacterInventoryItem& item      = itemPackage->items[sourceSlots[index]];

        ItemChange equip;
        equip.kind              = ItemChangeKind::EquipItem;
        equip.packageId         = ClassIdForEquipmentSlot(*session->character, equipSlot);
        equip.slot              = equipSlot;
        equip.item.serverItemId = item.serverItemId;
        equips.push_back(equip);
    }

    // The cleared slots, if any, and the appearance share the equip rows' transaction.
    CharacterEquipmentChange clear;
    clear.characterId = session->character->id;
    clear.appearance  = *nextAppearance;
    if (!removedEntries.empty())
    {
        clear.classId   = ClassIdForEquipmentSlot(*session->character, removedEntries.front().equipSlot);
        clear.equipSlot = removedEntries.front().equipSlot;
        for (std::size_t index = 1; index < removedEntries.size(); ++index)
        {
            clear.shedSlots.push_back(
                { removedEntries[index].equipSlot,
                  ClassIdForEquipmentSlot(*session->character, removedEntries[index].equipSlot) });
        }
    }

    const NormalInventoryOwner       owner(*session);
    const CharacterTransactionResult saved = RunCharacterTransaction(
        clear.characterId,
        [&]()
        {
            CharacterSaveResult written = WriteItemChangesInCurrentTransaction(clear.characterId, equips);
            if (!written.Succeeded())
            {
                return written;
            }
            CharacterSaveResult tail = removedEntries.empty()
                                           ? SaveCharacterEquipmentAppearance(clear.characterId, clear.appearance)
                                           : SaveEquipmentChangeInCurrentTransaction(clear);
            tail.rowsAffected += written.rowsAffected;
            return tail;
        });
    session = owner.Find(runtime_.sessions_);
    if (session == nullptr)
    {
        result.error = EventRuntimeError::InvalidArgument;
        return result;
    }
    if (saved.outcome != InventorySaveResult::Saved)
    {
        // A lost save reply is not a rollback. Live state keeps the old set and
        // TickInventoryReload applies whichever outcome was saved.
        if (saved.outcome == InventorySaveResult::Unknown)
        {
            RequireInventoryReload(*session, nextCharacter);
        }
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = saved.save.error == CharacterRepositoryError::None
                                              ? CharacterRepositoryError::TransactionFailed
                                              : saved.save.error;
        return result;
    }

    session->character->activeEquipment          = std::move(nextEquipment);
    session->character->appearance               = std::move(*nextAppearance);
    session->character->parameters               = nextCharacter.parameters;
    session->character->battleTemp               = nextCharacter.battleTemp;
    session->character->foodBonuses              = nextCharacter.foodBonuses;
    session->character->attributeMedicineBonuses = nextCharacter.attributeMedicineBonuses;
    CopyPlayerParametersToBattleEntity(session->character->parameters, *session);

    return result;
}

bool MapRuntimeInventory::ApplyLuaStarterLoadoutActions(
    MapRuntimeResult&                    result,
    const MapLuaRuntimeStatus&           status,
    std::span<const MapLuaRuntimeAction> actions)
{
    if (runtime_.outerGenericVars_)
    {
        SetLuaActionFailure(result, status, "native inventory transaction refused inside owning Warp");
        return false;
    }
    MapSession* session = runtime_.sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value() || runtime_.luaRuntime_ == nullptr)
    {
        SetLuaActionFailure(result, status, "starter loadout unavailable");
        return false;
    }
    const bool writesInventory = std::any_of(actions.begin(), actions.end(), [](const auto& action)
                                             {
                                                 return action.kind != MapLuaRuntimeActionKind::PlayerSetVar;
                                             });
    if (writesInventory && !AirshipInventoryReady(*session))
    {
        SetLuaActionFailure(result, status, "airship inventory outcome unknown");
        return false;
    }
    CharacterCore                    copy = *session->character;
    std::vector<ItemChange>          saves;
    std::optional<CharacterVar>      completionMarker;
    std::vector<protocol::SubPacket> sends;
    for (const MapLuaRuntimeAction& action : actions)
    {
        if (action.actorId != 0 && action.actorId != copy.id)
        {
            SetLuaActionFailure(result, status, "starter loadout actor mismatch");
            return false;
        }
        if (action.kind == MapLuaRuntimeActionKind::PlayerSetVar)
        {
            if (copy.parameters.mainSkill != ClassId::Arc)
            {
                SetLuaActionFailure(result, status, "starter completion marker invalid");
                return false;
            }
            completionMarker = CharacterVar{ action.varName, action.varValue, action.varExpiry };
            continue;
        }
        if (action.kind != MapLuaRuntimeActionKind::EquipmentSet)
        {
            if (action.itemPackageId != kCharacterItemPackageNormal)
            {
                SetLuaActionFailure(result, status, "starter loadout package mismatch");
                return false;
            }
            const auto operations = MakeLuaInventoryOperations(
                std::span<const MapLuaRuntimeAction>(&action, 1), runtime_.luaRuntime_);
            InventoryOperationResult pending =
                ApplyInventoryOperations(copy, copy.id, operations);
            if (!pending.Succeeded())
            {
                SetLuaActionFailure(result, status, "starter inventory preparation failed");
                return false;
            }
            saves.insert(saves.end(), pending.stateChanges.begin(), pending.stateChanges.end());
            sends.insert(sends.end(), std::make_move_iterator(pending.clientSends.begin()), std::make_move_iterator(pending.clientSends.end()));
            continue;
        }
        const CharacterItemPackage* normal =
            FindCharacterItemPackage(copy, kCharacterItemPackageNormal);
        if (normal == nullptr || action.sourceItemPackageId != kCharacterItemPackageNormal ||
            action.equipmentSlots.size() != action.equipmentSourceSlots.size())
        {
            SetLuaActionFailure(result, status, "starter equipment source mismatch");
            return false;
        }
        for (std::size_t index = 0; index < action.equipmentSlots.size(); ++index)
        {
            const std::uint16_t slot   = action.equipmentSlots[index];
            const std::uint16_t source = action.equipmentSourceSlots[index];
            if (slot >= kCharacterEquipmentCapacity || source >= normal->items.size())
            {
                SetLuaActionFailure(result, status, "starter equipment slot invalid");
                return false;
            }
            const CharacterInventoryItem& item = normal->items[source];
            const auto                    data = runtime_.luaRuntime_->FindItemData(item.itemId);
            if (item.serverItemId == 0 || item.quantity == 0 || !data.has_value() ||
                !IsItemCompatibleWithEquipmentSlot(slot, *data) ||
                !IsItemCompatibleWithClassJob(copy, copy.parameters.mainSkill, copy.currentJob, *data))
            {
                SetLuaActionFailure(result, status, "starter equipment item ineligible");
                return false;
            }
            ItemChange equip;
            equip.kind      = ItemChangeKind::EquipItem;
            equip.packageId = ClassIdForEquipmentSlot(copy, slot);
            equip.slot      = slot;
            equip.item      = item;
            saves.push_back(equip);
            SetEquipmentEntry(copy.activeEquipment, copy.parameters.mainSkill, slot, item.serverItemId, item.itemId, source);
        }
    }
    if (copy.parameters.mainSkill == ClassId::Arc &&
        !HasStarterArcherArrowsMarker(copy) && !completionMarker.has_value())
    {
        SetLuaActionFailure(result, status, "starter arrow grant incomplete");
        return false;
    }
    const auto appearance = BuildEquipmentAppearance(copy.appearance,
                                                     copy.parameters.mainSkill,
                                                     copy.activeEquipment,
                                                     *runtime_.luaRuntime_);
    if (!appearance.has_value() || !runtime_.RecalculateCharacterStats(copy))
    {
        SetLuaActionFailure(result, status, "starter equipment projection failed");
        return false;
    }
    copy.appearance = *appearance;
    if (session->synthesisTransaction && !session->synthesisTransaction->transaction.PreservesClaims(copy))
    {
        SetLuaActionFailure(result, status, "starter loadout conflicts with synthesis");
        return false;
    }
    const CharacterTransactionResult saved = SaveItemChangesWithLoadout(
        copy.id, saves, copy.appearance, completionMarker ? &*completionMarker : nullptr);
    if (!saved.save.Succeeded())
    {
        if (saved.outcome == InventorySaveResult::Unknown)
        {
            // A lost save reply may have granted the loadout. Keep the old
            // inventory and hold until TickInventoryReload applies the rows.
            session->character->nextGeneratedServerItemIdFloor = std::max(
                session->character->nextGeneratedServerItemIdFloor, copy.nextGeneratedServerItemIdFloor);
            session->airshipInventoryStatus = AirshipInventoryStatus::CacheResyncRequired;
        }
        result.characterRepositoryError = saved.save.error;
        SetLuaActionFailure(result, status, "starter loadout save failed");
        return false;
    }
    if (completionMarker.has_value())
    {
        std::erase_if(copy.vars, [](const CharacterVar& var)
                      {
                          return var.name == kStarterArcherArrowsVar;
                      });
        copy.vars.push_back(*completionMarker);
    }
    *session->character = std::move(copy);
    if (completionMarker)
    {
        runtime_.RecordNativeVarWrite(*session, completionMarker->name);
    }
    CopyPlayerParametersToBattleEntity(session->character->parameters, *session);
    result.clientSends.insert(result.clientSends.end(),
                              std::make_move_iterator(sends.begin()),
                              std::make_move_iterator(sends.end()));
    return true;
}

bool MapRuntimeInventory::ApplyLuaInventoryOperationActions(
    MapRuntimeResult&                    result,
    const MapLuaRuntimeStatus&           status,
    std::span<const MapLuaRuntimeAction> actions)
{
    if (runtime_.outerGenericVars_)
    {
        SetLuaActionFailure(result, status, "native inventory transaction refused inside owning Warp");
        return false;
    }
    EventRuntimeResult actionResult;
    MapSession*        session = runtime_.sessions_.GetSession(status.sessionId);
    if (session == nullptr)
    {
        actionResult.error = EventRuntimeError::MissingSession;
        return AppendLuaActionResult(
            result,
            status,
            std::move(actionResult),
            LuaInventoryOperationActionName(actions));
    }

    if (!session->character.has_value())
    {
        actionResult.error = EventRuntimeError::MissingCharacter;
        return AppendLuaActionResult(
            result,
            status,
            std::move(actionResult),
            LuaInventoryOperationActionName(actions));
    }

    if (status.characterId == 0)
    {
        actionResult.error = EventRuntimeError::MissingEventTarget;
        return AppendLuaActionResult(
            result,
            status,
            std::move(actionResult),
            LuaInventoryOperationActionName(actions));
    }

    if (!AirshipInventoryReady(*session))
    {
        actionResult.error                    = EventRuntimeError::CharacterRepositoryFailed;
        actionResult.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return AppendLuaActionResult(result, status, std::move(actionResult), LuaInventoryOperationActionName(actions));
    }
    const std::vector<InventoryOperation> operations = MakeLuaInventoryOperations(actions, runtime_.luaRuntime_);

    return AppendLuaActionResult(
        result,
        status,
        ApplyInventoryOperationsWithPersistence(
            runtime_.sessions_,
            *session,
            status.characterId,
            operations),
        LuaInventoryOperationActionName(actions));
}

bool MapRuntimeInventory::ApplyLuaPlayerChangeEquipment(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = runtime_.sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        SetLuaActionFailure(result, status, "PlayerChangeEquipment");
        return false;
    }
    if (session->tonicMedicineRaisePending)
    {
        SetLuaActionFailure(result, status, "PlayerChangeEquipment");
        return false;
    }
    if (!AirshipInventoryReady(*session))
    {
        SetLuaActionFailure(result, status, "airship inventory outcome unknown");
        return false;
    }
    CharacterCore& character = *session->character;
    RefreshEquipmentItemReferences(character);
    if (runtime_.luaRuntime_ == nullptr)
    {
        SetLuaActionFailure(result, status, "PlayerChangeEquipment");
        return false;
    }
    if (!action.hasSourceItem)
    {
        const auto found = std::find_if(
            character.activeEquipment.entries.begin(),
            character.activeEquipment.entries.end(),
            [&action](const CharacterEquipmentEntry& entry)
            {
                return entry.equipSlot == action.inventorySlot;
            });
        if (found == character.activeEquipment.entries.end())
        {
            return true;
        }

        const CharacterItemPackage* normal =
            FindCharacterItemPackage(character, kCharacterItemPackageNormal);
        const std::optional<std::size_t> currentNormalIndex =
            FindNormalItemIndex(character, found->serverItemId);
        std::uint8_t quality = 1U;
        if (normal != nullptr && currentNormalIndex.has_value() &&
            *currentNormalIndex < normal->items.size())
        {
            quality = normal->items[*currentNormalIndex].quality;
        }
        if (action.inventorySlot == 0U ||
            action.inventorySlot == kUndershirtEquipSlot ||
            action.inventorySlot == kUndergarmentEquipSlot)
        {
            return AppendEquipmentGameMessage(
                runtime_,
                result,
                status,
                character.id,
                kUnableToUnequipTextId,
                action.inventorySlot,
                found->itemId,
                quality);
        }

        const std::uint32_t removedItemId =
            normal != nullptr && currentNormalIndex.has_value() &&
                    *currentNormalIndex < normal->items.size()
                ? normal->items[*currentNormalIndex].itemId
                : found->itemId;
        const std::optional<std::size_t> removedNormalIndex = currentNormalIndex;
        CharacterEquipment               nextEquipment      = character.activeEquipment;
        std::erase_if(
            nextEquipment.entries,
            [&action](const CharacterEquipmentEntry& entry)
            {
                return entry.equipSlot == action.inventorySlot;
            });
        std::optional<CharacterAppearance> nextAppearance = BuildEquipmentAppearance(
            character.appearance,
            character.parameters.mainSkill,
            nextEquipment,
            *runtime_.luaRuntime_);
        if (!nextAppearance.has_value())
        {
            SetLuaActionFailure(result, status, "PlayerChangeEquipment");
            return false;
        }

        CharacterCore nextCharacter   = character;
        nextCharacter.activeEquipment = nextEquipment;
        if (session->synthesisTransaction && !session->synthesisTransaction->transaction.PreservesClaims(nextCharacter))
        {
            SetLuaActionFailure(result, status, "PlayerChangeEquipment");
            return false;
        }
        if (!runtime_.RecalculateCharacterStats(nextCharacter))
        {
            SetLuaActionFailure(result, status, "PlayerChangeEquipment");
            return false;
        }
        std::optional<protocol::SubPacket> contextualPacket;
        if (action.inventorySlot == 1)
        {
            contextualPacket = BuildContextualCommandPacket(nextCharacter, runtime_.luaRuntime_);
            if (!contextualPacket.has_value())
            {
                SetLuaActionFailure(result, status, "PlayerChangeEquipment");
                return false;
            }
        }

        CharacterEquipmentChange change;
        change.characterId = character.id;
        change.classId     = ClassIdForEquipmentSlot(character, action.inventorySlot);
        change.equipSlot   = action.inventorySlot;
        change.appearance  = *nextAppearance;
        if (const auto failed = saveEquipmentChangeForSession(runtime_.sessions_, session, change, nextCharacter))
        {
            result.characterRepositoryError = *failed;
            SetLuaActionFailure(result, status, "PlayerChangeEquipment");
            return false;
        }
        character.activeEquipment          = std::move(nextEquipment);
        character.appearance               = std::move(*nextAppearance);
        character.parameters               = nextCharacter.parameters;
        character.battleTemp               = nextCharacter.battleTemp;
        character.foodBonuses              = nextCharacter.foodBonuses;
        character.attributeMedicineBonuses = nextCharacter.attributeMedicineBonuses;
        CopyPlayerParametersToBattleEntity(character.parameters, *session);
        MapLuaRuntimeAction appearanceAction;
        appearanceAction.kind    = MapLuaRuntimeActionKind::PlayerSendAppearance;
        appearanceAction.actorId = character.id;
        CharacterEquipmentEntry removedEntry;
        removedEntry.equipSlot = action.inventorySlot;
        std::vector<protocol::map::InventoryItemPacketData> sourceItems;
        if (normal != nullptr && removedNormalIndex.has_value())
        {
            if (*removedNormalIndex < normal->items.size() &&
                *removedNormalIndex <= std::numeric_limits<std::uint16_t>::max())
            {
                sourceItems.push_back(BuildInventoryItemPacketData(
                    *normal,
                    static_cast<std::uint16_t>(*removedNormalIndex)));
            }
        }
        if (!AppendEquipmentGameMessage(
                runtime_,
                result,
                status,
                character.id,
                kItemRemovedTextId,
                action.inventorySlot,
                removedItemId,
                quality) ||
            !AppendEquipmentChange(
                result,
                status,
                character,
                std::span<const CharacterEquipmentEntry>(&removedEntry, 1),
                sourceItems) ||
            !runtime_.ApplyLuaPlayerSendAppearance(result, status, appearanceAction) ||
            !runtime_.AppendPlayerStatProperties(result.clientSends, character.id))
        {
            return false;
        }
        if (contextualPacket.has_value())
        {
            result.clientSends.push_back(std::move(*contextualPacket));
        }
        return true;
    }

    CharacterItemPackage* itemPackage =
        FindCharacterItemPackage(character, action.sourceItemPackageId);
    if (runtime_.luaRuntime_ == nullptr ||
        action.sourceItemPackageId != kCharacterItemPackageNormal ||
        itemPackage == nullptr || action.sourceItemSlot >= itemPackage->items.size())
    {
        SetLuaActionFailure(result, status, "PlayerChangeEquipment");
        return false;
    }
    const CharacterInventoryItem& item = itemPackage->items[action.sourceItemSlot];
    if (item.serverItemId == 0)
    {
        SetLuaActionFailure(result, status, "PlayerChangeEquipment");
        return false;
    }
    const std::optional<MapLuaItemEntry> itemData = runtime_.luaRuntime_->FindItemData(item.itemId);
    if (!itemData.has_value() ||
        !IsItemCompatibleWithEquipmentSlot(action.inventorySlot, *itemData))
    {
        SetLuaActionFailure(result, status, "PlayerChangeEquipment");
        return false;
    }

    ClassId                                     targetClass  = character.parameters.mainSkill;
    bool                                        changesClass = false;
    std::optional<CharacterEquipment>           targetEquipment;
    const CharacterEquipment                    previousEquipment = character.activeEquipment;
    std::optional<CharacterHotbar>              targetHotbar;
    std::optional<CharacterAttributeAllocation> targetAllocation;
    if (action.inventorySlot == 0U)
    {
        const std::optional<ClassId> itemClass =
            ClassIdForEquipmentMainSkill(itemData->mainSkill);
        if (itemData->mainSkill > 0 && !itemClass.has_value())
        {
            SetLuaActionFailure(result, status, "PlayerChangeEquipment");
            return false;
        }
        if (itemClass.has_value())
        {
            targetClass  = *itemClass;
            changesClass = targetClass != character.parameters.mainSkill;
        }
    }

    const ClassId targetJob        = changesClass ? kNoClassId : character.currentJob;
    CharacterCore nextCharacter    = character;
    const bool    initializesClass = nextCharacter.classLevels.GetLevelForClassId(targetClass).value_or(1U) == 0U;
    if (initializesClass && !nextCharacter.classLevels.SetLevelForClassId(targetClass, 1U))
    {
        SetLuaActionFailure(result, status, "PlayerChangeEquipment");
        return false;
    }
    if (!IsItemCompatibleWithClassJob(
            nextCharacter,
            targetClass,
            targetJob,
            *itemData))
    {
        SetLuaActionFailure(result, status, "PlayerChangeEquipment");
        return false;
    }

    if (changesClass)
    {
        if (!character.classLevels.GetLevelForClassId(targetClass).has_value())
        {
            SetLuaActionFailure(result, status, "PlayerChangeEquipment");
            return false;
        }
        const CharacterAttributeAllocationLoadResult allocation =
            LoadCharacterAttributeAllocation(character.id, targetClass);
        targetEquipment = LoadEquipmentForClass(character, targetClass);
        targetHotbar    = LoadHotbarForClass(character.id, targetClass);
        if (!allocation.Succeeded() || !targetEquipment.has_value() ||
            !targetHotbar.has_value())
        {
            result.characterRepositoryError = !allocation.Succeeded()
                                                  ? allocation.error
                                                  : CharacterRepositoryError::QueryFailed;
            SetLuaActionFailure(result, status, "PlayerChangeEquipment");
            return false;
        }
        targetAllocation = allocation.allocation;
    }

    CharacterEquipment nextEquipment = changesClass
                                           ? *targetEquipment
                                           : character.activeEquipment;
    SetEquipmentEntry(
        nextEquipment,
        targetClass,
        action.inventorySlot,
        item.serverItemId,
        item.itemId,
        FindNormalItemIndex(character, item.serverItemId));
    // A two-handed main hand takes the shield hand, whether the weapon is
    // equipped over a worn shield or restores a class set that remembers one.
    // Only an explicit shield equip is left for the set check to refuse.
    std::optional<CharacterEquipmentEntry> clearedShield;
    if (action.inventorySlot != 1U)
    {
        clearedShield = RemoveShieldBlockedByMainHand(nextEquipment, *runtime_.luaRuntime_);
    }
    // Armor that covers extra slots moves what sits in them to the bag, and an
    // item equipped into a covered slot moves the covering armor.
    const std::array<std::uint16_t, 1>   incomingSlot{ action.inventorySlot };
    std::vector<CharacterEquipmentEntry> coverageCleared =
        removeCoverageConflicts(nextEquipment, incomingSlot, *runtime_.luaRuntime_);
    if (changesClass)
    {
        // The restored class set can hold rows saved before the coverage rule.
        std::vector<CharacterEquipmentEntry> restoredConflicts = removeCoveredPieces(nextEquipment, *runtime_.luaRuntime_);
        coverageCleared.insert(coverageCleared.end(), restoredConflicts.begin(), restoredConflicts.end());
    }
    // A class swap sheds the pieces the new class cannot wear, such as job-only
    // gear restored with the class set, instead of refusing the swap. The main
    // hand is the weapon being equipped and the innerwear never comes off.
    std::vector<CharacterEquipmentEntry> shedEntries;
    if (changesClass)
    {
        std::erase_if(
            nextEquipment.entries,
            [&](const CharacterEquipmentEntry& entry)
            {
                if (entry.itemId == 0U || entry.equipSlot == 0U || IsCommonEquipmentSlot(entry.equipSlot))
                {
                    return false;
                }
                const std::optional<MapLuaItemEntry> worn = runtime_.luaRuntime_->FindItemData(entry.itemId);
                if (!worn.has_value() ||
                    IsItemCompatibleWithClassJob(nextCharacter, targetClass, kNoClassId, *worn))
                {
                    return false;
                }
                shedEntries.push_back(entry);
                return true;
            });
    }
    // Rare/exclusive uniqueness is by item kind: a second copy in any other
    // slot (notably the twin ring slots 21/22) is refused. Acquire-time
    // AlreadyHasUnique covers inventory; this covers the worn set.
    if (itemData->isRare || itemData->isExclusive)
    {
        const bool duplicate = std::any_of(
            nextEquipment.entries.begin(),
            nextEquipment.entries.end(),
            [&](const CharacterEquipmentEntry& entry)
            {
                return entry.equipSlot != action.inventorySlot &&
                       entry.itemId == item.itemId;
            });
        if (duplicate)
        {
            SetLuaActionFailure(result, status, "PlayerChangeEquipment");
            return false;
        }
    }
    std::optional<CharacterAppearance> nextAppearance = BuildEquipmentAppearance(
        character.appearance,
        targetClass,
        nextEquipment,
        *runtime_.luaRuntime_);
    if (!nextAppearance.has_value())
    {
        SetLuaActionFailure(result, status, "PlayerChangeEquipment");
        return false;
    }

    nextCharacter.activeEquipment = nextEquipment;
    if (changesClass)
    {
        nextCharacter.parameters.mainSkill = targetClass;
        nextCharacter.currentJob           = kNoClassId;
        nextCharacter.attributeAllocation  = *targetAllocation;
    }
    if (session->synthesisTransaction && !session->synthesisTransaction->transaction.PreservesClaims(nextCharacter))
    {
        SetLuaActionFailure(result, status, "PlayerChangeEquipment");
        return false;
    }
    if (!ActiveEquipmentCompatibleWithClassJob(
            nextCharacter,
            targetClass,
            changesClass ? kNoClassId : character.currentJob,
            runtime_.luaRuntime_))
    {
        SetLuaActionFailure(result, status, "PlayerChangeEquipment");
        return false;
    }
    if (!runtime_.RecalculateCharacterStats(nextCharacter))
    {
        SetLuaActionFailure(result, status, "PlayerChangeEquipment");
        return false;
    }

    std::vector<CharacterHotbarChange> hotbarChanges;
    if (changesClass && !PrepareClassHotbar(nextCharacter, targetClass, targetJob, runtime_.commandAcquisition_, *targetHotbar, hotbarChanges))
    {
        result.characterRepositoryError = CharacterRepositoryError::InvalidRow;
        SetLuaActionFailure(result, status, "PlayerChangeEquipment");
        return false;
    }
    std::vector<protocol::SubPacket> pendingHotbarSends;
    if (changesClass)
    {
        nextCharacter.hotbar = *targetHotbar;
    }
    if (changesClass && !AppendHotbarTransition(
                            pendingHotbarSends, character.id, character.hotbar, *targetHotbar, PrepareAdditionalActionLayout(character, runtime_.commandAcquisition_), PrepareAdditionalActionLayout(nextCharacter, runtime_.commandAcquisition_)))
    {
        SetLuaActionFailure(result, status, "PlayerChangeEquipment");
        return false;
    }
    if (changesClass && !AppendClassCommandProperties(
                            pendingHotbarSends, nextCharacter, runtime_.luaRuntime_, runtime_.commandAcquisition_))
    {
        SetLuaActionFailure(result, status, "PlayerChangeEquipment");
        return false;
    }
    std::optional<protocol::SubPacket> contextualPacket;
    if (action.inventorySlot == 1 || (clearedShield.has_value() && !changesClass))
    {
        contextualPacket = BuildContextualCommandPacket(nextCharacter, runtime_.luaRuntime_);
        if (!contextualPacket.has_value())
        {
            SetLuaActionFailure(result, status, "PlayerChangeEquipment");
            return false;
        }
    }
    CharacterEquipmentChange change;
    change.hotbarChanges = std::move(hotbarChanges);
    change.characterId   = character.id;
    change.classId       = IsCommonEquipmentSlot(action.inventorySlot)
                               ? kCommonEquipmentClassId
                               : ClassIdValue<std::uint16_t>(targetClass);
    change.jobId         = kNoClassId;
    change.equipSlot     = action.inventorySlot;
    change.serverItemId  = item.serverItemId;
    change.appearance    = *nextAppearance;
    change.changesClass  = changesClass;
    if (clearedShield.has_value())
    {
        change.clearedEquipSlot = clearedShield->equipSlot;
        change.clearedClassId   = IsCommonEquipmentSlot(clearedShield->equipSlot)
                                      ? kCommonEquipmentClassId
                                      : ClassIdValue<std::uint16_t>(targetClass);
    }
    for (const CharacterEquipmentEntry& shed : shedEntries)
    {
        change.shedSlots.push_back({ shed.equipSlot, ClassIdValue<std::uint16_t>(targetClass) });
    }
    for (const CharacterEquipmentEntry& cleared : coverageCleared)
    {
        change.shedSlots.push_back(
            { cleared.equipSlot,
              IsCommonEquipmentSlot(cleared.equipSlot) ? kCommonEquipmentClassId : static_cast<std::uint16_t>(targetClass) });
    }
    if (initializesClass)
    {
        change.initializedLevels = nextCharacter.classLevels;
    }
    if (const auto failed = saveEquipmentChangeForSession(runtime_.sessions_, session, change, nextCharacter))
    {
        result.characterRepositoryError = *failed;
        SetLuaActionFailure(result, status, "PlayerChangeEquipment");
        return false;
    }

    character.activeEquipment          = std::move(nextEquipment);
    character.appearance               = std::move(*nextAppearance);
    character.parameters               = nextCharacter.parameters;
    character.battleTemp               = nextCharacter.battleTemp;
    character.foodBonuses              = nextCharacter.foodBonuses;
    character.attributeMedicineBonuses = nextCharacter.attributeMedicineBonuses;
    character.classLevels              = nextCharacter.classLevels;
    CopyPlayerParametersToBattleEntity(character.parameters, *session);

    MapRuntimeResult classTransition;
    if (initializesClass)
    {
        auto& levelSends = changesClass ? classTransition.clientSends : result.clientSends;
        if (!AppendCharaExperienceRefresh(levelSends, character))
        {
            SetLuaActionFailure(result, status, "PlayerChangeEquipment");
            return false;
        }
        session->charaExperienceStep     = 0;
        session->charaExperiencePosition = 0;
    }
    if (changesClass)
    {
        MapLuaRuntimeAction classAction;
        classAction.kind          = MapLuaRuntimeActionKind::PlayerSetClassJob;
        classAction.playerClassId = ClassIdValue<std::uint8_t>(targetClass);
        classAction.playerJobId   = 0;
        if (!runtime_.ApplyLuaPlayerSetClassJob(
                classTransition,
                status,
                classAction,
                false,
                &*targetAllocation,
                false,
                &*targetHotbar,
                &pendingHotbarSends))
        {
            result = std::move(classTransition);
            return false;
        }
        runtime_.RemoveClassChangeStatuses(*session, classTransition.clientSends);
        runtime_.BroadcastClassJobToPeers(*session);
    }

    MapLuaRuntimeAction appearanceAction;
    appearanceAction.kind    = MapLuaRuntimeActionKind::PlayerSendAppearance;
    appearanceAction.actorId = character.id;
    std::optional<std::size_t> clearedShieldIndex;
    if (clearedShield.has_value() && !changesClass)
    {
        // Same text as an explicit unequip; the equipment operation below
        // already carries the emptied slot through BuildEquipmentChanges.
        clearedShieldIndex         = FindNormalItemIndex(character, clearedShield->serverItemId);
        std::uint8_t shieldQuality = 1U;
        if (clearedShieldIndex.has_value() && *clearedShieldIndex < itemPackage->items.size())
        {
            shieldQuality = itemPackage->items[*clearedShieldIndex].quality;
        }
        if (!AppendEquipmentGameMessage(
                runtime_,
                result,
                status,
                character.id,
                kItemRemovedTextId,
                clearedShield->equipSlot,
                clearedShield->itemId,
                shieldQuality))
        {
            return false;
        }
    }
    std::vector<std::size_t> coverageClearedIndexes;
    for (const CharacterEquipmentEntry& cleared : coverageCleared)
    {
        if (changesClass)
        {
            break;
        }
        const std::optional<std::size_t> clearedIndex   = FindNormalItemIndex(character, cleared.serverItemId);
        std::uint8_t                     clearedQuality = 1U;
        if (clearedIndex.has_value() && *clearedIndex < itemPackage->items.size())
        {
            clearedQuality = itemPackage->items[*clearedIndex].quality;
            coverageClearedIndexes.push_back(*clearedIndex);
        }
        if (!AppendEquipmentGameMessage(
                runtime_,
                result,
                status,
                character.id,
                kItemRemovedTextId,
                cleared.equipSlot,
                cleared.itemId,
                clearedQuality))
        {
            return false;
        }
    }
    if (!changesClass &&
        !AppendEquipmentGameMessage(
            runtime_,
            result,
            status,
            character.id,
            kItemEquippedTextId,
            action.inventorySlot,
            item.itemId,
            item.quality))
    {
        return false;
    }
    std::vector<CharacterEquipmentEntry> changedEntries =
        BuildEquipmentChanges(previousEquipment, character.activeEquipment);
    if (changesClass)
    {
        for (const CharacterEquipmentEntry& entry : character.activeEquipment.entries)
        {
            const bool alreadyIncluded = std::ranges::any_of(
                changedEntries,
                [&entry](const CharacterEquipmentEntry& changed)
                {
                    return changed.equipSlot == entry.equipSlot;
                });
            if (!alreadyIncluded)
            {
                changedEntries.push_back(entry);
            }
        }
        std::ranges::sort(
            changedEntries,
            {},
            &CharacterEquipmentEntry::equipSlot);
    }
    std::vector<protocol::map::InventoryItemPacketData> sourceItems;
    sourceItems.push_back(BuildInventoryItemPacketData(*itemPackage, action.sourceItemSlot));
    if (clearedShieldIndex.has_value() && *clearedShieldIndex < itemPackage->items.size() &&
        *clearedShieldIndex <= std::numeric_limits<std::uint16_t>::max())
    {
        sourceItems.push_back(BuildInventoryItemPacketData(
            *itemPackage,
            static_cast<std::uint16_t>(*clearedShieldIndex)));
    }
    for (const std::size_t clearedIndex : coverageClearedIndexes)
    {
        if (clearedIndex <= std::numeric_limits<std::uint16_t>::max())
        {
            sourceItems.push_back(BuildInventoryItemPacketData(
                *itemPackage,
                static_cast<std::uint16_t>(clearedIndex)));
        }
    }
    const auto displaced = std::find_if(
        previousEquipment.entries.begin(),
        previousEquipment.entries.end(),
        [&action](const CharacterEquipmentEntry& entry)
        {
            return entry.equipSlot == action.inventorySlot;
        });
    if (changesClass && displaced != previousEquipment.entries.end() &&
        displaced->serverItemId != item.serverItemId)
    {
        const std::optional<std::size_t> oldNormalIndex =
            FindNormalItemIndex(character, displaced->serverItemId);
        if (oldNormalIndex.has_value())
        {
            const std::size_t oldIndex = *oldNormalIndex;
            if (oldIndex < itemPackage->items.size() &&
                oldIndex <= std::numeric_limits<std::uint16_t>::max())
            {
                sourceItems.push_back(BuildInventoryItemPacketData(
                    *itemPackage,
                    static_cast<std::uint16_t>(oldIndex)));
            }
        }
    }
    if (!AppendEquipmentChange(
            result,
            status,
            character,
            changedEntries,
            sourceItems))
    {
        return false;
    }
    if (changesClass)
    {
        const auto currentJob = std::find_if(
            classTransition.clientSends.begin(),
            classTransition.clientSends.end(),
            [](const protocol::SubPacket& packet)
            {
                return HasMapServerOpcode(packet, protocol::MapServerOpcode::SetCurrentJob);
            });
        assert(currentJob != classTransition.clientSends.end());
        result.clientSends.push_back(std::move(*currentJob));
        classTransition.clientSends.erase(currentJob);
    }
    if (!runtime_.ApplyLuaPlayerSendAppearance(result, status, appearanceAction))
    {
        return false;
    }
    if (changesClass)
    {
        if (!AppendClassChangedGameMessage(
                runtime_,
                result,
                status,
                character.id,
                targetClass))
        {
            return false;
        }
        for (const CharacterEquipmentEntry& shed : shedEntries)
        {
            const std::optional<std::size_t> shedIndex = FindNormalItemIndex(character, shed.serverItemId);
            const std::uint8_t               shedQuality =
                shedIndex.has_value() && *shedIndex < itemPackage->items.size()
                    ? itemPackage->items[*shedIndex].quality
                    : std::uint8_t{ 1 };
            if (!AppendEquipmentGameMessage(
                    runtime_,
                    result,
                    status,
                    character.id,
                    kItemRemovedTextId,
                    shed.equipSlot,
                    shed.itemId,
                    shedQuality))
            {
                return false;
            }
        }
        if (!AppendEquipmentGameMessage(
                runtime_,
                result,
                status,
                character.id,
                kItemEquippedTextId,
                action.inventorySlot,
                item.itemId,
                item.quality))
        {
            return false;
        }
        for (protocol::SubPacket& packet : classTransition.clientSends)
        {
            result.clientSends.push_back(std::move(packet));
        }
        return true;
    }
    if (!runtime_.AppendPlayerStatProperties(result.clientSends, character.id))
    {
        return false;
    }
    if (contextualPacket.has_value())
    {
        result.clientSends.push_back(std::move(*contextualPacket));
    }
    return true;
}

bool MapRuntimeInventory::ApplyLuaPlayerExamine(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* requester = runtime_.sessions_.FindSessionByCharacterId(action.actorId);
    MapSession* target    = runtime_.sessions_.FindSessionByCharacterId(action.targetActorId);
    if (requester == nullptr || target == nullptr || !requester->character.has_value() ||
        !target->character.has_value())
    {
        SetLuaActionFailure(result, status, "PlayerExamine");
        return false;
    }

    const std::vector<std::uint32_t> visiblePeers = runtime_.CollectPlayerVisibilityPeers(*requester);
    if (std::find(visiblePeers.begin(), visiblePeers.end(), target->sessionId) == visiblePeers.end())
    {
        SetLuaActionFailure(result, status, "PlayerExamine");
        return false;
    }

    const CharacterCore&                     character = *target->character;
    const std::optional<protocol::SubPacket> namePacket =
        protocol::map::BuildSetDisplayNamePacket(character.id, 0, character.name, 0, character.IsSexMale());
    const std::optional<protocol::SubPacket> jobPacket =
        protocol::map::BuildSetCurrentJobPacket(character.id, ClassIdValue(character.currentJob));
    // The profile reads the examined actor's current class and level as well as job.
    // xivl-decomp:docs/script/examine-equipment.md#job-header-and-crystal-boundary
    const std::array<protocol::map::SetActorPropertyValue, 3> headerValues = {
        protocol::map::MakeSetActorPropertyByte(
            hash::MurmurHash2("charaWork.parameterSave.state_mainSkill[0]"),
            ClassIdValue<std::uint8_t>(character.parameters.mainSkill)),
        protocol::map::MakeSetActorPropertyByte(
            hash::MurmurHash2("charaWork.parameterSave.state_mainSkill[2]"),
            ClassIdValue<std::uint8_t>(character.parameters.mainSkill)),
        protocol::map::MakeSetActorPropertyUInt16(
            hash::MurmurHash2("charaWork.parameterSave.state_mainSkillLevel"),
            character.parameters.mainSkillLevel)
    };
    const auto headerPacket = protocol::map::BuildSetActorPropertyValuesPacket(
        character.id, "charaWork/stateForAll", headerValues);
    if (!namePacket.has_value() || !jobPacket.has_value() || !headerPacket.has_value())
    {
        SetLuaActionFailure(result, status, "PlayerExamine");
        return false;
    }

    // The examining client never received the target's normal package,
    // so the gear goes out as full item records rather than links.

    const auto normalPackageIt = std::find_if(
        character.itemPackages.begin(),
        character.itemPackages.end(),
        [](const CharacterItemPackage& package)
        {
            return package.packageId == kCharacterItemPackageNormal;
        });
    const CharacterItemPackage                            emptyNormalPackage;
    const std::optional<std::vector<protocol::SubPacket>> equipmentPackets =
        BuildOtherPlayerEquipmentPackets(
            character.id,
            character.activeEquipment,
            normalPackageIt == character.itemPackages.end() ? emptyNormalPackage : *normalPackageIt);
    if (!equipmentPackets.has_value())
    {
        SetLuaActionFailure(result, status, "PlayerExamine");
        return false;
    }

    result.clientSends.push_back(*namePacket);
    result.clientSends.push_back(*jobPacket);
    result.clientSends.push_back(*headerPacket);
    for (const protocol::SubPacket& packet : *equipmentPackets)
    {
        result.clientSends.push_back(packet);
    }
    return true;
}

bool MapRuntime::ApplyLuaItemPackageRemoveItemAtSlot(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    return AppendLuaActionResult(
        result,
        status,
        Inventory().ItemPackageRemoveItemAtSlot(
            status.sessionId,
            status.characterId,
            action.itemPackageId,
            action.inventorySlot,
            action.quantity),
        "ItemPackageRemoveItemAtSlot");
}

bool MapRuntime::ApplyLuaItemPackageRepairItem(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    return AppendLuaActionResult(
        result,
        status,
        Inventory().ItemPackageRepairItem(
            status.sessionId,
            status.characterId,
            action.itemPackageId,
            action.inventorySlot),
        "ItemPackageRepairItem");
}

bool MapRuntime::ApplyLuaItemPackageRepairItemNpc(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action,
    NpcRepairEventContext*     npcRepair)
{
    return AppendLuaActionResult(
        result,
        status,
        Inventory().ItemPackageRepairItemNpc(
            status.sessionId,
            status.characterId,
            action.npcRepairQuotes,
            npcRepair),
        "ItemPackageRepairItemNpc");
}

bool MapRuntime::ApplyLuaItemPackagePurchaseItem(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    return AppendLuaActionResult(
        result,
        status,
        Inventory().ItemPackagePurchaseItem(
            status.sessionId,
            status.characterId,
            action.itemPackageId,
            action.itemId,
            action.quantity,
            action.quality,
            action.purchaseCurrencyItemId,
            action.purchasePrice),
        "ItemPackagePurchaseItem");
}

bool MapRuntime::ApplyLuaItemPackageRemoveItem(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    return AppendLuaActionResult(
        result,
        status,
        Inventory().ItemPackageRemoveItem(
            status.sessionId,
            status.characterId,
            action.itemPackageId,
            action.itemId,
            action.quantity,
            action.quality),
        "ItemPackageRemoveItem");
}

bool MapRuntime::ApplyLuaItemPackageAddItem(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    return AppendLuaActionResult(
        result,
        status,
        Inventory().ItemPackageAddItem(
            status.sessionId,
            status.characterId,
            action.itemPackageId,
            action.itemId,
            action.quantity,
            action.quality),
        "ItemPackageAddItem");
}

bool MapRuntime::ApplyLuaEquipmentSet(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    return AppendLuaActionResult(
        result,
        status,
        Inventory().EquipmentSet(
            status.sessionId,
            status.characterId,
            action.equipmentSlots,
            action.equipmentSourceSlots,
            action.sourceItemPackageId),
        "EquipmentSet");
}

} // namespace bahamut::map
