#include "actor/character_persistence.h"

#include "actor/achievement_category.h"
#include "actor/appearance_packing.h"
#include "actor/attribute_medicine.h"
#include "actor/character_session_owner.h"
#include "actor/status_effect_container.h"
#include "command/command_acquisition.h"
#include "data/enums/class_name.h"
#include "db/database.h"
#include "guildleve_journal.h"
#include "inventory/item_lookup.h"
#include "inventory/item_persistence.h"
#include "log/log.h"
#include "parameter_data.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "session/session_persistence.h"
#include "utils/charutils.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace bahamut::map
{
namespace
{

[[nodiscard]] constexpr std::size_t appearanceIndex(CharacterAppearanceSlot slot)
{
    return static_cast<std::size_t>(slot);
}

[[nodiscard]] std::string privateAreaBindValue(const CharacterCore& character)
{
    // The pending API has no SQL-NULL slot; reads treat empty and NULL identically.
    // Content private areas live only inside the session that created them and
    // must never reach the row; the login guard recovers rows older builds wrote.
    if (character.currentPrivateArea.has_value() &&
        IsContentPrivateAreaName(*character.currentPrivateArea))
    {
        return std::string{};
    }
    return character.currentPrivateArea.value_or(std::string{});
}

[[nodiscard]] std::uint32_t privateAreaTypeBindValue(const CharacterCore& character)
{
    if (character.currentPrivateArea.has_value() &&
        IsContentPrivateAreaName(*character.currentPrivateArea))
    {
        return 0;
    }
    return character.currentPrivateAreaType;
}

[[nodiscard]] std::uint64_t makeServerItemIdNamespaceBase(std::uint32_t characterId)
{
    return static_cast<std::uint64_t>(characterId) << 32;
}

[[nodiscard]] std::uint64_t makeGeneratedServerItemIdFloor(std::uint32_t characterId)
{
    // The namespace base itself is never assigned.
    return makeServerItemIdNamespaceBase(characterId) + 1ULL;
}

[[nodiscard]] std::uint64_t resolveGeneratedServerItemIdFloor(
    const db::ResultSet& rset,
    std::uint64_t        fallbackFloor)
{
    const std::uint64_t maxId = rset.Get<std::uint64_t>(0);
    if (maxId == 0)
    {
        return fallbackFloor;
    }

    if (maxId == std::numeric_limits<std::uint64_t>::max())
    {
        return maxId;
    }

    return std::max<std::uint64_t>(fallbackFloor, maxId + 1ULL);
}

[[nodiscard]] std::optional<std::string> makeNullableAreaString(const db::ResultSet& rset, const char* key)
{
    if (rset.IsNull(key))
    {
        return std::nullopt;
    }

    std::string text = rset.Get<std::string>(key);
    if (text.empty())
    {
        return std::nullopt;
    }

    return text;
}

[[nodiscard]] std::uint32_t getTribeModelId(std::uint8_t tribe)
{
    switch (tribe)
    {
        case 2:
            return 2;
        case 3:
            return 9;
        case 4:
        case 6:
            return 3;
        case 5:
        case 7:
            return 4;
        case 8:
        case 10:
            return 5;
        case 9:
        case 11:
            return 6;
        case 12:
        case 13:
            return 8;
        case 14:
        case 15:
            return 7;
        case 1:
        default:
            return 1;
    }
}

[[nodiscard]] std::optional<CharacterClassLevels> makeClassLevels(const db::ResultSet& rset)
{
    if (rset.IsNull("pug") || rset.IsNull("gla") || rset.IsNull("mrd") || rset.IsNull("arc") || rset.IsNull("lnc") || rset.IsNull("thm") || rset.IsNull("cnj") || rset.IsNull("crp") || rset.IsNull("bsm") || rset.IsNull("arm") || rset.IsNull("gsm") || rset.IsNull("ltw") || rset.IsNull("wvr") || rset.IsNull("alc") || rset.IsNull("cul") || rset.IsNull("min") || rset.IsNull("btn") || rset.IsNull("fsh"))
    {
        return std::nullopt;
    }

    return CharacterClassLevels{
        rset.Get<std::uint16_t>("pug"),
        rset.Get<std::uint16_t>("gla"),
        rset.Get<std::uint16_t>("mrd"),
        rset.Get<std::uint16_t>("arc"),
        rset.Get<std::uint16_t>("lnc"),
        rset.Get<std::uint16_t>("thm"),
        rset.Get<std::uint16_t>("cnj"),
        rset.Get<std::uint16_t>("crp"),
        rset.Get<std::uint16_t>("bsm"),
        rset.Get<std::uint16_t>("arm"),
        rset.Get<std::uint16_t>("gsm"),
        rset.Get<std::uint16_t>("ltw"),
        rset.Get<std::uint16_t>("wvr"),
        rset.Get<std::uint16_t>("alc"),
        rset.Get<std::uint16_t>("cul"),
        rset.Get<std::uint16_t>("min"),
        rset.Get<std::uint16_t>("btn"),
        rset.Get<std::uint16_t>("fsh")
    };
}

[[nodiscard]] std::optional<CharacterClassExperience> makeClassExperience(const db::ResultSet& rset)
{
    if (rset.IsNull("pug") || rset.IsNull("gla") || rset.IsNull("mrd") || rset.IsNull("arc") || rset.IsNull("lnc") || rset.IsNull("thm") || rset.IsNull("cnj") || rset.IsNull("crp") || rset.IsNull("bsm") || rset.IsNull("arm") || rset.IsNull("gsm") || rset.IsNull("ltw") || rset.IsNull("wvr") || rset.IsNull("alc") || rset.IsNull("cul") || rset.IsNull("min") || rset.IsNull("btn") || rset.IsNull("fsh"))
    {
        return std::nullopt;
    }

    return CharacterClassExperience{
        rset.Get<std::uint32_t>("pug"),
        rset.Get<std::uint32_t>("gla"),
        rset.Get<std::uint32_t>("mrd"),
        rset.Get<std::uint32_t>("arc"),
        rset.Get<std::uint32_t>("lnc"),
        rset.Get<std::uint32_t>("thm"),
        rset.Get<std::uint32_t>("cnj"),
        rset.Get<std::uint32_t>("crp"),
        rset.Get<std::uint32_t>("bsm"),
        rset.Get<std::uint32_t>("arm"),
        rset.Get<std::uint32_t>("gsm"),
        rset.Get<std::uint32_t>("ltw"),
        rset.Get<std::uint32_t>("wvr"),
        rset.Get<std::uint32_t>("alc"),
        rset.Get<std::uint32_t>("cul"),
        rset.Get<std::uint32_t>("min"),
        rset.Get<std::uint32_t>("btn"),
        rset.Get<std::uint32_t>("fsh")
    };
}

[[nodiscard]] std::optional<std::uint32_t> readAttributeAllocationValue(
    const db::ResultSet& rset,
    const char*          column)
{
    if (rset.IsNull(column))
    {
        return std::nullopt;
    }

    const std::string text = rset.Get<std::string>(column);
    if (text.empty())
    {
        return std::nullopt;
    }

    std::uint64_t                value = 0;
    const std::from_chars_result parsed =
        std::from_chars(text.data(), text.data() + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() ||
        value > std::numeric_limits<std::uint32_t>::max())
    {
        return std::nullopt;
    }

    return static_cast<std::uint32_t>(value);
}

[[nodiscard]] std::optional<CharacterAttributeAllocation> makeCharacterAttributeAllocation(
    const db::ResultSet& rset)
{
    const std::optional<std::uint32_t> strength     = readAttributeAllocationValue(rset, "strength_spent");
    const std::optional<std::uint32_t> vitality     = readAttributeAllocationValue(rset, "vitality_spent");
    const std::optional<std::uint32_t> dexterity    = readAttributeAllocationValue(rset, "dexterity_spent");
    const std::optional<std::uint32_t> intelligence = readAttributeAllocationValue(rset, "intelligence_spent");
    const std::optional<std::uint32_t> mind         = readAttributeAllocationValue(rset, "mind_spent");
    const std::optional<std::uint32_t> piety        = readAttributeAllocationValue(rset, "piety_spent");
    if (!strength.has_value() || !vitality.has_value() || !dexterity.has_value() || !intelligence.has_value() ||
        !mind.has_value() || !piety.has_value())
    {
        return std::nullopt;
    }

    return CharacterAttributeAllocation{
        *strength,
        *vitality,
        *dexterity,
        *intelligence,
        *mind,
        *piety
    };
}

[[nodiscard]] std::optional<CharacterAppearance> makeAppearance(
    const db::ResultSet& rset,
    std::uint8_t         tribe)
{
    if (rset.IsNull("base_id") || rset.IsNull("size") || rset.IsNull("voice") || rset.IsNull("skin_color") || rset.IsNull("hair_style") || rset.IsNull("hair_color") || rset.IsNull("hair_highlight_color") || rset.IsNull("hair_variation") || rset.IsNull("eye_color") || rset.IsNull("characteristics") || rset.IsNull("characteristics_color") || rset.IsNull("face_type") || rset.IsNull("ears") || rset.IsNull("face_mouth") || rset.IsNull("face_features") || rset.IsNull("face_nose") || rset.IsNull("face_eye_shape") || rset.IsNull("face_iris_size") || rset.IsNull("face_eyebrows") || rset.IsNull("main_hand") || rset.IsNull("off_hand") || rset.IsNull("head") || rset.IsNull("body") || rset.IsNull("legs") || rset.IsNull("hands") || rset.IsNull("feet") || rset.IsNull("waist") || rset.IsNull("neck") || rset.IsNull("left_finger") || rset.IsNull("right_finger") || rset.IsNull("left_ear") || rset.IsNull("right_ear"))
    {
        return std::nullopt;
    }

    const std::uint32_t baseId               = rset.Get<std::uint32_t>("base_id");
    const std::uint16_t skinColor            = rset.Get<std::uint16_t>("skin_color");
    const std::uint16_t hairColor            = rset.Get<std::uint16_t>("hair_color");
    const std::uint16_t hairHighlightColor   = rset.Get<std::uint16_t>("hair_highlight_color");
    const std::uint16_t hairVariation        = rset.Get<std::uint16_t>("hair_variation");
    const std::uint16_t hairStyle            = rset.Get<std::uint16_t>("hair_style");
    const std::uint16_t eyeColor             = rset.Get<std::uint16_t>("eye_color");
    const std::uint8_t  characteristics      = rset.Get<std::uint8_t>("characteristics");
    const std::uint8_t  characteristicsColor = rset.Get<std::uint8_t>("characteristics_color");
    const std::uint8_t  faceType             = rset.Get<std::uint8_t>("face_type");
    const std::uint8_t  ears                 = rset.Get<std::uint8_t>("ears");
    const std::uint8_t  faceMouth            = rset.Get<std::uint8_t>("face_mouth");
    const std::uint8_t  faceFeatures         = rset.Get<std::uint8_t>("face_features");
    const std::uint8_t  faceNose             = rset.Get<std::uint8_t>("face_nose");
    const std::uint8_t  faceEyeShape         = rset.Get<std::uint8_t>("face_eye_shape");
    const std::uint8_t  faceIrisSize         = rset.Get<std::uint8_t>("face_iris_size");
    const std::uint8_t  faceEyebrows         = rset.Get<std::uint8_t>("face_eyebrows");

    CharacterAppearance appearance;
    appearance.baseId                                                        = baseId;
    appearance.modelId                                                       = baseId == kCharacterAppearanceDefaultBaseId ? getTribeModelId(tribe) : baseId;
    appearance.appearanceIds[appearanceIndex(CharacterAppearanceSlot::Size)] = rset.Get<std::uint8_t>("size");
    appearance.appearanceIds[appearanceIndex(CharacterAppearanceSlot::ColorInfo)] =
        PackColorInfo(skinColor, hairColor, eyeColor);
    appearance.appearanceIds[appearanceIndex(CharacterAppearanceSlot::FaceInfo)] =
        PackFaceInfo(
            characteristics,
            characteristicsColor,
            faceType,
            ears,
            faceMouth,
            faceFeatures,
            faceNose,
            faceEyeShape,
            faceIrisSize,
            faceEyebrows);
    appearance.appearanceIds[appearanceIndex(CharacterAppearanceSlot::HighlightHair)] =
        PackHighlightHair(hairHighlightColor, hairVariation, hairStyle);
    appearance.appearanceIds[appearanceIndex(CharacterAppearanceSlot::Voice)]     = rset.Get<std::uint8_t>("voice");
    appearance.appearanceIds[appearanceIndex(CharacterAppearanceSlot::MainHand)]  = rset.Get<std::uint32_t>("main_hand");
    appearance.appearanceIds[appearanceIndex(CharacterAppearanceSlot::OffHand)]   = rset.Get<std::uint32_t>("off_hand");
    appearance.appearanceIds[appearanceIndex(CharacterAppearanceSlot::HeadGear)]  = rset.Get<std::uint32_t>("head");
    appearance.appearanceIds[appearanceIndex(CharacterAppearanceSlot::BodyGear)]  = rset.Get<std::uint32_t>("body");
    appearance.appearanceIds[appearanceIndex(CharacterAppearanceSlot::LegsGear)]  = rset.Get<std::uint32_t>("legs");
    appearance.appearanceIds[appearanceIndex(CharacterAppearanceSlot::HandsGear)] = rset.Get<std::uint32_t>("hands");
    appearance.appearanceIds[appearanceIndex(CharacterAppearanceSlot::FeetGear)]  = rset.Get<std::uint32_t>("feet");
    appearance.appearanceIds[appearanceIndex(CharacterAppearanceSlot::WaistGear)] = rset.Get<std::uint32_t>("waist");
    appearance.appearanceIds[appearanceIndex(CharacterAppearanceSlot::NeckGear)]  = rset.Get<std::uint32_t>("neck");
    appearance.appearanceIds[appearanceIndex(CharacterAppearanceSlot::LeftWrist)] =
        rset.Get<std::uint32_t>("left_index");
    appearance.appearanceIds[appearanceIndex(CharacterAppearanceSlot::RightWrist)] =
        rset.Get<std::uint32_t>("right_index");
    appearance.appearanceIds[appearanceIndex(CharacterAppearanceSlot::LeftEar)]  = rset.Get<std::uint32_t>("left_ear");
    appearance.appearanceIds[appearanceIndex(CharacterAppearanceSlot::RightEar)] = rset.Get<std::uint32_t>("right_ear");
    appearance.appearanceIds[appearanceIndex(CharacterAppearanceSlot::RightRingFinger)] =
        rset.Get<std::uint32_t>("right_finger");
    appearance.appearanceIds[appearanceIndex(CharacterAppearanceSlot::LeftRingFinger)] =
        rset.Get<std::uint32_t>("left_finger");
    return appearance;
}

[[nodiscard]] std::optional<CharacterStatusEffect> makeStatusEffect(const db::ResultSet& rset)
{
    if (rset.IsNull("status_id") || rset.IsNull("duration") || rset.IsNull("magnitude") || rset.IsNull("tick") || rset.IsNull("tier") || rset.IsNull("extra"))
    {
        return std::nullopt;
    }

    CharacterStatusEffect statusEffect{
        rset.Get<std::uint32_t>("status_id"),
        rset.Get<std::uint32_t>("duration"),
        rset.Get<std::uint64_t>("magnitude"),
        rset.Get<std::uint32_t>("tick"),
        rset.Get<std::uint8_t>("tier"),
        rset.Get<std::uint64_t>("extra")
    };

    if (!statusEffect.ClientStatusId().has_value() && !DecodeAttributeMedicineRow(statusEffect).has_value())
    {
        return std::nullopt;
    }

    return statusEffect;
}

[[nodiscard]] std::optional<CharacterChocobo> makeChocobo(const db::ResultSet& rset)
{
    if (rset.IsNull("has_chocobo") || rset.IsNull("has_goobbue"))
    {
        return std::nullopt;
    }

    CharacterChocobo chocobo;
    chocobo.hasChocobo = rset.Get<bool>("has_chocobo");
    chocobo.hasGoobbue = rset.Get<bool>("has_goobbue");
    chocobo.chocoboAppearance =
        rset.IsNull("chocobo_appearance") ? std::nullopt : std::optional<std::uint8_t>(rset.Get<std::uint8_t>("chocobo_appearance"));
    chocobo.chocoboName      = rset.GetOrDefault<std::string>("chocobo_name", std::string{});
    chocobo.rentalExpireTime = rset.Get<std::uint32_t>("rental_expire_time");
    return chocobo;
}

// chara_timers columns in CharacterTimerSlot order.
constexpr std::array<const char*, kCharacterTimerCount> kTimerColumns = {
    "thousand_maws", "dzemael_darkhold", "bowl_of_embers_hard", "bowl_of_embers", "thornmarch", "aurum_vale", "cutters_cry", "battle_aleport", "battle_hyrstmill", "battle_golden_bazaar", "howling_eye_hard", "howling_eye", "castrum_novum", "bowl_of_embers_extreme", "rivenroad", "rivenroad_hard", "behests", "company_behests", "return_timer", "skirmish"
};

[[nodiscard]] std::optional<CharacterTimers> makeTimers(const db::ResultSet& rset)
{
    CharacterTimers timers;
    for (std::size_t index = 0; index < kTimerColumns.size(); ++index)
    {
        if (rset.IsNull(kTimerColumns[index]))
        {
            return std::nullopt;
        }

        timers.values[index] = rset.Get<std::uint32_t>(kTimerColumns[index]);
    }

    return timers;
}

[[nodiscard]] std::optional<CharacterHotbarEntry> makeHotbarEntry(const db::ResultSet& rset)
{
    if (rset.IsNull("hotbar_slot") || rset.IsNull("command_id") || rset.IsNull("recast_time"))
    {
        return std::nullopt;
    }

    const auto slot         = rset.Get<std::int64_t>("hotbar_slot");
    const auto rawCommandId = rset.Get<std::uint64_t>("command_id");
    if (slot < 0 || slot >= kVisibleActionSlotCount || rawCommandId > std::numeric_limits<std::uint32_t>::max())
    {
        return std::nullopt;
    }

    const auto commandId = static_cast<std::uint32_t>(rawCommandId);
    const auto prefix    = commandId & 0xFFFF0000U;
    const auto id        = commandId & 0xFFFFU;
    // Commands outside the acquired range include client-only and activity
    // controls with no action owner, so only that range needs catalog metadata.
    if ((prefix != 0U && prefix != kCharacterHotbarCommandPrefix) || id == 0U || IsUnknownAcquirableCommand(id))
    {
        return std::nullopt;
    }

    return CharacterHotbarEntry{
        static_cast<std::uint16_t>(slot),
        id,
        rset.Get<std::uint32_t>("recast_time")
    };
}

[[nodiscard]] std::optional<CharacterScenarioQuest> makeScenarioQuest(const db::ResultSet& rset)
{
    if (rset.IsNull("slot") || rset.IsNull("quest_id") || rset.IsNull("current_counter_0") || rset.IsNull("current_counter_1") || rset.IsNull("current_counter_2"))
    {
        return std::nullopt;
    }

    CharacterScenarioQuest quest;
    quest.slot         = rset.Get<std::uint16_t>("slot");
    quest.questId      = rset.Get<std::uint32_t>("quest_id");
    quest.questData    = rset.GetOrDefault<std::string>("quest_data", std::string("{}"));
    quest.questFlags   = rset.GetOrDefault<std::uint32_t>("quest_flags", 0);
    quest.currentPhase = rset.GetOrDefault<std::uint32_t>("current_phase", 0);
    quest.counters     = {
        rset.Get<std::uint16_t>("current_counter_0"),
        rset.Get<std::uint16_t>("current_counter_1"),
        rset.Get<std::uint16_t>("current_counter_2"),
        rset.GetOrDefault<std::uint16_t>("current_counter_3", 0)
    };
    quest.npcLsFrom    = rset.GetOrDefault<std::uint16_t>("npc_ls_from", 0);
    quest.npcLsMsgStep = rset.GetOrDefault<std::uint16_t>("npc_ls_msg_step", 0);
    return quest;
}

[[nodiscard]] std::optional<std::uint32_t> makeCompletedQuest(const db::ResultSet& rset)
{
    if (rset.IsNull("quest_id"))
    {
        return std::nullopt;
    }

    return rset.Get<std::uint32_t>("quest_id");
}

[[nodiscard]] std::optional<std::uint32_t> makeUnlockedAetheryte(const db::ResultSet& rset)
{
    if (rset.IsNull("aetheryte_id"))
    {
        return std::nullopt;
    }

    return rset.Get<std::uint32_t>("aetheryte_id");
}

[[nodiscard]] std::optional<std::uint32_t> makeAcquiredCommand(const db::ResultSet& rset)
{
    if (rset.IsNull("command_id"))
    {
        return std::nullopt;
    }

    return rset.Get<std::uint32_t>("command_id");
}

[[nodiscard]] std::optional<CharacterVar> makeCharacterVar(const db::ResultSet& rset)
{
    if (rset.IsNull("name") || rset.IsNull("value") || rset.IsNull("expiry"))
    {
        return std::nullopt;
    }

    return CharacterVar{
        rset.Get<std::string>("name"),
        rset.Get<std::int32_t>("value"),
        rset.Get<std::uint32_t>("expiry")
    };
}

[[nodiscard]] std::optional<CharacterLocalGuildleve> makeLocalGuildleve(const db::ResultSet& rset)
{
    return DecodeLocalGuildleve(rset);
}

[[nodiscard]] std::optional<CharacterNpcLinkshell> makeNpcLinkshell(const db::ResultSet& rset)
{
    if (rset.IsNull("npc_linkshell_id") || rset.IsNull("is_calling") || rset.IsNull("is_extra"))
    {
        return std::nullopt;
    }

    const std::uint16_t npcLinkshellId = rset.Get<std::uint16_t>("npc_linkshell_id");
    if (npcLinkshellId >= kNpcLinkshellChatCount)
    {
        return std::nullopt;
    }

    return CharacterNpcLinkshell{
        npcLinkshellId,
        rset.Get<bool>("is_calling"),
        rset.Get<bool>("is_extra")
    };
}

[[nodiscard]] std::optional<CharacterCompanion> makeCompanion(const db::ResultSet& rset)
{
    if (rset.IsNull("skin") || rset.IsNull("personality") || rset.IsNull("coordinate"))
    {
        return std::nullopt;
    }

    CharacterCompanion companion;
    companion.skin        = rset.Get<std::uint8_t>("skin");
    companion.personality = rset.Get<std::uint8_t>("personality");
    companion.coordinate  = rset.Get<std::int16_t>("coordinate");
    companion.nickname    = rset.GetOrDefault<std::string>("nickname", std::string{});
    return companion;
}

[[nodiscard]] std::optional<CharacterInventoryItem> MakeInventoryItem(const db::ResultSet& rset)
{
    if (rset.IsNull("item_instance_id") || rset.IsNull("item_id") || rset.IsNull("quantity") || rset.IsNull("quality"))
    {
        return std::nullopt;
    }

    std::optional<std::optional<CharacterItemModifiers>> modifiers = ReadItemModifiers(rset);
    std::optional<std::optional<CharacterItemDealing>>   dealing   = ReadItemDealing(rset);
    if (!modifiers.has_value() || !dealing.has_value())
    {
        return std::nullopt;
    }

    CharacterInventoryItem item;
    item.serverItemId = rset.Get<std::uint64_t>("item_instance_id");
    item.itemId       = rset.Get<std::uint32_t>("item_id");
    item.quantity     = rset.Get<std::uint32_t>("quantity");
    item.quality      = rset.Get<std::uint8_t>("quality");
    item.modifiers    = *modifiers;
    item.dealing      = *dealing;
    item.exclusive    = !rset.IsNull("catalog_exclusive") && rset.Get<std::uint32_t>("catalog_exclusive") != 0;
    return item;
}

[[nodiscard]] std::uint32_t findNormalItemId(
    const CharacterCore& character,
    std::uint64_t        serverItemId)
{
    for (const CharacterItemPackage& itemPackage : character.itemPackages)
    {
        if (itemPackage.packageId != kCharacterItemPackageNormal)
        {
            continue;
        }

        for (const CharacterInventoryItem& item : itemPackage.items)
        {
            if (item.serverItemId == serverItemId)
            {
                return item.itemId;
            }
        }

        return 0;
    }

    return 0;
}

[[nodiscard]] std::optional<CharacterEquipmentEntry> makeEquipmentEntry(
    const db::ResultSet& rset,
    const CharacterCore& character)
{
    if (rset.IsNull("equip_slot") || rset.IsNull("item_instance_id"))
    {
        return std::nullopt;
    }

    const std::uint16_t equipSlot = rset.Get<std::uint16_t>("equip_slot");
    if (equipSlot >= kCharacterEquipmentCapacity)
    {
        return std::nullopt;
    }

    const std::uint64_t serverItemId = rset.Get<std::uint64_t>("item_instance_id");
    return CharacterEquipmentEntry{
        equipSlot,
        serverItemId,
        findNormalItemId(character, serverItemId),
        FindNormalItemIndex(character, serverItemId)
    };
}

[[nodiscard]] std::optional<CharacterCore> makeCharacterCore(const db::ResultSet& rset)
{
    if (rset.IsNull("id") || rset.IsNull("name") || rset.IsNull("position_x") || rset.IsNull("position_y") || rset.IsNull("position_z") || rset.IsNull("rotation") || rset.IsNull("actor_state") || rset.IsNull("current_zone_id") || rset.IsNull("destination_zone_id") || rset.IsNull("destination_spawn_type") || rset.IsNull("current_private_area_type") || rset.IsNull("guardian") || rset.IsNull("birth_day") || rset.IsNull("birth_month") || rset.IsNull("initial_town") || rset.IsNull("tribe") || rset.IsNull("gc_current") || rset.IsNull("gc_limsa_rank") || rset.IsNull("gc_gridania_rank") || rset.IsNull("gc_uldah_rank") || rset.IsNull("current_title") || rset.IsNull("current_job") || rset.IsNull("rest_bonus") || rset.IsNull("rest_bonus_checkpoint") || rset.IsNull("achievement_points") || rset.IsNull("play_time") || rset.IsNull("homepoint") || rset.IsNull("homepoint_inn") || rset.IsNull("hp") || rset.IsNull("mp") || rset.IsNull("main_skill") || rset.IsNull("gm_level") || rset.IsNull("gm_badge") || rset.IsNull("head_hidden") || rset.IsNull("main_hand_hidden") || rset.IsNull("action_queue_enabled"))
    {
        return std::nullopt;
    }

    CharacterCore character{
        rset.Get<std::uint32_t>("id"),
        rset.Get<std::string>("name"),
        CharacterPosition{
            rset.Get<double>("position_x"),
            rset.Get<double>("position_y"),
            rset.Get<double>("position_z"),
            rset.Get<double>("rotation") },
        rset.Get<std::uint16_t>("actor_state"),
        rset.Get<std::uint32_t>("current_zone_id"),
        rset.Get<std::uint32_t>("destination_zone_id"),
        rset.Get<std::uint8_t>("destination_spawn_type"),
        makeNullableAreaString(rset, "current_private_area"),
        rset.Get<std::uint32_t>("current_private_area_type"),
        0, // currentContentInstanceId is transient and never loaded.
        rset.Get<std::uint8_t>("guardian"),
        rset.Get<std::uint8_t>("birth_day"),
        rset.Get<std::uint8_t>("birth_month"),
        rset.Get<std::uint8_t>("initial_town"),
        rset.Get<std::uint8_t>("tribe"),
        rset.Get<std::uint8_t>("gc_current"),
        rset.Get<std::uint8_t>("gc_limsa_rank"),
        rset.Get<std::uint8_t>("gc_gridania_rank"),
        rset.Get<std::uint8_t>("gc_uldah_rank"),
        rset.Get<std::uint32_t>("current_title"),
        ClassIdFromValue(rset.Get<std::uint8_t>("current_job")),
        rset.Get<std::uint32_t>("rest_bonus"),
        rset.Get<std::uint32_t>("achievement_points"),
        rset.Get<std::uint32_t>("play_time"),
        rset.Get<std::uint32_t>("homepoint"),
        rset.Get<std::uint8_t>("homepoint_inn"),
        CharacterParameters{
            rset.Get<std::uint16_t>("hp"),
            0,
            rset.Get<std::uint16_t>("mp"),
            0,
            0U,
            ClassIdFromValue(rset.Get<std::uint8_t>("main_skill")),
            0 },
        {},
        {},
        {},
        {},
        {},
        {},
        {},
        {},
        {},
        {},
        {},
        {},
        {},
        {},
        std::nullopt,
        {},
        {},
        {},
        {},
        {},
        {},
        {},
        {},
        rset.Get<std::uint16_t>("gm_level"),
        static_cast<std::uint8_t>(std::min<std::uint32_t>(
            kCharacterAnimaCap,
            rset.GetOrDefault<std::uint32_t>("anima", kCharacterAnimaCap))),
        rset.GetOrDefault<std::uint32_t>("anima_recovery_time", 0U)
    };
    character.restBonusCheckpoint = rset.Get<std::uint32_t>("rest_bonus_checkpoint");
    character.gmBadge             = rset.Get<std::uint8_t>("gm_badge") != 0U;
    character.headHidden          = rset.Get<std::uint8_t>("head_hidden") != 0U;
    character.mainHandHidden      = rset.Get<std::uint8_t>("main_hand_hidden") != 0U;
    character.actionQueueEnabled  = rset.Get<std::uint8_t>("action_queue_enabled") != 0U;
    // A return point needs all five columns; a partial one is ignored.
    if (!rset.IsNull("content_return_zone_id") && !rset.IsNull("content_return_x") &&
        !rset.IsNull("content_return_y") && !rset.IsNull("content_return_z") &&
        !rset.IsNull("content_return_rotation") && rset.Get<std::uint32_t>("content_return_zone_id") != 0)
    {
        character.contentReturn = CharacterContentReturn{
            rset.Get<std::uint32_t>("content_return_zone_id"),
            CharacterPosition{
                rset.Get<double>("content_return_x"),
                rset.Get<double>("content_return_y"),
                rset.Get<double>("content_return_z"),
                rset.Get<double>("content_return_rotation") }
        };
    }
    return character;
}

[[nodiscard]] CharacterRepositoryError applySingleRow(
    db::ResultSet&                                                       rset,
    const std::function<CharacterRepositoryError(const db::ResultSet&)>& apply)
{
    if (!rset.Next())
    {
        return CharacterRepositoryError::None;
    }

    return apply(rset);
}

[[nodiscard]] CharacterRepositoryError applyClassLevels(CharacterCore& character, db::ResultSet& rset)
{
    if (!rset.Next())
    {
        return CharacterRepositoryError::NotFound;
    }

    std::optional<CharacterClassLevels> levels = makeClassLevels(rset);
    if (!levels.has_value())
    {
        return CharacterRepositoryError::InvalidRow;
    }

    character.classLevels = *levels;
    std::optional<std::uint16_t> activeLevel =
        character.classLevels.GetLevelForClassId(character.parameters.mainSkill);
    if (activeLevel.has_value() && *activeLevel != 0)
    {
        character.parameters.mainSkillLevel = *activeLevel;
    }

    return CharacterRepositoryError::None;
}

[[nodiscard]] CharacterRepositoryError applyClassExperience(CharacterCore& character, db::ResultSet& rset)
{
    return applySingleRow(
        rset,
        [&](const db::ResultSet& row) -> CharacterRepositoryError
        {
            std::optional<CharacterClassExperience> experience = makeClassExperience(row);
            if (!experience.has_value())
            {
                return CharacterRepositoryError::InvalidRow;
            }

            character.classExperience = *experience;
            return CharacterRepositoryError::None;
        });
}

[[nodiscard]] CharacterRepositoryError applyCharacterAttributeAllocation(
    CharacterAttributeAllocation& allocation,
    db::ResultSet&                rset)
{
    return applySingleRow(
        rset,
        [&](const db::ResultSet& row) -> CharacterRepositoryError
        {
            std::optional<CharacterAttributeAllocation> loaded = makeCharacterAttributeAllocation(row);
            if (!loaded.has_value())
            {
                return CharacterRepositoryError::InvalidRow;
            }

            allocation = *loaded;
            return CharacterRepositoryError::None;
        });
}

[[nodiscard]] CharacterRepositoryError applyAppearance(CharacterCore& character, db::ResultSet& rset)
{
    return applySingleRow(
        rset,
        [&](const db::ResultSet& row) -> CharacterRepositoryError
        {
            std::optional<CharacterAppearance> appearance = makeAppearance(row, character.tribe);
            if (!appearance.has_value())
            {
                return CharacterRepositoryError::InvalidRow;
            }

            character.appearance = *appearance;
            return CharacterRepositoryError::None;
        });
}

[[nodiscard]] CharacterRepositoryError applyStatusEffects(CharacterCore& character, db::ResultSet& rset)
{
    std::vector<CharacterStatusEffect> statusEffects;

    while (rset.Next())
    {
        std::optional<CharacterStatusEffect> statusEffect = makeStatusEffect(rset);
        if (!statusEffect.has_value())
        {
            return CharacterRepositoryError::InvalidRow;
        }

        statusEffects.push_back(*statusEffect);
    }

    character.statusEffects = std::move(statusEffects);
    return CharacterRepositoryError::None;
}

[[nodiscard]] CharacterRepositoryError applyChocobo(CharacterCore& character, db::ResultSet& rset)
{
    return applySingleRow(
        rset,
        [&](const db::ResultSet& row) -> CharacterRepositoryError
        {
            std::optional<CharacterChocobo> chocobo = makeChocobo(row);
            if (!chocobo.has_value())
            {
                return CharacterRepositoryError::InvalidRow;
            }

            character.chocobo = *chocobo;
            return CharacterRepositoryError::None;
        });
}

[[nodiscard]] CharacterRepositoryError applyTimers(CharacterCore& character, db::ResultSet& rset)
{
    return applySingleRow(
        rset,
        [&](const db::ResultSet& row) -> CharacterRepositoryError
        {
            std::optional<CharacterTimers> timers = makeTimers(row);
            if (!timers.has_value())
            {
                return CharacterRepositoryError::InvalidRow;
            }

            character.timers = *timers;
            return CharacterRepositoryError::None;
        });
}

[[nodiscard]] CharacterRepositoryError applyHotbar(CharacterCore& character, db::ResultSet& rset)
{
    CharacterHotbar hotbar;
    hotbar.classId = character.parameters.mainSkill;

    while (rset.Next())
    {
        std::optional<CharacterHotbarEntry> entry = makeHotbarEntry(rset);
        if (!entry.has_value())
        {
            // Quarantine unsafe saved rows without changing persistent data or failing login.
            continue;
        }

        hotbar.entries.push_back(*entry);
    }

    character.hotbar = std::move(hotbar);
    return CharacterRepositoryError::None;
}

[[nodiscard]] CharacterRepositoryError applyScenarioQuests(CharacterCore& character, db::ResultSet& rset)
{
    std::vector<CharacterScenarioQuest> scenarioQuests;
    character.nextScenarioQuestRegistrationGeneration = 1;

    while (rset.Next())
    {
        std::optional<CharacterScenarioQuest> scenarioQuest = makeScenarioQuest(rset);
        if (!scenarioQuest.has_value())
        {
            return CharacterRepositoryError::InvalidRow;
        }

        character.RegisterScenarioQuest(*scenarioQuest);
        scenarioQuests.push_back(std::move(*scenarioQuest));
    }

    character.scenarioQuests = std::move(scenarioQuests);
    return CharacterRepositoryError::None;
}

[[nodiscard]] CharacterRepositoryError applyCompletedQuests(CharacterCore& character, db::ResultSet& rset)
{
    std::vector<std::uint32_t> completedQuests;

    while (rset.Next())
    {
        std::optional<std::uint32_t> completedQuest = makeCompletedQuest(rset);
        if (!completedQuest.has_value())
        {
            return CharacterRepositoryError::InvalidRow;
        }

        completedQuests.push_back(*completedQuest);
    }

    character.completedQuests = std::move(completedQuests);
    return CharacterRepositoryError::None;
}

[[nodiscard]] CharacterRepositoryError applyUnlockedAetherytes(CharacterCore& character, db::ResultSet& rset)
{
    std::vector<std::uint32_t> unlockedAetherytes;

    while (rset.Next())
    {
        std::optional<std::uint32_t> unlockedAetheryte = makeUnlockedAetheryte(rset);
        if (!unlockedAetheryte.has_value())
        {
            return CharacterRepositoryError::InvalidRow;
        }

        unlockedAetherytes.push_back(*unlockedAetheryte);
    }

    character.unlockedAetherytes = std::move(unlockedAetherytes);
    return CharacterRepositoryError::None;
}

[[nodiscard]] CharacterRepositoryError applyAcquiredCommands(CharacterCore& character, db::ResultSet& rset)
{
    std::vector<std::uint32_t> acquiredCommands;

    while (rset.Next())
    {
        std::optional<std::uint32_t> acquiredCommand = makeAcquiredCommand(rset);
        if (!acquiredCommand.has_value())
        {
            return CharacterRepositoryError::InvalidRow;
        }

        acquiredCommands.push_back(*acquiredCommand);
    }

    character.acquiredCommands = std::move(acquiredCommands);
    return CharacterRepositoryError::None;
}

[[nodiscard]] CharacterRepositoryError applyCharacterVars(
    CharacterCore& character,
    db::ResultSet& rset,
    std::uint32_t  now)
{
    std::vector<CharacterVar> vars;

    while (rset.Next())
    {
        std::optional<CharacterVar> var = makeCharacterVar(rset);
        if (!var.has_value())
        {
            return CharacterRepositoryError::InvalidRow;
        }

        if (var->expiry > 0 && var->expiry <= now)
        {
            continue;
        }

        vars.push_back(*var);
    }

    character.vars = std::move(vars);
    return CharacterRepositoryError::None;
}

[[nodiscard]] CharacterRepositoryError applyLocalGuildleves(CharacterCore& character, db::ResultSet& rset)
{
    std::vector<CharacterLocalGuildleve> localGuildleves;

    while (rset.Next())
    {
        std::optional<CharacterLocalGuildleve> localGuildleve = makeLocalGuildleve(rset);
        if (!localGuildleve.has_value())
        {
            return CharacterRepositoryError::InvalidRow;
        }

        if (std::any_of(localGuildleves.begin(), localGuildleves.end(), [&](const auto& existing)
                        {
                            return existing.slot == localGuildleve->slot;
                        }))
        {
            return CharacterRepositoryError::InvalidRow;
        }
        localGuildleves.push_back(*localGuildleve);
    }

    character.localGuildleves = std::move(localGuildleves);
    return CharacterRepositoryError::None;
}

[[nodiscard]] CharacterRepositoryError applyRegionalGuildleves(CharacterCore& character, db::ResultSet& rset)
{
    std::vector<CharacterRegionalGuildleve> regionalGuildleves;

    while (rset.Next())
    {
        std::optional<CharacterRegionalGuildleve> regionalGuildleve = DecodeRegionalGuildleve(rset);
        if (!regionalGuildleve.has_value())
        {
            return CharacterRepositoryError::InvalidRow;
        }

        if (std::any_of(regionalGuildleves.begin(), regionalGuildleves.end(), [&](const auto& existing)
                        {
                            return existing.slot == regionalGuildleve->slot || existing.guildleveId == regionalGuildleve->guildleveId;
                        }))
        {
            return CharacterRepositoryError::InvalidRow;
        }
        regionalGuildleves.push_back(*regionalGuildleve);
    }

    character.regionalGuildleves = std::move(regionalGuildleves);
    return CharacterRepositoryError::None;
}

[[nodiscard]] CharacterRepositoryError applyNpcLinkshells(CharacterCore& character, db::ResultSet& rset)
{
    std::vector<CharacterNpcLinkshell> npcLinkshells;

    while (rset.Next())
    {
        std::optional<CharacterNpcLinkshell> npcLinkshell = makeNpcLinkshell(rset);
        if (!npcLinkshell.has_value())
        {
            return CharacterRepositoryError::InvalidRow;
        }

        npcLinkshells.push_back(*npcLinkshell);
    }

    character.npcLinkshells = std::move(npcLinkshells);
    return CharacterRepositoryError::None;
}

[[nodiscard]] CharacterRepositoryError applyCompanion(CharacterCore& character, db::ResultSet& rset)
{
    return applySingleRow(
        rset,
        [&](const db::ResultSet& row) -> CharacterRepositoryError
        {
            std::optional<CharacterCompanion> companion = makeCompanion(row);
            if (!companion.has_value())
            {
                return CharacterRepositoryError::InvalidRow;
            }

            character.companion = *companion;
            return CharacterRepositoryError::None;
        });
}

[[nodiscard]] CharacterRepositoryError applyItemPackage(
    CharacterCore& character,
    db::ResultSet& rset,
    std::uint16_t  packageId)
{
    CharacterItemPackage itemPackage;
    itemPackage.packageId = packageId;

    while (rset.Next())
    {
        std::optional<CharacterInventoryItem> item = MakeInventoryItem(rset);
        if (!item.has_value())
        {
            return CharacterRepositoryError::InvalidRow;
        }

        itemPackage.items.push_back(*item);
    }

    character.itemPackages.push_back(std::move(itemPackage));
    return CharacterRepositoryError::None;
}

[[nodiscard]] CharacterRepositoryError applyEquipment(CharacterCore& character, db::ResultSet& rset)
{
    CharacterEquipment equipment;
    equipment.classId = character.parameters.mainSkill;

    while (rset.Next())
    {
        std::optional<CharacterEquipmentEntry> entry = makeEquipmentEntry(rset, character);
        if (!entry.has_value())
        {
            return CharacterRepositoryError::InvalidRow;
        }

        equipment.entries.push_back(*entry);
    }

    character.activeEquipment = std::move(equipment);
    return CharacterRepositoryError::None;
}

} // namespace

CharacterAttributeAllocationLoadResult LoadCharacterAttributeAllocation(
    const std::uint32_t characterId,
    const ClassId       classId)
{
    CharacterAttributeAllocationLoadResult result;
    std::unique_ptr<db::ResultSet>         rset = db::PreparedStmt(
        std::string(kGetCharacterAttributeAllocationSql),
        characterId,
        ClassIdValue<std::uint8_t>(classId));
    if (rset == nullptr)
    {
        result.error    = CharacterRepositoryError::QueryFailed;
        result.dbStatus = {
            db::DbError::QueryFailed,
            "character attribute allocation query failed"
        };
        return result;
    }

    result.error = applyCharacterAttributeAllocation(result.allocation, *rset);
    if (result.error != CharacterRepositoryError::None)
    {
        result.dbStatus = {
            db::DbError::QueryFailed,
            "character attribute allocation query returned an invalid row"
        };
    }
    return result;
}

namespace
{

// persistLoadRepairs false keeps the load read-only: expired vars and recovered
// anima stay in memory and nothing is written.
CharacterLoadResult loadCharacterCoreImpl(std::uint32_t characterId, bool persistLoadRepairs)
{
    std::unique_ptr<db::ResultSet> coreRset = db::PreparedStmt(std::string(kGetCharacterCoreSql), characterId);
    if (coreRset == nullptr)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character core query failed" }, std::nullopt };
    }

    if (!coreRset->Next())
    {
        return { CharacterRepositoryError::NotFound, {}, std::nullopt };
    }

    std::optional<CharacterCore> character = makeCharacterCore(*coreRset);
    if (!character.has_value())
    {
        return {
            CharacterRepositoryError::InvalidRow,
            { db::DbError::QueryFailed, "character core query returned an invalid row" },
            std::nullopt
        };
    }

    const std::uint64_t namespaceBase = makeServerItemIdNamespaceBase(characterId);

    std::unique_ptr<db::ResultSet> maxItemIdRset = db::PreparedStmt(
        std::string(kSelectMaxServerItemIdSql), namespaceBase, namespaceBase + 0xFFFFFFFFULL);
    if (maxItemIdRset == nullptr)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character max server item id query failed" }, std::nullopt };
    }
    maxItemIdRset->Next();
    character->nextGeneratedServerItemIdFloor =
        resolveGeneratedServerItemIdFloor(*maxItemIdRset, makeGeneratedServerItemIdFloor(characterId));

    std::unique_ptr<db::ResultSet> levelsRset = db::PreparedStmt(std::string(kGetCharacterClassLevelsSql), characterId);
    if (levelsRset == nullptr)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character class levels query failed" }, std::nullopt };
    }
    CharacterRepositoryError levelsError = applyClassLevels(*character, *levelsRset);
    if (levelsError != CharacterRepositoryError::None)
    {
        return { levelsError, { db::DbError::QueryFailed, "character class levels query returned an invalid row" }, std::nullopt };
    }
    std::unique_ptr<db::ResultSet> experienceRset = db::PreparedStmt(std::string(kGetCharacterClassExperienceSql), characterId);
    if (experienceRset == nullptr)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character class experience query failed" }, std::nullopt };
    }
    CharacterRepositoryError experienceError = applyClassExperience(*character, *experienceRset);
    if (experienceError != CharacterRepositoryError::None)
    {
        return { experienceError, { db::DbError::QueryFailed, "character class experience query returned an invalid row" }, std::nullopt };
    }

    const CharacterAttributeAllocationLoadResult attributeAllocation =
        LoadCharacterAttributeAllocation(characterId, character->parameters.mainSkill);
    if (!attributeAllocation.Succeeded())
    {
        return {
            attributeAllocation.error,
            attributeAllocation.dbStatus,
            std::nullopt
        };
    }
    character->attributeAllocation = attributeAllocation.allocation;
    // Validate growth on a copy so saved pools and deferred maxima remain
    // intact until the runtime applies equipment policy.
    CharacterCore projectedCharacter = *character;
    if (!RecalculatePlayerParameters(projectedCharacter))
    {
        const std::string context =
            "character growth inputs are invalid: tribe=" +
            std::to_string(character->tribe) + ", class=" +
            std::to_string(ClassIdValue(character->parameters.mainSkill)) + ", job=" +
            std::to_string(ClassIdValue(character->currentJob)) + ", level=" +
            std::to_string(character->classLevels.GetLevelForClassId(
                                                     character->parameters.mainSkill)
                               .value_or(0));
        return {
            CharacterRepositoryError::InvalidRow,
            { db::DbError::QueryFailed, context },
            std::nullopt
        };
    }

    std::unique_ptr<db::ResultSet> appearanceRset = db::PreparedStmt(std::string(kGetCharacterAppearanceSql), characterId);
    if (appearanceRset == nullptr)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character appearance query failed" }, std::nullopt };
    }
    CharacterRepositoryError appearanceError = applyAppearance(*character, *appearanceRset);
    if (appearanceError != CharacterRepositoryError::None)
    {
        return { appearanceError, { db::DbError::QueryFailed, "character appearance query returned an invalid row" }, std::nullopt };
    }

    std::unique_ptr<db::ResultSet> statusEffectRset = db::PreparedStmt(std::string(kGetCharacterStatusEffectsSql), characterId);
    if (statusEffectRset == nullptr)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character status effects query failed" }, std::nullopt };
    }
    CharacterRepositoryError statusEffectError = applyStatusEffects(*character, *statusEffectRset);
    if (statusEffectError != CharacterRepositoryError::None)
    {
        return { statusEffectError, { db::DbError::QueryFailed, "character status effects query returned an invalid row" }, std::nullopt };
    }

    std::unique_ptr<db::ResultSet> chocoboRset = db::PreparedStmt(std::string(kGetCharacterRentalChocoboSql), characterId);
    if (chocoboRset == nullptr)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character chocobo query failed" }, std::nullopt };
    }
    CharacterRepositoryError chocoboError = applyChocobo(*character, *chocoboRset);
    if (chocoboError != CharacterRepositoryError::None)
    {
        return { chocoboError, { db::DbError::QueryFailed, "character chocobo query returned an invalid row" }, std::nullopt };
    }

    const std::uint32_t rentalNow    = static_cast<std::uint32_t>(std::time(nullptr));
    const std::uint32_t rentalExpiry = character->chocobo.rentalExpireTime;
    character->chocobo.RefreshRental(rentalNow);
    character->chocobo.rentalExpiredOnLoad = rentalExpiry != 0U && character->chocobo.rentalExpireTime == 0U;
    // The mounted actor state is never taken from the row. Dismounting clears the
    // stored expiry, so a running one restores the mount. A stored KO state wins.
    if (character->actorState == protocol::map::kSetActorStateMounted)
    {
        character->actorState = protocol::map::kSetActorStatePassive;
    }
    if (character->chocobo.rentalExpireTime != 0U)
    {
        if (character->actorState != protocol::map::kSetActorStateDead &&
            character->actorState != protocol::map::kSetActorStateDead2 &&
            character->actorState != kReturnRevivePendingActorState)
        {
            character->chocobo.mountState = kCharacterMountStateChocobo;
            character->actorState         = protocol::map::kSetActorStateMounted;
        }
    }

    std::unique_ptr<db::ResultSet> timerRset = db::PreparedStmt(std::string(kGetCharacterTimersSql), characterId);
    if (timerRset == nullptr)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character timers query failed" }, std::nullopt };
    }
    CharacterRepositoryError timerError = applyTimers(*character, *timerRset);
    if (timerError != CharacterRepositoryError::None)
    {
        return { timerError, { db::DbError::QueryFailed, "character timers query returned an invalid row" }, std::nullopt };
    }

    std::unique_ptr<db::ResultSet> hotbarRset = db::PreparedStmt(std::string(kGetCharacterHotbarSql), characterId, ClassIdValue<std::uint8_t>(character->parameters.mainSkill));
    if (hotbarRset == nullptr)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character hotbar query failed" }, std::nullopt };
    }
    CharacterRepositoryError hotbarError = applyHotbar(*character, *hotbarRset);
    if (hotbarError != CharacterRepositoryError::None)
    {
        return { hotbarError, { db::DbError::QueryFailed, "character hotbar query returned an invalid row" }, std::nullopt };
    }

    std::unique_ptr<db::ResultSet> scenarioQuestsRset = db::PreparedStmt(std::string(kGetCharacterScenarioQuestsSql), characterId);
    if (scenarioQuestsRset == nullptr)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character scenario quests query failed" }, std::nullopt };
    }
    CharacterRepositoryError scenarioQuestError = applyScenarioQuests(*character, *scenarioQuestsRset);
    if (scenarioQuestError != CharacterRepositoryError::None)
    {
        return { scenarioQuestError, { db::DbError::QueryFailed, "character scenario quests query returned an invalid row" }, std::nullopt };
    }

    std::unique_ptr<db::ResultSet> completedQuestsRset = db::PreparedStmt(std::string(kGetCharacterCompletedQuestsSql), characterId);
    if (completedQuestsRset == nullptr)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character completed quests query failed" }, std::nullopt };
    }
    CharacterRepositoryError completedQuestError = applyCompletedQuests(*character, *completedQuestsRset);
    if (completedQuestError != CharacterRepositoryError::None)
    {
        return { completedQuestError, { db::DbError::QueryFailed, "character completed quests query returned an invalid row" }, std::nullopt };
    }

    std::unique_ptr<db::ResultSet> aetherytesRset = db::PreparedStmt(std::string(kGetCharacterAetherytesSql), characterId);
    if (aetherytesRset == nullptr)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character aetherytes query failed" }, std::nullopt };
    }
    CharacterRepositoryError aetherytesError = applyUnlockedAetherytes(*character, *aetherytesRset);
    if (aetherytesError != CharacterRepositoryError::None)
    {
        return { aetherytesError, { db::DbError::QueryFailed, "character aetherytes query returned an invalid row" }, std::nullopt };
    }

    std::unique_ptr<db::ResultSet> commandsRset = db::PreparedStmt(std::string(kGetCharacterCommandsSql), characterId);
    if (commandsRset == nullptr)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character commands query failed" }, std::nullopt };
    }
    CharacterRepositoryError commandsError = applyAcquiredCommands(*character, *commandsRset);
    if (commandsError != CharacterRepositoryError::None)
    {
        return { commandsError, { db::DbError::QueryFailed, "character commands query returned an invalid row" }, std::nullopt };
    }

    std::unique_ptr<db::ResultSet> localGuildlevesRset = db::PreparedStmt(std::string(kGetCharacterLocalGuildlevesSql), characterId);
    if (localGuildlevesRset == nullptr)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character local guildleves query failed" }, std::nullopt };
    }
    CharacterRepositoryError localGuildleveError = applyLocalGuildleves(*character, *localGuildlevesRset);
    if (localGuildleveError != CharacterRepositoryError::None)
    {
        return { localGuildleveError, { db::DbError::QueryFailed, "character local guildleves query returned an invalid row" }, std::nullopt };
    }

    std::unique_ptr<db::ResultSet> regionalGuildlevesRset = db::PreparedStmt(std::string(kGetCharacterRegionalGuildlevesSql), characterId);
    if (regionalGuildlevesRset == nullptr)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character regional guildleves query failed" }, std::nullopt };
    }
    CharacterRepositoryError regionalGuildleveError = applyRegionalGuildleves(*character, *regionalGuildlevesRset);
    if (regionalGuildleveError != CharacterRepositoryError::None)
    {
        return { regionalGuildleveError, { db::DbError::QueryFailed, "character regional guildleves query returned an invalid row" }, std::nullopt };
    }

    std::unique_ptr<db::ResultSet> npcLinkshellsRset = db::PreparedStmt(std::string(kGetCharacterNpcLinkshellsSql), characterId);
    if (npcLinkshellsRset == nullptr)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character npc linkshells query failed" }, std::nullopt };
    }
    CharacterRepositoryError npcLinkshellError = applyNpcLinkshells(*character, *npcLinkshellsRset);
    if (npcLinkshellError != CharacterRepositoryError::None)
    {
        return { npcLinkshellError, { db::DbError::QueryFailed, "character npc linkshells query returned an invalid row" }, std::nullopt };
    }

    for (std::uint16_t packageId : kCharacterLoadedItemPackages)
    {
        std::unique_ptr<db::ResultSet> itemPackageRset = db::PreparedStmt(std::string(kGetCharacterItemPackageSql), characterId, packageId);
        if (itemPackageRset == nullptr)
        {
            return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character item package query failed" }, std::nullopt };
        }

        CharacterRepositoryError itemPackageError = applyItemPackage(*character, *itemPackageRset, packageId);
        if (itemPackageError != CharacterRepositoryError::None)
        {
            return { itemPackageError, { db::DbError::QueryFailed, "character item package query returned an invalid row" }, std::nullopt };
        }
    }

    std::unique_ptr<db::ResultSet> equipmentRset = db::PreparedStmt(std::string(kGetCharacterEquipmentSql), characterId, ClassIdValue<std::uint8_t>(character->parameters.mainSkill));
    if (equipmentRset == nullptr)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character equipment query failed" }, std::nullopt };
    }
    CharacterRepositoryError equipmentError = applyEquipment(*character, *equipmentRset);
    if (equipmentError != CharacterRepositoryError::None)
    {
        return { equipmentError, { db::DbError::QueryFailed, "character equipment query returned an invalid row" }, std::nullopt };
    }

    std::unique_ptr<db::ResultSet> companionRset = db::PreparedStmt(std::string(kGetCharacterCompanionSql), characterId);
    if (companionRset == nullptr)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character companion query failed" }, std::nullopt };
    }
    CharacterRepositoryError companionError = applyCompanion(*character, *companionRset);
    if (companionError != CharacterRepositoryError::None)
    {
        return { companionError, { db::DbError::QueryFailed, "character companion query returned an invalid row" }, std::nullopt };
    }

    const std::uint32_t nowSeconds = static_cast<std::uint32_t>(std::time(nullptr));

    if (persistLoadRepairs)
    {
        std::unique_ptr<db::ResultSet> deleteExpiredVarsRset =
            db::PreparedStmt(std::string(kDeleteExpiredCharacterVarsSql), characterId, nowSeconds);
        if (deleteExpiredVarsRset == nullptr)
        {
            return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "delete expired character vars failed" }, std::nullopt };
        }
    }

    std::unique_ptr<db::ResultSet> varsRset = db::PreparedStmt(std::string(kGetCharacterVarsSql), characterId);
    if (varsRset == nullptr)
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character vars query failed" }, std::nullopt };
    }
    CharacterRepositoryError varsError = applyCharacterVars(*character, *varsRset, nowSeconds);
    if (varsError != CharacterRepositoryError::None)
    {
        return { varsError, { db::DbError::QueryFailed, "character vars query returned an invalid row" }, std::nullopt };
    }

    const CharacterAnimaRecovery anima = RecoverCharacterAnima(
        character->anima,
        character->animaRecoveryTime,
        nowSeconds);
    if (anima.anima != character->anima ||
        anima.recoveryTime != character->animaRecoveryTime)
    {
        character->anima             = anima.anima;
        character->animaRecoveryTime = anima.recoveryTime;
        if (persistLoadRepairs)
        {
            CharacterSaveResult animaSave = SaveCharacterAnima(
                character->id,
                character->anima,
                character->animaRecoveryTime);
            if (!animaSave.Succeeded())
            {
                return { CharacterRepositoryError::QueryFailed,
                         { db::DbError::QueryFailed, "character anima recovery save failed" },
                         std::nullopt };
            }
        }
    }

    return { CharacterRepositoryError::None, {}, std::move(character) };
}

} // namespace

