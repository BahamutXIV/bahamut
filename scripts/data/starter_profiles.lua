-----------------------------------
-- Starter Profiles
-- GENERATED from data/starter_profiles.yaml. Do not edit.
-----------------------------------

bahamut = bahamut or {}

bahamut.starterProfile =
{
    towns =
    {
        [bahamut.initialTown.LIMSA_LOMINSA] =
        {
            questId = bahamut.quest.mainScenario.SHAPELESS_MELODY,
            homepoint = bahamut.aetheryte.LIMSA_LOMINSA,
            zoneId = bahamut.zone.RHOTANO_SEA_193,
            startImmediately = true,
            position =
            {
                x = 0.016,
                y = 10.350,
                z = -36.910,
                rotation = 0.025,
            },
        },
        [bahamut.initialTown.GRIDANIA] =
        {
            questId = bahamut.quest.mainScenario.SUNDERED_SKIES,
            homepoint = bahamut.aetheryte.GRIDANIA,
            zoneId = bahamut.zone.CENTRAL_SHROUD_166,
            startImmediately = false,
            position =
            {
                x = 369.543,
                y = 4.210,
                z = -706.107,
                rotation = -1.267,
            },
        },
        [bahamut.initialTown.ULDAH] =
        {
            questId = bahamut.quest.mainScenario.FLOWERS_FOR_ALL,
            homepoint = bahamut.aetheryte.ULDAH,
            zoneId = bahamut.zone.ULDAH_184,
            startImmediately = true,
            position =
            {
                x = 5.364,
                y = 196.000,
                z = 133.656,
                rotation = -2.849,
            },
        },
    },
    townByZone =
    {
        [bahamut.zone.RHOTANO_SEA_193] = bahamut.initialTown.LIMSA_LOMINSA,
        [bahamut.zone.CENTRAL_SHROUD_166] = bahamut.initialTown.GRIDANIA,
        [bahamut.zone.ULDAH_184] = bahamut.initialTown.ULDAH,
    },
    classLoadouts =
    {
        [bahamut.classId.PUG] =
        {
            items =
            {
                bahamut.item.WEATHERED_HORA,
                bahamut.item.WEATHERED_SHIRT,
                bahamut.item.WEATHERED_SAROUEL_BROWN,
                bahamut.item.WEATHERED_SHOES_TAUPE,
                bahamut.item.WEATHERED_SURVIVAL_BELT,
            },
            quantities =
            {
                1,
                1,
                1,
                1,
                1,
            },
            equipmentSlots =
            {
                bahamut.equipmentSlot.MAIN_HAND,
                bahamut.equipmentSlot.BODY,
                bahamut.equipmentSlot.LEGS,
                bahamut.equipmentSlot.FEET,
                bahamut.equipmentSlot.WAIST,
            },
        },
        [bahamut.classId.GLA] =
        {
            items =
            {
                bahamut.item.WEATHERED_GLADIUS,
                bahamut.item.WEATHERED_TABARD,
                bahamut.item.WEATHERED_BREECHES_GREY,
                bahamut.item.WEATHERED_SHOES_TAUPE,
                bahamut.item.WEATHERED_SURVIVAL_BELT,
            },
            quantities =
            {
                1,
                1,
                1,
                1,
                1,
            },
            equipmentSlots =
            {
                bahamut.equipmentSlot.MAIN_HAND,
                bahamut.equipmentSlot.BODY,
                bahamut.equipmentSlot.LEGS,
                bahamut.equipmentSlot.FEET,
                bahamut.equipmentSlot.WAIST,
            },
        },
        [bahamut.classId.MRD] =
        {
            items =
            {
                bahamut.item.WEATHERED_WAR_AXE,
                bahamut.item.WEATHERED_BANDANA,
                bahamut.item.WEATHERED_KECKS_BROWN,
                bahamut.item.WEATHERED_HALFGLOVES,
                bahamut.item.WEATHERED_SURVIVAL_BELT,
            },
            quantities =
            {
                1,
                1,
                1,
                1,
                1,
            },
            equipmentSlots =
            {
                bahamut.equipmentSlot.MAIN_HAND,
                bahamut.equipmentSlot.HEAD,
                bahamut.equipmentSlot.LEGS,
                bahamut.equipmentSlot.HANDS,
                bahamut.equipmentSlot.WAIST,
            },
        },
        [bahamut.classId.ARC] =
        {
            items =
            {
                bahamut.item.WEATHERED_SHORTBOW,
                bahamut.item.WEATHERED_HUNTING_TUNIC_BROWN,
                bahamut.item.WEATHERED_KECKS_GREY,
                bahamut.item.WEATHERED_SHOES_TAUPE,
                bahamut.item.WEATHERED_SURVIVAL_BELT,
                bahamut.item.WARPED_ARROW,
            },
            quantities =
            {
                1,
                1,
                1,
                1,
                1,
                999,
            },
            equipmentSlots =
            {
                bahamut.equipmentSlot.MAIN_HAND,
                bahamut.equipmentSlot.BODY,
                bahamut.equipmentSlot.LEGS,
                bahamut.equipmentSlot.FEET,
                bahamut.equipmentSlot.WAIST,
                bahamut.equipmentSlot.PACK,
            },
        },
        [bahamut.classId.LNC] =
        {
            items =
            {
                bahamut.item.WEATHERED_SPEAR,
                bahamut.item.WEATHERED_ACTON_GREY,
                bahamut.item.WEATHERED_TIGHTS,
                bahamut.item.WEATHERED_CRAKOWS,
                bahamut.item.WEATHERED_SURVIVAL_BELT,
            },
            quantities =
            {
                1,
                1,
                1,
                1,
                1,
            },
            equipmentSlots =
            {
                bahamut.equipmentSlot.MAIN_HAND,
                bahamut.equipmentSlot.BODY,
                bahamut.equipmentSlot.LEGS,
                bahamut.equipmentSlot.FEET,
                bahamut.equipmentSlot.WAIST,
            },
        },
        [bahamut.classId.THM] =
        {
            items =
            {
                bahamut.item.WEATHERED_SCEPTER,
                bahamut.item.WEATHERED_ROBE,
                bahamut.item.WEATHERED_CHAUSSES,
                bahamut.item.WEATHERED_PATTENS,
                bahamut.item.WEATHERED_SATCHEL_BELT,
            },
            quantities =
            {
                1,
                1,
                1,
                1,
                1,
            },
            equipmentSlots =
            {
                bahamut.equipmentSlot.MAIN_HAND,
                bahamut.equipmentSlot.BODY,
                bahamut.equipmentSlot.LEGS,
                bahamut.equipmentSlot.FEET,
                bahamut.equipmentSlot.WAIST,
            },
        },
        [bahamut.classId.CNJ] =
        {
            items =
            {
                bahamut.item.WEATHERED_CANE,
                bahamut.item.WEATHERED_DALMATICA,
                bahamut.item.WEATHERED_SLOPS_GREY,
                bahamut.item.WEATHERED_DUCKBILLS,
                bahamut.item.WEATHERED_SATCHEL_BELT,
            },
            quantities =
            {
                1,
                1,
                1,
                1,
                1,
            },
            equipmentSlots =
            {
                bahamut.equipmentSlot.MAIN_HAND,
                bahamut.equipmentSlot.BODY,
                bahamut.equipmentSlot.LEGS,
                bahamut.equipmentSlot.FEET,
                bahamut.equipmentSlot.WAIST,
            },
        },
        [bahamut.classId.CRP] =
        {
            items =
            {
                bahamut.item.WEATHERED_SAW,
                bahamut.item.WEATHERED_KECKS_BROWN,
                bahamut.item.WEATHERED_FINGERLESS_GLOVES,
                bahamut.item.WEATHERED_MOCCASINS,
                bahamut.item.WEATHERED_TOOL_BELT,
            },
            quantities =
            {
                1,
                1,
                1,
                1,
                1,
            },
            equipmentSlots =
            {
                bahamut.equipmentSlot.MAIN_HAND,
                bahamut.equipmentSlot.LEGS,
                bahamut.equipmentSlot.HANDS,
                bahamut.equipmentSlot.FEET,
                bahamut.equipmentSlot.WAIST,
            },
        },
        [bahamut.classId.BSM] =
        {
            items =
            {
                bahamut.item.WEATHERED_CROSS_PEIN_HAMMER,
                bahamut.item.WEATHERED_SLOPS_GREY,
                bahamut.item.WEATHERED_SMITHYS_GLOVES,
                bahamut.item.WEATHERED_THIGHBOOTS,
                bahamut.item.WEATHERED_TOOL_BELT,
            },
            quantities =
            {
                1,
                1,
                1,
                1,
                1,
            },
            equipmentSlots =
            {
                bahamut.equipmentSlot.MAIN_HAND,
                bahamut.equipmentSlot.LEGS,
                bahamut.equipmentSlot.HANDS,
                bahamut.equipmentSlot.FEET,
                bahamut.equipmentSlot.WAIST,
            },
        },
        [bahamut.classId.ARM] =
        {
            items =
            {
                bahamut.item.WEATHERED_DOMING_HAMMER,
                bahamut.item.WEATHERED_DOUBLET_VEST_GREY,
                bahamut.item.WEATHERED_SLOPS_BROWN,
                bahamut.item.WEATHERED_THIGHBOOTS_GREY,
                bahamut.item.WEATHERED_TOOL_BELT,
            },
            quantities =
            {
                1,
                1,
                1,
                1,
                1,
            },
            equipmentSlots =
            {
                bahamut.equipmentSlot.MAIN_HAND,
                bahamut.equipmentSlot.BODY,
                bahamut.equipmentSlot.LEGS,
                bahamut.equipmentSlot.FEET,
                bahamut.equipmentSlot.WAIST,
            },
        },
        [bahamut.classId.GSM] =
        {
            items =
            {
                bahamut.item.WEATHERED_CHASER_HAMMER,
                bahamut.item.WEATHERED_DOUBLET_YELLOW,
                bahamut.item.WEATHERED_TROUSERS,
                bahamut.item.WEATHERED_CRAKOWS,
                bahamut.item.WEATHERED_TOOL_BELT,
            },
            quantities =
            {
                1,
                1,
                1,
                1,
                1,
            },
            equipmentSlots =
            {
                bahamut.equipmentSlot.MAIN_HAND,
                bahamut.equipmentSlot.BODY,
                bahamut.equipmentSlot.LEGS,
                bahamut.equipmentSlot.FEET,
                bahamut.equipmentSlot.WAIST,
            },
        },
        [bahamut.classId.LTW] =
        {
            items =
            {
                bahamut.item.WEATHERED_HEAD_KNIFE,
                bahamut.item.WEATHERED_COIF_GREY,
                bahamut.item.WEATHERED_DALMATICA_GREY,
                bahamut.item.WEATHERED_JACKBOOTS_TAUPE,
                bahamut.item.WEATHERED_TOOL_BELT,
            },
            quantities =
            {
                1,
                1,
                1,
                1,
                1,
            },
            equipmentSlots =
            {
                bahamut.equipmentSlot.MAIN_HAND,
                bahamut.equipmentSlot.HEAD,
                bahamut.equipmentSlot.BODY,
                bahamut.equipmentSlot.FEET,
                bahamut.equipmentSlot.WAIST,
            },
        },
        [bahamut.classId.WVR] =
        {
            items =
            {
                bahamut.item.RUSTY_NEEDLE,
                bahamut.item.WEATHERED_GOWN_BEIGE,
                bahamut.item.WEATHERED_CHAUSSES_GREY,
                bahamut.item.WEATHERED_PATTENS_GREY,
                bahamut.item.WEATHERED_TOOL_BELT,
            },
            quantities =
            {
                1,
                1,
                1,
                1,
                1,
            },
            equipmentSlots =
            {
                bahamut.equipmentSlot.MAIN_HAND,
                bahamut.equipmentSlot.BODY,
                bahamut.equipmentSlot.LEGS,
                bahamut.equipmentSlot.FEET,
                bahamut.equipmentSlot.WAIST,
            },
        },
        [bahamut.classId.ALC] =
        {
            items =
            {
                bahamut.item.WEATHERED_ALEMBIC,
                bahamut.item.WEATHERED_SPECTACLES,
                bahamut.item.WEATHERED_GOWN_GREY,
                bahamut.item.WEATHERED_SLOPS_GREY,
                bahamut.item.WEATHERED_TOOL_BELT,
            },
            quantities =
            {
                1,
                1,
                1,
                1,
                1,
            },
            equipmentSlots =
            {
                bahamut.equipmentSlot.MAIN_HAND,
                bahamut.equipmentSlot.HEAD,
                bahamut.equipmentSlot.BODY,
                bahamut.equipmentSlot.LEGS,
                bahamut.equipmentSlot.WAIST,
            },
        },
        [bahamut.classId.CUL] =
        {
            items =
            {
                bahamut.item.WEATHERED_SKILLET,
                bahamut.item.WEATHERED_BERET_BEIGE,
                bahamut.item.WEATHERED_HALFROBE_BEIGE,
                bahamut.item.WEATHERED_SHOES,
                bahamut.item.WEATHERED_TOOL_BELT,
            },
            quantities =
            {
                1,
                1,
                1,
                1,
                1,
            },
            equipmentSlots =
            {
                bahamut.equipmentSlot.MAIN_HAND,
                bahamut.equipmentSlot.HEAD,
                bahamut.equipmentSlot.BODY,
                bahamut.equipmentSlot.FEET,
                bahamut.equipmentSlot.WAIST,
            },
        },
        [bahamut.classId.MIN] =
        {
            items =
            {
                bahamut.item.WEATHERED_PICKAXE,
                bahamut.item.WEATHERED_SLOPS_BEIGE,
                bahamut.item.WEATHERED_WORK_GLOVES,
                bahamut.item.WEATHERED_WORKBOOTS,
                bahamut.item.WEATHERED_FIELD_BELT,
            },
            quantities =
            {
                1,
                1,
                1,
                1,
                1,
            },
            equipmentSlots =
            {
                bahamut.equipmentSlot.MAIN_HAND,
                bahamut.equipmentSlot.LEGS,
                bahamut.equipmentSlot.HANDS,
                bahamut.equipmentSlot.FEET,
                bahamut.equipmentSlot.WAIST,
            },
        },
        [bahamut.classId.BTN] =
        {
            items =
            {
                bahamut.item.WEATHERED_HATCHET,
                bahamut.item.WEATHERED_SUN_HAT,
                bahamut.item.WEATHERED_JERKIN_BROWN,
                bahamut.item.WEATHERED_CULOTTES_GREY,
                bahamut.item.WEATHERED_FIELD_BELT,
            },
            quantities =
            {
                1,
                1,
                1,
                1,
                1,
            },
            equipmentSlots =
            {
                bahamut.equipmentSlot.MAIN_HAND,
                bahamut.equipmentSlot.HEAD,
                bahamut.equipmentSlot.BODY,
                bahamut.equipmentSlot.LEGS,
                bahamut.equipmentSlot.WAIST,
            },
        },
        [bahamut.classId.FSH] =
        {
            items =
            {
                bahamut.item.WEATHERED_FISHING_ROD,
                bahamut.item.WEATHERED_BEACH_HAT_BLUE,
                bahamut.item.WEATHERED_KECKS_GREY,
                bahamut.item.WEATHERED_WORKBOOTS_GREY,
                bahamut.item.WEATHERED_FIELD_BELT,
            },
            quantities =
            {
                1,
                1,
                1,
                1,
                1,
            },
            equipmentSlots =
            {
                bahamut.equipmentSlot.MAIN_HAND,
                bahamut.equipmentSlot.HEAD,
                bahamut.equipmentSlot.LEGS,
                bahamut.equipmentSlot.FEET,
                bahamut.equipmentSlot.WAIST,
            },
        },
    },
    guardianLoadouts =
    {
        [1] = bahamut.item.HALONES_RING,
        [2] = bahamut.item.MENPHINAS_RING,
        [3] = bahamut.item.THALIAKS_RING,
        [4] = bahamut.item.NYMEIAS_RING,
        [5] = bahamut.item.LLYMLAENS_RING,
        [6] = bahamut.item.OSCHONS_RING,
        [7] = bahamut.item.BYREGOTS_RING,
        [8] = bahamut.item.RHALGRS_RING,
        [9] = bahamut.item.AZEYMAS_RING,
        [10] = bahamut.item.NALDTHALS_RING,
        [11] = bahamut.item.NOPHICAS_RING,
        [12] = bahamut.item.ALTHYKS_RING,
    },
    tribeLoadouts =
    {
        [bahamut.tribe.MIDLANDER_MALE] =
        {
            bahamut.item.WELL_WORN_UNDERSHIRT,
            bahamut.item.WELL_WORN_HALFTIGHTS,
        },
        [bahamut.tribe.MIDLANDER_FEMALE] =
        {
            bahamut.item.WELL_WORN_BREASTCLOTH,
            bahamut.item.WELL_WORN_PAGNE,
        },
        [bahamut.tribe.HIGHLANDER_MALE] =
        {
            bahamut.item.WELL_WORN_CHESTBAND,
            bahamut.item.WELL_WORN_LOINGUARD_BROWN,
        },
        [bahamut.tribe.WILDWOOD_MALE] =
        {
            bahamut.item.WELL_WORN_UNDERSLEEVES,
            bahamut.item.WELL_WORN_BRAIES,
        },
        [bahamut.tribe.WILDWOOD_FEMALE] =
        {
            bahamut.item.WELL_WORN_BODICE,
            bahamut.item.WELL_WORN_STOCKINGS,
        },
        [bahamut.tribe.DUSKWIGHT_MALE] =
        {
            bahamut.item.WELL_WORN_UNDERSLEEVES_BROWN,
            bahamut.item.WELL_WORN_BRAIES_BROWN,
        },
        [bahamut.tribe.DUSKWIGHT_FEMALE] =
        {
            bahamut.item.WELL_WORN_BODICE_GREY,
            bahamut.item.WELL_WORN_STOCKINGS_GREY,
        },
        [bahamut.tribe.PLAINSFOLK_MALE] =
        {
            bahamut.item.WELL_WORN_CAMISE,
            bahamut.item.WELL_WORN_SHORTS,
        },
        [bahamut.tribe.PLAINSFOLK_FEMALE] =
        {
            bahamut.item.WELL_WORN_CAMISOLE_BROWN,
            bahamut.item.WELL_WORN_DRAWERS_BROWN,
        },
        [bahamut.tribe.DUNESFOLK_MALE] =
        {
            bahamut.item.WELL_WORN_CAMISE_BEIGE,
            bahamut.item.WELL_WORN_SHORTS_BEIGE,
        },
        [bahamut.tribe.DUNESFOLK_FEMALE] =
        {
            bahamut.item.WELL_WORN_CAMISOLE_GREY,
            bahamut.item.WELL_WORN_DRAWERS_GREY,
        },
        [bahamut.tribe.SEEKER_OF_THE_SUN_FEMALE] =
        {
            bahamut.item.WELL_WORN_HALFTOP,
            bahamut.item.WELL_WORN_PANTALETTES_GREY,
        },
        [bahamut.tribe.KEEPER_OF_THE_MOON_FEMALE] =
        {
            bahamut.item.WELL_WORN_HALFTOP_GREY,
            bahamut.item.WELL_WORN_PANTALETTES,
        },
        [bahamut.tribe.SEA_WOLF_MALE] =
        {
            bahamut.item.WELL_WORN_SINGLET_BEIGE,
            bahamut.item.WELL_WORN_TRUNKS_BEIGE,
        },
        [bahamut.tribe.HELLSGUARD_MALE] =
        {
            bahamut.item.WELL_WORN_SINGLET_GREY,
            bahamut.item.WELL_WORN_TRUNKS_GREY,
        },
    },
}
