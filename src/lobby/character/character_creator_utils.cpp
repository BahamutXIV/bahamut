#include "character/character_creator_utils.h"

#include "data/enums/class_name.h"
#include "data/enums/initial_town.h"
#include "data/enums/tribe.h"

#include <array>
#include <optional>
#include <string_view>
#include <vector>

namespace bahamut::lobby
{
namespace
{

using EquipmentSet = std::array<std::uint32_t, 22>;

// Creation equipment per class, from client-data boot_skillequip.csv (row id
// = 100 + class id), except the plain-undershirt classes
// (col 8 = 1184 in the CSV: mrd/crp/bsm plus min/fsh), which use 0 here so the
// body routes through GetUndershirtForTribe, since the class-keyed CSV cannot
// encode the per-tribe undershirt item.
[[nodiscard]] std::optional<EquipmentSet> GetEquipmentForClass(std::uint32_t charClass)
{
    switch (static_cast<ClassId>(charClass))
    {
        case ClassId::Pug:
            return EquipmentSet{ 60818432, 61867008, 0, 0, 0, 0, 0, 0, 10656, 10560, 1024, 25824, 6144, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        case ClassId::Gla:
            return EquipmentSet{ 79692890, 0, 0, 0, 0, 0, 0, 0, 31776, 4448, 1024, 25824, 6144, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        case ClassId::Mrd:
            return EquipmentSet{ 147850310, 0, 0, 0, 0, 0, 0, 23713, 0, 10016, 5472, 1152, 6144, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        case ClassId::Arc:
            return EquipmentSet{ 210764860, 236979210, 0, 0, 0, 231736320, 0, 0, 9888, 9984, 1024, 25824, 6144, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        case ClassId::Lnc:
            return EquipmentSet{ 168823858, 0, 0, 0, 0, 0, 0, 0, 13920, 7200, 1024, 10656, 6144, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        case ClassId::Thm:
            return EquipmentSet{ 294650980, 0, 0, 0, 0, 0, 0, 0, 7744, 5472, 1024, 5504, 4096, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        case ClassId::Cnj:
            return EquipmentSet{ 347079700, 0, 0, 0, 0, 0, 0, 0, 4448, 2240, 1024, 4416, 4096, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        case ClassId::Crp:
            return EquipmentSet{ 705692672, 0, 0, 0, 0, 0, 0, 0, 0, 10016, 10656, 9632, 2048, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        case ClassId::Bsm:
            return EquipmentSet{ 721421372, 0, 0, 0, 0, 0, 0, 0, 0, 2241, 2336, 2304, 2048, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        case ClassId::Arm:
            return EquipmentSet{ 737149962, 0, 0, 0, 0, 0, 0, 0, 32992, 2240, 1024, 2272, 2048, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        case ClassId::Gsm:
            return EquipmentSet{ 752878592, 0, 0, 0, 0, 0, 0, 0, 2368, 3424, 1024, 10656, 2048, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        case ClassId::Ltw:
            return EquipmentSet{ 768607252, 0, 0, 0, 0, 0, 0, 4448, 4449, 1792, 1024, 21888, 2048, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        case ClassId::Wvr:
            return EquipmentSet{ 784335922, 0, 0, 0, 0, 0, 0, 0, 5505, 5473, 1024, 5505, 2048, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        case ClassId::Alc:
            return EquipmentSet{ 800064522, 0, 0, 0, 0, 0, 0, 20509, 5504, 2241, 1024, 1152, 2048, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        case ClassId::Cul:
            return EquipmentSet{ 815793192, 0, 0, 0, 0, 0, 0, 5632, 34848, 1792, 1024, 25825, 2048, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        case ClassId::Min:
            return EquipmentSet{ 862979092, 0, 0, 0, 0, 0, 0, 0, 0, 2242, 6464, 6528, 14336, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        case ClassId::Btn:
            return EquipmentSet{ 878707732, 0, 0, 0, 0, 0, 0, 6304, 6624, 6560, 1024, 1152, 14336, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        case ClassId::Fsh:
            return EquipmentSet{ 894436372, 0, 0, 0, 0, 0, 0, 6400, 0, 9984, 1024, 6529, 14336, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        default:
            return std::nullopt;
    }
}

[[nodiscard]] std::uint32_t GetUndershirtForTribe(std::uint32_t tribe)
{
    switch (static_cast<Tribe>(tribe))
    {
        case Tribe::MidlanderMale:
        case Tribe::WildwoodMale:
        case Tribe::PlainsfolkMale:
        case Tribe::SeaWolfMale:
            return 1184;
        case Tribe::MidlanderFemale:
        case Tribe::KeeperOfTheMoonFemale:
        case Tribe::HellsguardMale:
            return 1186;
        case Tribe::HighlanderMale:
        case Tribe::DuskwightMale:
            return 1187;
        case Tribe::WildwoodFemale:
            return 1024;
        case Tribe::DuskwightFemale:
        case Tribe::DunesfolkFemale:
            return 1505;
        case Tribe::PlainsfolkFemale:
            return 1185;
        case Tribe::DunesfolkMale:
            return 1504;
        case Tribe::SeekerOfTheSunFemale:
            return 1216;
        default:
            return 0;
    }
}

[[nodiscard]] bool ApplyInitialTownPosition(protocol::lobby::CharaInfo& charaInfo)
{
    switch (static_cast<InitialTown>(charaInfo.initialTown))
    {
        case InitialTown::LimsaLominsa:
            charaInfo.zoneId = 193;
            charaInfo.x      = 0.016F;
            charaInfo.y      = 10.350F;
            charaInfo.z      = -36.910F;
            charaInfo.rot    = 0.025F;
            return true;
        case InitialTown::Gridania:
            charaInfo.zoneId = 166;
            charaInfo.x      = 369.543F;
            charaInfo.y      = 4.210F;
            charaInfo.z      = -706.107F;
            charaInfo.rot    = -1.267F;
            return true;
        case InitialTown::Uldah:
            charaInfo.zoneId = 184;
            charaInfo.x      = 5.364F;
            charaInfo.y      = 196.000F;
            charaInfo.z      = 133.656F;
            charaInfo.rot    = -2.849F;
            return true;
        default:
            return false;
    }
}

} // namespace

std::optional<std::string_view> GetClassNameForId(ClassId id)
{
    switch (id)
    {
        case ClassId::Pug:
            return "pug";
        case ClassId::Gla:
            return "gla";
        case ClassId::Mrd:
            return "mrd";
        case ClassId::Arc:
            return "arc";
        case ClassId::Lnc:
            return "lnc";
        case ClassId::Thm:
            return "thm";
        case ClassId::Cnj:
            return "cnj";
        case ClassId::Crp:
            return "crp";
        case ClassId::Bsm:
            return "bsm";
        case ClassId::Arm:
            return "arm";
        case ClassId::Gsm:
            return "gsm";
        case ClassId::Ltw:
            return "ltw";
        case ClassId::Wvr:
            return "wvr";
        case ClassId::Alc:
            return "alc";
        case ClassId::Cul:
            return "cul";
        case ClassId::Min:
            return "min";
        case ClassId::Btn:
            return "btn";
        case ClassId::Fsh:
            return "fsh";
        default:
            return std::nullopt;
    }
}

std::vector<std::uint32_t> GetLevelOneDefaultActionIdsForClass(std::uint32_t id)
{
    switch (static_cast<ClassId>(id))
    {
        case ClassId::Pug:
            return { 27110 };
        case ClassId::Gla:
            return { 27150 };
        case ClassId::Mrd:
            return { 27190 };
        case ClassId::Arc:
            return { 27259, 27258, 27228 };
        case ClassId::Lnc:
            return { 27269 };
        case ClassId::Thm:
            return { 27313 };
        case ClassId::Cnj:
            return { 27355 };
        default:
            return {};
    }
}

std::optional<protocol::lobby::CharaInfo> ApplyInitialCharacterCreateState(
    protocol::lobby::CharaInfo charaInfo)
{
    std::optional<EquipmentSet> equipment = GetEquipmentForClass(charaInfo.currentClass);
    if (!equipment.has_value() || !ApplyInitialTownPosition(charaInfo))
    {
        return std::nullopt;
    }

    charaInfo.weapon1 = (*equipment)[0];
    charaInfo.weapon2 = (*equipment)[1];
    charaInfo.head    = (*equipment)[7];
    charaInfo.body    = (*equipment)[8] != 0 ? (*equipment)[8] : GetUndershirtForTribe(charaInfo.tribe);
    charaInfo.legs    = (*equipment)[9];
    charaInfo.hands   = (*equipment)[10];
    charaInfo.feet    = (*equipment)[11];
    charaInfo.belt    = (*equipment)[12];

    charaInfo.appearance.mainHand = charaInfo.weapon1;
    charaInfo.appearance.offHand  = charaInfo.weapon2;
    charaInfo.appearance.head     = charaInfo.head;
    charaInfo.appearance.body     = charaInfo.body;
    charaInfo.appearance.legs     = charaInfo.legs;
    charaInfo.appearance.hands    = charaInfo.hands;
    charaInfo.appearance.feet     = charaInfo.feet;
    charaInfo.appearance.waist    = charaInfo.belt;

    return charaInfo;
}

} // namespace bahamut::lobby