CharacterLoadResult LoadCharacterCore(std::uint32_t characterId)
{
    return loadCharacterCoreImpl(characterId, true);
}

CharacterLoadResult LoadCharacterCoreReadOnly(std::uint32_t characterId)
{
    return loadCharacterCoreImpl(characterId, false);
}

CharacterLoadResult LoadCharacterInventoryCore(std::uint32_t characterId)
{
    const auto fail = [](CharacterRepositoryError error, std::string_view what) -> CharacterLoadResult
    {
        return { error, { db::DbError::QueryFailed, std::string(what) }, std::nullopt };
    };
    std::unique_ptr<db::ResultSet> coreRset = db::PreparedStmt(std::string(kGetCharacterCoreSql), characterId);
    if (coreRset == nullptr)
    {
        return fail(CharacterRepositoryError::QueryFailed, "character core query failed");
    }
    if (!coreRset->Next())
    {
        return { CharacterRepositoryError::NotFound, {}, std::nullopt };
    }
    std::optional<CharacterCore> character = makeCharacterCore(*coreRset);
    if (!character.has_value())
    {
        return fail(CharacterRepositoryError::InvalidRow, "character core query returned an invalid row");
    }

    const std::uint64_t            namespaceBase = makeServerItemIdNamespaceBase(characterId);
    std::unique_ptr<db::ResultSet> maxItemIdRset = db::PreparedStmt(
        std::string(kSelectMaxServerItemIdSql), namespaceBase, namespaceBase + 0xFFFFFFFFULL);
    if (maxItemIdRset == nullptr)
    {
        return fail(CharacterRepositoryError::QueryFailed, "character max server item id query failed");
    }
    maxItemIdRset->Next();
    character->nextGeneratedServerItemIdFloor =
        resolveGeneratedServerItemIdFloor(*maxItemIdRset, makeGeneratedServerItemIdFloor(characterId));

    std::unique_ptr<db::ResultSet> regionalRset = db::PreparedStmt(std::string(kGetCharacterRegionalGuildlevesSql), characterId);
    if (regionalRset == nullptr)
    {
        return fail(CharacterRepositoryError::QueryFailed, "character regional guildleves query failed");
    }
    if (const auto error = applyRegionalGuildleves(*character, *regionalRset); error != CharacterRepositoryError::None)
    {
        return fail(error, "character regional guildleves query returned an invalid row");
    }

    for (std::uint16_t packageId : kCharacterLoadedItemPackages)
    {
        std::unique_ptr<db::ResultSet> itemPackageRset = db::PreparedStmt(std::string(kGetCharacterItemPackageSql), characterId, packageId);
        if (itemPackageRset == nullptr)
        {
            return fail(CharacterRepositoryError::QueryFailed, "character item package query failed");
        }
        if (const auto error = applyItemPackage(*character, *itemPackageRset, packageId); error != CharacterRepositoryError::None)
        {
            return fail(error, "character item package query returned an invalid row");
        }
    }

    std::unique_ptr<db::ResultSet> equipmentRset = db::PreparedStmt(std::string(kGetCharacterEquipmentSql), characterId, ClassIdValue<std::uint8_t>(character->parameters.mainSkill));
    if (equipmentRset == nullptr)
    {
        return fail(CharacterRepositoryError::QueryFailed, "character equipment query failed");
    }
    if (const auto error = applyEquipment(*character, *equipmentRset); error != CharacterRepositoryError::None)
    {
        return fail(error, "character equipment query returned an invalid row");
    }
    return { CharacterRepositoryError::None, {}, std::move(character) };
}

std::optional<std::uint32_t> FindCharacterIdByAccountAndName(
    const std::string_view accountName,
    const std::string_view characterName)
{
    std::unique_ptr<db::ResultSet> rset =
        db::PreparedStmt(std::string(kFindCharacterIdByAccountAndNameSql), std::string(accountName), std::string(characterName));
    if (rset == nullptr || !rset->Next() || rset->IsNull("id"))
    {
        return std::nullopt;
    }
    return rset->Get<std::uint32_t>("id");
}

CharacterSaveResult SaveClassExperience(
    std::uint32_t                   characterId,
    const CharacterClassExperience& experience)
{
    return MakeSaveResult(
        db::PreparedStmt(
            std::string(kSaveCharacterClassExperienceSql),
            characterId,
            experience.pug,
            experience.gla,
            experience.mrd,
            experience.arc,
            experience.lnc,
            experience.thm,
            experience.cnj,
            experience.crp,
            experience.bsm,
            experience.arm,
            experience.gsm,
            experience.ltw,
            experience.wvr,
            experience.alc,
            experience.cul,
            experience.min,
            experience.btn,
            experience.fsh,
            experience.pug,
            experience.gla,
            experience.mrd,
            experience.arc,
            experience.lnc,
            experience.thm,
            experience.cnj,
            experience.crp,
            experience.bsm,
            experience.arm,
            experience.gsm,
            experience.ltw,
            experience.wvr,
            experience.alc,
            experience.cul,
            experience.min,
            experience.btn,
            experience.fsh),
        "save class experience failed");
}

CharacterSaveResult SaveClassLevels(
    std::uint32_t               characterId,
    const CharacterClassLevels& levels)
{
    return MakeSaveResult(
        db::PreparedStmt(
            std::string(kSaveCharacterClassLevelsSql),
            characterId,
            levels.pug,
            levels.gla,
            levels.mrd,
            levels.arc,
            levels.lnc,
            levels.thm,
            levels.cnj,
            levels.crp,
            levels.bsm,
            levels.arm,
            levels.gsm,
            levels.ltw,
            levels.wvr,
            levels.alc,
            levels.cul,
            levels.min,
            levels.btn,
            levels.fsh,
            levels.pug,
            levels.gla,
            levels.mrd,
            levels.arc,
            levels.lnc,
            levels.thm,
            levels.cnj,
            levels.crp,
            levels.bsm,
            levels.arm,
            levels.gsm,
            levels.ltw,
            levels.wvr,
            levels.alc,
            levels.cul,
            levels.min,
            levels.btn,
            levels.fsh),
        "save class levels failed");
}

CharacterSaveResult SaveRestedExperience(
    const std::uint32_t characterId,
    const std::uint32_t restBonus,
    const std::uint32_t checkpoint)
{
    return MakeSaveResult(
        db::PreparedStmt(
            std::string(kSaveRestedExperienceSql),
            restBonus,
            checkpoint,
            characterId),
        "save rested experience failed");
}

CharacterSaveResult SavePlayerPools(
    const std::uint32_t characterId,
    const std::uint16_t hp,
    const std::uint16_t mp,
    const bool          returnRevivePending)
{
    return MakeSaveResult(
        db::PreparedStmt(
            std::string(kSavePlayerPoolsSql),
            hp,
            mp,
            static_cast<std::uint32_t>(hp == 0U ? 1U : 0U),
            static_cast<std::uint32_t>(returnRevivePending ? kReturnRevivePendingActorState : protocol::map::kSetActorStateDead),
            protocol::map::kSetActorStateDead,
            protocol::map::kSetActorStateDead2,
            static_cast<std::uint32_t>(kReturnRevivePendingActorState),
            protocol::map::kSetActorStatePassive,
            characterId),
        "save player pools failed");
}

CharacterSaveResult SaveExperienceProgressBatch(
    const std::span<const CharacterExperienceProgress> progress)
{
    if (progress.empty())
    {
        return {};
    }
    if (!db::TransactionStart())
    {
        return { CharacterRepositoryError::TransactionFailed,
                 { db::DbError::TransactionFailed, "experience transaction start failed" },
                 0 };
    }

    // A superseded login's award is dropped; the others in the batch still land.
    std::vector<CharacterExperienceProgress> current;
    current.reserve(progress.size());
    for (const CharacterExperienceProgress& entry : progress)
    {
        const CharacterSessionOwnership ownership = LockCharacterSessionOwnership(entry.characterId);
        if (ownership == CharacterSessionOwnership::Unavailable)
        {
            static_cast<void>(db::TransactionRollback());
            return { CharacterRepositoryError::QueryFailed,
                     { db::DbError::QueryFailed, "experience session ownership read failed" },
                     0 };
        }
        if (ownership == CharacterSessionOwnership::Superseded)
        {
            ShowWarningFmt("Dropped experience for character {} from a superseded login", entry.characterId);
            continue;
        }
        current.push_back(entry);
    }

    CharacterSaveResult result = SaveExperienceProgressInCurrentTransaction(current);
    if (!result.Succeeded())
    {
        static_cast<void>(db::TransactionRollback());
        return result;
    }
    if (!db::TransactionCommit())
    {
        static_cast<void>(db::TransactionRollback());
        return { CharacterRepositoryError::TransactionFailed,
                 { db::DbError::TransactionFailed, "experience transaction commit failed" },
                 0 };
    }
    return result;
}

CharacterSaveResult SaveExperienceProgressInCurrentTransaction(
    const std::span<const CharacterExperienceProgress> progress)
{
    CharacterSaveResult result;
    for (const CharacterExperienceProgress& entry : progress)
    {
        result = SaveClassExperience(entry.characterId, entry.experience);
        if (result.Succeeded() && entry.levelsChanged)
        {
            result = SaveClassLevels(entry.characterId, entry.levels);
        }
        if (result.Succeeded())
        {
            result = SaveRestedExperience(
                entry.characterId,
                entry.restBonus,
                entry.checkpoint);
        }
        if (result.Succeeded() && entry.manualStatus)
        {
            const CharacterStatusEffect& row = *entry.manualStatus;
            result                           = MakeSaveResult(
                db::PreparedStmt(std::string(kSavePlayerStatusEffectSql),
                                 entry.characterId,
                                 row.statusId,
                                 row.magnitude,
                                 row.duration,
                                 row.tick,
                                 row.tier,
                                 row.extra),
                "save manual status failed");
        }
        if (!result.Succeeded())
        {
            break;
        }
    }
    return result;
}

CharacterSaveResult SaveCharacterAttributeAllocation(
    std::uint32_t                       characterId,
    ClassId                             classId,
    const CharacterAttributeAllocation& allocation)
{
    if (allocation.AllZero())
    {
        return MakeSaveResult(
            db::PreparedStmt(
                std::string(kDeleteCharacterAttributeAllocationSql),
                characterId,
                ClassIdValue<std::uint8_t>(classId)),
            "delete character attribute allocation failed");
    }

    return MakeSaveResult(
        db::PreparedStmt(
            std::string(kSaveCharacterAttributeAllocationSql),
            characterId,
            ClassIdValue<std::uint8_t>(classId),
            allocation.strength,
            allocation.vitality,
            allocation.dexterity,
            allocation.intelligence,
            allocation.mind,
            allocation.piety,
            allocation.strength,
            allocation.vitality,
            allocation.dexterity,
            allocation.intelligence,
            allocation.mind,
            allocation.piety),
        "save character attribute allocation failed");
}

CharacterSaveResult SavePlayerClassJob(
    std::uint32_t                          characterId,
    ClassId                                classId,
    ClassId                                jobId,
    std::span<const CharacterHotbarChange> hotbarChanges,
    const CharacterClassLevels*            initializedLevels)
{
    const bool transactionRequired = !hotbarChanges.empty() || initializedLevels != nullptr;
    if (transactionRequired && !db::TransactionStart())
    {
        return { CharacterRepositoryError::TransactionFailed,
                 { db::DbError::TransactionFailed, "class hotbar transaction start failed" },
                 0 };
    }
    CharacterSaveResult result = MakeSaveResult(
        db::PreparedStmt(
            std::string(kSavePlayerClassJobSql),
            ClassIdValue<std::uint8_t>(classId),
            ClassIdValue<std::uint8_t>(jobId),
            characterId),
        "save player class and job failed");
    if (!transactionRequired)
    {
        return result;
    }
    if (result.Succeeded() && initializedLevels != nullptr)
    {
        const CharacterSaveResult levels = SaveClassLevels(characterId, *initializedLevels);
        if (!levels.Succeeded())
        {
            result = levels;
        }
        else
        {
            result.rowsAffected += levels.rowsAffected;
        }
    }
    for (const CharacterHotbarChange& operation : hotbarChanges)
    {
        if (!result.Succeeded())
        {
            break;
        }
        const CharacterSaveResult row = operation.commandId == 0U
                                            ? UnequipCommand(characterId, operation.classId, operation.hotbarSlot)
                                            : EquipCommand(characterId, operation.classId, operation.hotbarSlot, operation.commandId, operation.recastTime);
        if (!row.Succeeded())
        {
            result = row;
        }
        else
        {
            result.rowsAffected += row.rowsAffected;
        }
    }
    if (!result.Succeeded())
    {
        static_cast<void>(db::TransactionRollback());
        return result;
    }
    if (!db::TransactionCommit())
    {
        static_cast<void>(db::TransactionRollback());
        return { CharacterRepositoryError::TransactionFailed,
                 { db::DbError::TransactionFailed, "class hotbar transaction commit failed" },
                 0 };
    }
    return result;
}

CharacterSaveResult EquipCommand(
    std::uint32_t characterId,
    ClassId       classId,
    std::uint16_t hotbarSlot,
    std::uint32_t commandId,
    std::uint32_t recastTime)
{
    const std::uint32_t rawCommandId = commandId & 0xFFFFU;
    return MakeSaveResult(
        db::PreparedStmt(
            std::string(kEquipCharacterHotbarSql),
            characterId,
            ClassIdValue<std::uint8_t>(classId),
            hotbarSlot,
            rawCommandId,
            recastTime,
            rawCommandId,
            recastTime),
        "equip command failed");
}

CharacterSaveResult UnequipCommand(
    std::uint32_t characterId,
    ClassId       classId,
    std::uint16_t hotbarSlot)
{
    return MakeSaveResult(
        db::PreparedStmt(
            std::string(kUnequipCharacterHotbarSql),
            characterId,
            ClassIdValue<std::uint8_t>(classId),
            hotbarSlot),
        "unequip command failed");
}

CharacterSaveResult ClearCharacterHotbarRecasts(std::uint32_t characterId)
{
    return MakeSaveResult(
        db::PreparedStmt(std::string(kClearCharacterHotbarRecastsSql), characterId),
        "clear hotbar recasts failed");
}

CharacterSaveResult SaveCharacterHotbarBatch(
    const std::uint32_t                          characterId,
    const std::span<const CharacterHotbarChange> operations)
{
    if (!db::TransactionStart())
    {
        return { CharacterRepositoryError::TransactionFailed,
                 { db::DbError::TransactionFailed, "hotbar transaction start failed" },
                 0 };
    }

    CharacterSaveResult result;
    for (const CharacterHotbarChange& operation : operations)
    {
        result = operation.commandId == 0U
                     ? UnequipCommand(characterId, operation.classId, operation.hotbarSlot)
                     : EquipCommand(
                           characterId,
                           operation.classId,
                           operation.hotbarSlot,
                           operation.commandId,
                           operation.recastTime);
        if (!result.Succeeded())
        {
            break;
        }
    }

    if (!result.Succeeded())
    {
        static_cast<void>(db::TransactionRollback());
        return result;
    }

    if (!db::TransactionCommit())
    {
        static_cast<void>(db::TransactionRollback());
        return { CharacterRepositoryError::TransactionFailed,
                 { db::DbError::TransactionFailed, "hotbar transaction commit failed" },
                 0 };
    }

    return result;
}

CharacterSaveResult SaveAetheryteUnlock(std::uint32_t characterId, std::uint32_t aetheryteId)
{
    return MakeSaveResult(
        db::PreparedStmt(std::string(kSaveCharacterAetheryteSql), characterId, aetheryteId),
        "save aetheryte unlock failed");
}

CharacterSaveResult SaveAcquiredCommand(std::uint32_t characterId, std::uint32_t commandId)
{
    return MakeSaveResult(
        db::PreparedStmt(std::string(kSaveCharacterCommandSql), characterId, commandId),
        "save acquired command failed");
}

CharacterSaveResult SaveHomePoint(std::uint32_t characterId, std::uint32_t aetheryteId)
{
    return MakeSaveResult(
        db::PreparedStmt(std::string(kSaveHomePointSql), aetheryteId, characterId),
        "save home point failed");
}

CharacterSaveResult SaveHomePointInn(std::uint32_t characterId, std::uint8_t innId)
{
    return MakeSaveResult(
        db::PreparedStmt(std::string(kSaveHomePointInnSql), innId, characterId),
        "save inn home point failed");
}

CharacterSaveResult SaveGmBadge(std::uint32_t characterId, bool enabled)
{
    return MakeSaveResult(
        db::PreparedStmt(std::string(kSaveGmBadgeSql), enabled ? 1 : 0, characterId),
        "save gm badge failed");
}

CharacterSaveResult SaveGearVisibility(std::uint32_t characterId, bool headHidden, bool mainHandHidden)
{
    return MakeSaveResult(
        db::PreparedStmt(
            std::string(kSaveGearVisibilitySql), headHidden ? 1 : 0, mainHandHidden ? 1 : 0, characterId),
        "save gear visibility failed");
}

CharacterSaveResult SaveActionQueueEnabled(std::uint32_t characterId, bool enabled)
{
    return MakeSaveResult(
        db::PreparedStmt(std::string(kSaveActionQueueSql), enabled ? 1 : 0, characterId),
        "save action queue failed");
}

CharacterSaveResult WriteGrandCompanyRankInCurrentTransaction(
    std::uint32_t characterId,
    std::uint32_t expectedAllegiance,
    std::uint32_t company,
    std::uint32_t expectedRank,
    std::uint32_t rank)
{
    if (company < 1U || company > 3U ||
        (expectedAllegiance != 0U && expectedAllegiance != company) ||
        !IsValidGrandCompany(company, expectedRank) || !IsValidGrandCompany(company, rank))
    {
        return { CharacterRepositoryError::InvalidRow, {}, 0 };
    }
    auto result = MakeSaveResult(
        db::PreparedStmt(std::string(kSaveGuardedGrandCompanyRankSql[company - 1U]),
                         company,
                         rank,
                         characterId,
                         expectedAllegiance,
                         expectedRank),
        "guarded grand company rank write failed");
    if (result.Succeeded() && result.rowsAffected != 1U)
    {
        return { CharacterRepositoryError::InvalidRow, {}, result.rowsAffected };
    }
    return result;
}

CharacterSaveResult SetCharacterGrandCompany(
    CharacterCore& character,
    std::uint32_t  company,
    std::uint32_t  rank)
{
    if (!IsValidGrandCompany(company, rank))
    {
        return { CharacterRepositoryError::InvalidRow,
                 { db::DbError::QueryFailed, "invalid grand company or rank" },
                 0 };
    }

    const auto          current  = static_cast<std::uint8_t>(company);
    const auto          value    = static_cast<std::uint8_t>(rank);
    const std::uint8_t  limsa    = company == 1U ? value : character.gcRankLimsa;
    const std::uint8_t  gridania = company == 2U ? value : character.gcRankGridania;
    const std::uint8_t  uldah    = company == 3U ? value : character.gcRankUldah;
    CharacterSaveResult result   = MakeSaveResult(
        db::PreparedStmt(std::string(kSaveGrandCompanySql), current, limsa, gridania, uldah, character.id),
        "save grand company failed");
    if (result.Succeeded())
    {
        character.gcCurrent      = current;
        character.gcRankLimsa    = limsa;
        character.gcRankGridania = gridania;
        character.gcRankUldah    = uldah;
    }
    return result;
}

CharacterSaveResult InductCharacterGrandCompanyRecruit(CharacterCore& character, std::uint32_t company, bool& changed)
{
    return InductGrandCompanyRecruitInCurrentTransaction(character, company, changed);
}

CharacterSaveResult InductGrandCompanyRecruitInCurrentTransaction(CharacterCore& character, std::uint32_t company, bool& changed)
{
    changed = false;
    if (!IsValidGrandCompanyRecruit(character, company))
    {
        return { CharacterRepositoryError::InvalidRow,
                 { db::DbError::QueryFailed, "invalid grand company recruit admission" },
                 0 };
    }
    std::uint8_t& rank = company == 1U ? character.gcRankLimsa : company == 2U ? character.gcRankGridania
                                                                               : character.gcRankUldah;
    if (rank != 0U)
    {
        return {};
    }
    const std::uint8_t  limsa    = company == 1U ? 127U : character.gcRankLimsa;
    const std::uint8_t  gridania = company == 2U ? 127U : character.gcRankGridania;
    const std::uint8_t  uldah    = company == 3U ? 127U : character.gcRankUldah;
    CharacterSaveResult result   = MakeSaveResult(
        db::PreparedStmt(std::string(kSaveGrandCompanySql), character.gcCurrent, limsa, gridania, uldah, character.id),
        "save grand company recruit failed");
    if (result.Succeeded())
    {
        rank    = 127U;
        changed = true;
    }
    return result;
}

CharacterSaveResult SaveChocoboRental(std::uint32_t characterId, std::uint32_t expiry)
{
    return MakeSaveResult(
        db::PreparedStmt(std::string(kSaveChocoboRentalSql), characterId, expiry, expiry),
        "save chocobo rental failed");
}

CharacterSaveResult SavePlayerPosition(const CharacterCore& character, const PositionSaveRouting routing)
{
    const CharacterContentReturn returnPoint = character.contentReturn.value_or(CharacterContentReturn{});
    // The session-end save inside content names the return zone as the
    // destination so the next login lands on the map that hosts the return
    // point. A live save keeps destination_zone_id for the world's route.
    const bool          routeToReturn   = routing == PositionSaveRouting::SessionEnd &&
                                          character.destinationZoneId == 0 && returnPoint.zoneId != 0;
    const std::uint32_t destinationZone = routeToReturn ? returnPoint.zoneId : character.destinationZoneId;
    const std::uint8_t  destinationSpawn =
        routeToReturn ? kContentReturnSpawnType : character.destinationSpawnType;
    return MakeSaveResult(
        db::PreparedStmt(
            std::string(kSavePlayerPositionSql),
            character.position.x,
            character.position.y,
            character.position.z,
            character.position.rotation,
            destinationZone,
            destinationSpawn,
            character.currentZoneId,
            privateAreaBindValue(character),
            privateAreaTypeBindValue(character),
            returnPoint.zoneId,
            returnPoint.zoneId,
            returnPoint.position.x,
            returnPoint.zoneId,
            returnPoint.position.y,
            returnPoint.zoneId,
            returnPoint.position.z,
            returnPoint.zoneId,
            returnPoint.position.rotation,
            character.id),
        "save player position failed");
}

CharacterSaveResult SavePlayerPlayTime(
    std::uint32_t characterId,
    std::uint32_t playTime)
{
    return MakeSaveResult(
        db::PreparedStmt(std::string(kSavePlayerPlayTimeSql), playTime, characterId),
        "save player play time failed");
}

CharacterSaveResult SaveCharacterAnima(
    std::uint32_t characterId,
    std::uint8_t  anima,
    std::uint32_t recoveryTime)
{
    return MakeSaveResult(
        db::PreparedStmt(
            std::string(kSaveCharacterAnimaSql),
            std::min<std::uint8_t>(anima, kCharacterAnimaCap),
            recoveryTime,
            characterId),
        "save character anima failed");
}

CharacterSaveResult SaveCharacterReturnTimer(
    std::uint32_t characterId,
    std::uint32_t returnTime)
{
    return MakeSaveResult(
        db::PreparedStmt(
            std::string(kSaveCharacterReturnTimerSql),
            characterId,
            returnTime),
        "save character return timer failed");
}

CharacterSaveResult SaveCharacterBehestTimer(
    std::uint32_t characterId,
    std::uint32_t endpoint)
{
    return MakeSaveResult(
        db::PreparedStmt(
            std::string(kSaveCharacterBehestTimerSql),
            characterId,
            endpoint),
        "save character behest timer failed");
}

CharacterSaveResult RestoreCharacterBehestTimer(
    std::uint32_t characterId,
    std::uint32_t endpoint,
    std::uint32_t replaced)
{
    return MakeSaveResult(
        db::PreparedStmt(
            std::string(kRestoreCharacterBehestTimerSql),
            endpoint,
            characterId,
            replaced),
        "restore character behest timer failed");
}

CharacterSaveResult SaveCharacterSkirmishTimer(
    std::uint32_t characterId,
    std::uint32_t endpoint)
{
    return MakeSaveResult(
        db::PreparedStmt(
            std::string(kSaveCharacterSkirmishTimerSql),
            characterId,
            endpoint),
        "save character skirmish timer failed");
}

CharacterSaveResult SaveCharacterContentTimer(
    std::uint32_t      characterId,
    CharacterTimerSlot slot,
    std::uint32_t      endpoint)
{
    const std::string column = kTimerColumns.at(static_cast<std::size_t>(slot));
    return MakeSaveResult(
        db::PreparedStmt(
            "INSERT INTO chara_timers (character_id, " + column + ") VALUES (?, ?) "
                                                                  "ON DUPLICATE KEY UPDATE " +
                column + " = GREATEST(COALESCE(" + column + ", 0), VALUES(" + column + "))",
            characterId,
            endpoint),
        "save character content timer failed");
}

std::vector<AchievementProgressChange> MobKillAchievementChanges()
{
    // xivl-client-data:manifests/tables.json achievement.csv rows 101-107, col 1; xtx_achievement.csv col 9.
    constexpr std::array<std::uint32_t, 7> thresholds{ 100, 500, 1000, 5000, 10000, 50000, 100000 };
    std::vector<AchievementProgressChange> changes;
    for (std::size_t index = 0; index < thresholds.size(); ++index)
    {
        changes.push_back({ 101U + static_cast<std::uint32_t>(index), 1, 0, thresholds[index], true });
    }
    return changes;
}

std::vector<AchievementProgressChange> ClassLevelAchievementChanges(
    ClassId classId, const CharacterClassLevels& levels)
{
    struct ClassAchievements
    {
        ClassId       classId;
        std::uint32_t firstId;
    };

    // xivl-client-data:manifests/tables.json xtx_achievement.csv col 9: each class has level 10/20/30/40/50 milestones.
    constexpr std::array<ClassAchievements, 18> classes{ { { ClassId::Gla, 201 }, { ClassId::Pug, 206 }, { ClassId::Mrd, 211 }, { ClassId::Lnc, 216 }, { ClassId::Arc, 221 }, { ClassId::Cnj, 227 }, { ClassId::Thm, 232 }, { ClassId::Crp, 239 }, { ClassId::Bsm, 244 }, { ClassId::Arm, 249 }, { ClassId::Gsm, 254 }, { ClassId::Ltw, 259 }, { ClassId::Wvr, 264 }, { ClassId::Alc, 269 }, { ClassId::Cul, 274 }, { ClassId::Min, 280 }, { ClassId::Btn, 285 }, { ClassId::Fsh, 290 } } };
    const std::uint16_t                         level = levels.GetLevelForClassId(classId).value_or(0);
    std::vector<AchievementProgressChange>      changes;
    for (const auto& entry : classes)
    {
        if (entry.classId != classId)
        {
            continue;
        }
        for (std::uint32_t index = 0; index < 5; ++index)
        {
            // The client maximum is one for these predicates, not the class level.
            changes.push_back({ entry.firstId + index, level >= (index + 1) * 10 ? 1U : 0U, 0, 1, false });
        }
    }
    if (changes.empty())
    {
        return changes;
    }

    // xivl-client-data:manifests/tables.json xtx_achievement.csv rows 226, 237, 238, 279, 295, col 9.
    const bool war   = levels.gla >= 50 && levels.pug >= 50 && levels.mrd >= 50 &&
                       levels.arc >= 50 && levels.lnc >= 50;
    const bool magic = levels.cnj >= 50 && levels.thm >= 50;
    const bool hand  = levels.crp >= 50 && levels.bsm >= 50 && levels.arm >= 50 && levels.gsm >= 50 &&
                       levels.ltw >= 50 && levels.wvr >= 50 && levels.alc >= 50 && levels.cul >= 50;
    const bool land  = levels.min >= 50 && levels.btn >= 50 && levels.fsh >= 50;
    changes.push_back({ 226, war ? 1U : 0U, 0, 1, false });
    changes.push_back({ 237, magic ? 1U : 0U, 0, 1, false });
    changes.push_back({ 238, war && magic ? 1U : 0U, 0, 1, false });
    changes.push_back({ 279, hand ? 1U : 0U, 0, 1, false });
    changes.push_back({ 295, land ? 1U : 0U, 0, 1, false });
    return changes;
}

std::vector<AchievementProgressChange> LevequestAchievementChanges(const LevequestKind completed, const std::uint32_t gil)
{
    // xivl-client-data:manifests/tables.json achievement.csv rows 401-406 and 1014-1031, col 1; xtx_achievement.csv.
    constexpr std::array<std::uint32_t, 6> gilThresholds{ 1000, 10000, 100000, 1000000, 10000000, 100000000 };
    constexpr std::array<std::uint32_t, 7> countThresholds{ 10, 50, 100, 500, 1000, 5000, 10000 };
    std::vector<AchievementProgressChange> changes;
    const auto                             addTiers = [&changes](std::uint32_t firstId, std::span<const std::uint32_t> thresholds, std::uint32_t progress)
    {
        for (std::size_t index = 0; index < thresholds.size(); ++index)
        {
            changes.push_back({ firstId + static_cast<std::uint32_t>(index), progress, 0, thresholds[index], true });
        }
    };
    switch (completed)
    {
        case LevequestKind::Regional:
            addTiers(1014, countThresholds, 1);
            break;
        case LevequestKind::Local:
            addTiers(1021, countThresholds, 1);
            break;
        case LevequestKind::Faction:
            // Faction levequests have four tiers.
            addTiers(1028, std::span{ countThresholds }.first(4), 1);
            break;
        case LevequestKind::None:
            break;
    }
    if (gil != 0)
    {
        addTiers(401, gilThresholds, gil);
    }
    return changes;
}

CharacterSaveResult SaveCharacterAchievementProgressInCurrentTransaction(
    std::uint32_t characterId, std::span<const AchievementProgressChange> changes, AchievementSaveResult& result)
{
    auto points = db::PreparedStmt("SELECT achievement_points FROM chara WHERE id = ?", characterId);
    if (!points || !points->Next() || points->IsNull("achievement_points"))
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "achievement points load failed" }, 0 };
    }
    result.points = points->Get<std::uint32_t>("achievement_points");
    for (const auto& change : changes)
    {
        // The transaction's chara row lock serializes this character's writers;
        // locking shared definition rows would serialize every kill server-wide.
        auto state = db::PreparedStmt(
            "SELECT achievement.reward_points, state.completed_at, "
            "COALESCE(state.progress, 0) AS progress, COALESCE(state.progress_flags, 0) AS progress_flags, "
            "EXISTS (SELECT 1 FROM chara_achievements WHERE character_id = ? AND achievement_id = ? AND completed_at IS NOT NULL) AS unlocked "
            "FROM achievement LEFT JOIN chara_achievements AS state "
            "ON state.achievement_id = achievement.achievement_id AND state.character_id = ? "
            "WHERE achievement.achievement_id = ?",
            characterId,
            AchievementCategory(change.achievementId),
            characterId,
            change.achievementId);
        if (!state || !state->Next() || state->IsNull("reward_points"))
        {
            return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "achievement definition load failed" }, 0 };
        }
        if (!state->IsNull("completed_at"))
        {
            continue;
        }
        const auto          prior    = state->Get<std::uint32_t>("progress");
        const auto          flags    = state->Get<std::uint32_t>("progress_flags") | change.listStepMask;
        const std::uint64_t count    = change.increment ? static_cast<std::uint64_t>(prior) + change.progress
                                                        : std::max(prior, change.progress);
        const auto          progress = static_cast<std::uint32_t>(std::min<std::uint64_t>(count, INT32_MAX));
        const bool          earned   = change.requiredProgress > 0 && progress >= change.requiredProgress;
        const auto          saved    = bahamut::map::MakeSaveResult(db::PreparedStmt(
                                                                        "INSERT INTO chara_achievements (character_id, achievement_id, progress, progress_flags, completed_at) "
                                                                        "VALUES (?, ?, ?, ?, IF(?, UNIX_TIMESTAMP(), NULL)) ON DUPLICATE KEY UPDATE "
                                                                        "progress = VALUES(progress), progress_flags = VALUES(progress_flags), completed_at = VALUES(completed_at)",
                                                                        characterId,
                                                                        change.achievementId,
                                                                        progress,
                                                                        flags,
                                                                        earned),
                                                                    "achievement progress save failed");
        if (!saved.Succeeded())
        {
            return saved;
        }
        // A locked category records the completion; its unlock pays the points and notice.
        if (earned && state->Get<std::uint32_t>("unlocked") != 0)
        {
            result.earnedIds.push_back(change.achievementId);
            result.points = static_cast<std::uint32_t>(std::min<std::uint64_t>(
                static_cast<std::uint64_t>(result.points) + state->Get<std::uint32_t>("reward_points"), UINT32_MAX));
        }
    }
    if (result.earnedIds.empty())
    {
        return {};
    }
    return bahamut::map::MakeSaveResult(db::PreparedStmt(
                                            "UPDATE chara SET achievement_points = ? WHERE id = ?", result.points, characterId),
                                        "achievement points save failed");
}

AchievementSaveResult SaveCharacterAchievementProgress(
    std::uint32_t characterId, std::span<const AchievementProgressChange> changes)
{
    AchievementSaveResult result;
    if (changes.empty())
    {
        return result;
    }
    const auto saveProgress = [&]()
    {
        return SaveCharacterAchievementProgressInCurrentTransaction(characterId, changes, result);
    };
    const auto transaction = RunCharacterTransaction(characterId, saveProgress);
    result.save            = transaction.save;
    result.replyLost       = transaction.outcome == InventorySaveResult::Unknown;
    if (!result.save.Succeeded())
    {
        result.earnedIds.clear();
    }
    return result;
}

AchievementSaveResult SaveAchievementCategoryUnlock(
    std::uint32_t characterId, std::uint32_t categoryId)
{
    AchievementSaveResult result;
    const auto            saveUnlock = [&]() -> CharacterSaveResult
    {
        auto points = db::PreparedStmt("SELECT achievement_points FROM chara WHERE id = ?", characterId);
        if (!points || !points->Next() || points->IsNull("achievement_points"))
        {
            return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "achievement points load failed" }, 0 };
        }
        result.points = points->Get<std::uint32_t>("achievement_points");
        auto master   = db::PreparedStmt(
            "SELECT completed_at FROM chara_achievements WHERE character_id = ? AND achievement_id = ?",
            characterId,
            categoryId);
        if (!master)
        {
            return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "achievement category load failed" }, 0 };
        }
        if (master->Next() && !master->IsNull("completed_at"))
        {
            return {};
        }
        const auto saved = bahamut::map::MakeSaveResult(db::PreparedStmt(
                                                            "INSERT INTO chara_achievements (character_id, achievement_id, completed_at) "
                                                            "VALUES (?, ?, UNIX_TIMESTAMP()) ON DUPLICATE KEY UPDATE completed_at = VALUES(completed_at)",
                                                            characterId,
                                                            categoryId),
                                                        "achievement category save failed");
        if (!saved.Succeeded())
        {
            return saved;
        }
        auto held = db::PreparedStmt(
            "SELECT chara_achievements.achievement_id, achievement.reward_points FROM chara_achievements "
            "INNER JOIN achievement ON chara_achievements.achievement_id = achievement.achievement_id "
            "WHERE character_id = ? AND completed_at IS NOT NULL ORDER BY completed_at, chara_achievements.id",
            characterId);
        if (!held)
        {
            return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "achievement backlog load failed" }, 0 };
        }
        // The category notice goes first so the client holds its bit before the rest.
        result.earnedIds.push_back(categoryId);
        std::uint64_t total = result.points;
        while (held->Next())
        {
            const auto id = held->Get<std::uint32_t>("achievement_id");
            if (id == categoryId || AchievementCategory(id) != categoryId)
            {
                continue;
            }
            result.earnedIds.push_back(id);
            total += held->Get<std::uint32_t>("reward_points");
        }
        result.points = static_cast<std::uint32_t>(std::min<std::uint64_t>(total, UINT32_MAX));
        return bahamut::map::MakeSaveResult(db::PreparedStmt(
                                                "UPDATE chara SET achievement_points = ? WHERE id = ?", result.points, characterId),
                                            "achievement points save failed");
    };
    const auto transaction = RunCharacterTransaction(characterId, saveUnlock);
    result.save            = transaction.save;
    result.replyLost       = transaction.outcome == InventorySaveResult::Unknown;
    if (!result.save.Succeeded())
    {
        result.earnedIds.clear();
    }
    return result;
}

} // namespace bahamut::map
