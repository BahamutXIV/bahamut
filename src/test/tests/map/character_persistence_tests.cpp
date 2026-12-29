#include "harness/require.h"
#include "harness/starter_actions.h"
#include "lua/items.h"
#include "map/map_runtime_inventory.h"
#include "map_lua_runtime_tests_common.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <future>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "common/db/fake_database.h"

#include "actor/character_persistence.h"
#include "actor/character_state.h"
#include "actor/status_effect_container.h"
#include "db/libmariadb/libmariadb_database.h"
#include "guildleve_journal.h"
#include "harness/test_char.h"
#include "harness/test_game_messages.h"
#include "inventory/item_persistence.h"
#include "inventory/materia.h"
#include "inventory/repair.h"
#include "map_constants.h"
#include "map_runtime_tests_common.h"
#include "mob/loot.h"
#include "parameter_data.h"
#include "quest_journal.h"
#include "session_lifecycle.h"
#include "tests/map/item_change_saves.h"

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::FakeDatabase;
using bahamut::db::testing::ParamAs;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

const std::vector<std::string> kCoreColumns = {
    "id", "name", "position_x", "position_y", "position_z", "rotation", "actor_state", "current_zone_id", "destination_zone_id", "destination_spawn_type", "current_private_area", "current_private_area_type", "guardian", "birth_day", "birth_month", "initial_town", "tribe", "gc_current", "gc_limsa_rank", "gc_gridania_rank", "gc_uldah_rank", "current_title", "current_job", "rest_bonus", "rest_bonus_checkpoint", "achievement_points", "play_time", "homepoint", "homepoint_inn", "hp", "mp", "main_skill", "gm_level", "anima", "anima_recovery_time", "content_return_zone_id", "content_return_x", "content_return_y", "content_return_z", "content_return_rotation", "gm_badge", "head_hidden", "main_hand_hidden", "action_queue_enabled"
};

const std::vector<std::string> kCharacterJailColumns = {
    "zone_id", "position_x", "position_y", "position_z", "rotation", "spawn_type", "private_area", "private_area_type"
};

const std::vector<std::string> kClassLevelsColumns = {
    "pug", "gla", "mrd", "arc", "lnc", "thm", "cnj", "crp", "bsm", "arm", "gsm", "ltw", "wvr", "alc", "cul", "min", "btn", "fsh"
};

const std::vector<std::string> kClassExperienceColumns = kClassLevelsColumns;

const std::vector<std::string> kAttributeAllocationColumns = {
    "strength_spent", "vitality_spent", "dexterity_spent", "intelligence_spent", "mind_spent", "piety_spent"
};

const std::vector<std::string> kAppearanceColumns = {
    "base_id", "size", "voice", "skin_color", "hair_style", "hair_color", "hair_highlight_color", "hair_variation", "eye_color", "characteristics", "characteristics_color", "face_type", "ears", "face_mouth", "face_features", "face_nose", "face_eye_shape", "face_iris_size", "face_eyebrows", "main_hand", "off_hand", "head", "body", "legs", "hands", "feet", "waist", "neck", "left_index", "right_index", "left_finger", "right_finger", "left_ear", "right_ear"
};

const std::vector<std::string> kStatusEffectColumns = { "status_id", "duration", "magnitude", "tick", "tier", "extra" };

const std::vector<std::string> kChocoboColumns = { "has_chocobo", "has_goobbue", "chocobo_appearance", "chocobo_name", "rental_expire_time" };

const std::vector<std::string> kCompanionColumns = { "skin", "personality", "coordinate", "nickname" };

const std::vector<std::string> kTimersColumns = {
    "thousand_maws", "dzemael_darkhold", "bowl_of_embers_hard", "bowl_of_embers", "thornmarch", "aurum_vale", "cutters_cry", "battle_aleport", "battle_hyrstmill", "battle_golden_bazaar", "howling_eye_hard", "howling_eye", "castrum_novum", "bowl_of_embers_extreme", "rivenroad", "rivenroad_hard", "behests", "company_behests", "return_timer", "skirmish"
};

const std::vector<std::string> kHotbarColumns = { "hotbar_slot", "command_id", "recast_time" };

const std::vector<std::string> kScenarioQuestColumns = {
    "slot", "quest_id", "quest_data", "quest_flags", "current_phase", "current_counter_0", "current_counter_1", "current_counter_2", "current_counter_3", "npc_ls_from", "npc_ls_msg_step"
};

const std::vector<std::string> kCompletedQuestColumns = { "quest_id" };

const std::vector<std::string> kAetheryteColumns = { "aetheryte_id" };

const std::vector<std::string> kCommandColumns = { "command_id" };

const std::vector<std::string> kLocalGuildleveColumns = { "slot", "quest_id", "abandoned", "completed", "variant", "attempt_generation", "attempt_state", "attempts_remaining" };

const std::vector<std::string> kRegionalGuildleveColumns = {
    "slot", "guildleve_id", "abandoned", "completed", "attempt_state", "attempt_count", "difficulty", "start_time", "completion_time", "aim_num1", "aim_num2", "aim_num3", "aim_num4", "aim_num_now1", "aim_num_now2", "aim_num_now3", "aim_num_now4", "reward_claimed", "reward_gil", "reward_exp", "history_bonus", "clear_seconds", "exp_paid"
};

const std::vector<std::string> kNpcLinkshellColumns = { "npc_linkshell_id", "is_calling", "is_extra" };

const std::vector<std::string> kItemPackageColumns = {
    "item_instance_id", "item_id", "modifierId", "quantity", "quality", "dealing_value", "dealing_mode", "dealing_attached1", "dealing_attached2", "dealing_attached3", "dealing_tag", "bazaar_mode", "durability", "main_quality", "sub_quality1", "sub_quality2", "sub_quality3", "param1", "param2", "param3", "spiritbind", "materia1", "materia2", "materia3", "materia4", "materia5", "catalog_durability", "catalog_exclusive"
};

const std::vector<std::string> kEquipmentColumns = { "equip_slot", "item_instance_id" };

const std::vector<std::string> kCharacterVarColumns = { "name", "value", "expiry" };

struct RowStep
{
    std::vector<std::string> columns;
    std::vector<Row>         rows;
    bool                     failure = false;
};

RowStep Sel(std::vector<std::string> columns, std::vector<Row> rows = {})
{
    return RowStep{ std::move(columns), std::move(rows), false };
}

RowStep Fail()
{
    RowStep step;
    step.failure = true;
    return step;
}

void EnqueueRowStep(FakeDatabase& db, const RowStep& step)
{
    if (step.failure)
    {
        db.enqueueFailure(0);
        return;
    }

    db.enqueueSelect(step.columns, step.rows);
}

void EnqueueCharacterLoadSteps(
    FakeDatabase&          db,
    std::vector<RowStep>   steps,
    std::optional<RowStep> maxItemIdStep       = std::nullopt,
    std::optional<RowStep> attributeAllocation = std::nullopt)
{
    if (steps.empty())
    {
        return;
    }

    EnqueueRowStep(db, steps[0]); // core
    EnqueueRowStep(db, maxItemIdStep.value_or(Sel({ "MAX(id)" }, { Row{ Cell{} } })));

    const bool isFullSequence = steps.size() == 24;
    for (std::size_t index = 1; index < steps.size(); ++index)
    {
        if (isFullSequence && index == steps.size() - 1)
        {
            db.enqueueUpdate(0); // delete expired vars (default success)
        }

        EnqueueRowStep(db, steps[index]);
        if (index == 2)
        {
            EnqueueRowStep(db, attributeAllocation.value_or(Sel({}, {})));
        }
    }
}

std::vector<RowStep> WithEmptyItemPackageRows(std::vector<RowStep> steps)
{
    for (std::uint16_t packageId : bahamut::map::kCharacterLoadedItemPackages)
    {
        (void)packageId;
        steps.push_back(Sel({}, {}));
    }

    return steps;
}

std::vector<RowStep> WithEmptyInventoryRows(std::vector<RowStep> steps)
{
    steps = WithEmptyItemPackageRows(std::move(steps));
    steps.push_back(Sel({}, {})); // equipment
    steps.push_back(Sel({}, {})); // companion
    steps.push_back(Sel({}, {})); // character vars
    return steps;
}

Row MakeCharacterRow(
    std::uint32_t currentZoneId     = 23001,
    std::uint32_t destinationZoneId = 0,
    Cell          privateArea       = std::string("innRoom"))
{
    return Row{
        static_cast<std::int64_t>(100),
        std::string("Aldric"),
        10.5,
        20.25,
        30.75,
        1.5,
        static_cast<std::int64_t>(3),
        static_cast<std::int64_t>(currentZoneId),
        static_cast<std::int64_t>(destinationZoneId),
        static_cast<std::int64_t>(2),
        std::move(privateArea),
        static_cast<std::int64_t>(7),
        static_cast<std::int64_t>(4),
        static_cast<std::int64_t>(8),
        static_cast<std::int64_t>(5),
        static_cast<std::int64_t>(2),
        static_cast<std::int64_t>(11),
        static_cast<std::int64_t>(1),
        static_cast<std::int64_t>(2),
        static_cast<std::int64_t>(3),
        static_cast<std::int64_t>(4),
        static_cast<std::int64_t>(99),
        static_cast<std::int64_t>(26),
        static_cast<std::int64_t>(1200),
        static_cast<std::int64_t>(777),
        static_cast<std::int64_t>(44),
        static_cast<std::int64_t>(900),
        static_cast<std::int64_t>(23001),
        static_cast<std::int64_t>(1),
        static_cast<std::int64_t>(321),
        static_cast<std::int64_t>(123),
        static_cast<std::int64_t>(22),
        static_cast<std::int64_t>(0),
        static_cast<std::int64_t>(100),
        static_cast<std::int64_t>(0),
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        Cell{},
        static_cast<std::int64_t>(0),
        static_cast<std::int64_t>(0),
        static_cast<std::int64_t>(0),
        static_cast<std::int64_t>(1)
    };
}

// Index of content_return_zone_id in kCoreColumns; the other four follow it.
constexpr std::size_t kContentReturnZoneColumn = 35;

Row MakeClassLevelsRow()
{
    return Row{
        static_cast<std::int64_t>(1), static_cast<std::int64_t>(2), static_cast<std::int64_t>(3), static_cast<std::int64_t>(4), static_cast<std::int64_t>(5), static_cast<std::int64_t>(44), static_cast<std::int64_t>(7), static_cast<std::int64_t>(8), static_cast<std::int64_t>(9), static_cast<std::int64_t>(10), static_cast<std::int64_t>(11), static_cast<std::int64_t>(12), static_cast<std::int64_t>(13), static_cast<std::int64_t>(14), static_cast<std::int64_t>(15), static_cast<std::int64_t>(16), static_cast<std::int64_t>(17), static_cast<std::int64_t>(18)
    };
}

Row MakeClassExperienceRow()
{
    Row row;
    for (std::int64_t value = 100; value < 118; ++value)
    {
        row.push_back(value);
    }

    return row;
}

Row MakeAttributeAllocationRow(
    std::uint32_t strength     = 0,
    std::uint32_t vitality     = 0,
    std::uint32_t dexterity    = 0,
    std::uint32_t intelligence = 0,
    std::uint32_t mind         = 0,
    std::uint32_t piety        = 0)
{
    return Row{
        std::to_string(strength),
        std::to_string(vitality),
        std::to_string(dexterity),
        std::to_string(intelligence),
        std::to_string(mind),
        std::to_string(piety)
    };
}

Row MakeAppearanceRow(std::uint32_t baseId = bahamut::map::kCharacterAppearanceDefaultBaseId)
{
    return Row{
        static_cast<std::int64_t>(baseId),
        static_cast<std::int64_t>(2),
        static_cast<std::int64_t>(3),
        static_cast<std::int64_t>(4),
        static_cast<std::int64_t>(9),
        static_cast<std::int64_t>(5),
        static_cast<std::int64_t>(7),
        static_cast<std::int64_t>(8),
        static_cast<std::int64_t>(6),
        static_cast<std::int64_t>(1),
        static_cast<std::int64_t>(2),
        static_cast<std::int64_t>(3),
        static_cast<std::int64_t>(1),
        static_cast<std::int64_t>(2),
        static_cast<std::int64_t>(3),
        static_cast<std::int64_t>(4),
        static_cast<std::int64_t>(5),
        static_cast<std::int64_t>(1),
        static_cast<std::int64_t>(6),
        static_cast<std::int64_t>(1000),
        static_cast<std::int64_t>(1001),
        static_cast<std::int64_t>(1002),
        static_cast<std::int64_t>(1003),
        static_cast<std::int64_t>(1004),
        static_cast<std::int64_t>(1005),
        static_cast<std::int64_t>(1006),
        static_cast<std::int64_t>(1007),
        static_cast<std::int64_t>(1008),
        static_cast<std::int64_t>(1009),
        static_cast<std::int64_t>(1010),
        static_cast<std::int64_t>(1011),
        static_cast<std::int64_t>(1012),
        static_cast<std::int64_t>(1013),
        static_cast<std::int64_t>(1014)
    };
}

Row MakeStatusEffectRow(std::uint32_t statusId = 223129)
{
    return Row{
        static_cast<std::int64_t>(statusId),
        static_cast<std::int64_t>(30000),
        static_cast<std::int64_t>(4294967296LL),
        static_cast<std::int64_t>(2500),
        static_cast<std::int64_t>(2),
        static_cast<std::int64_t>(1099511627776LL)
    };
}

Row MakeChocoboRow(
    Cell chocoboAppearance = static_cast<std::int64_t>(7),
    Cell chocoboName       = std::string("Boko"),
    Cell hasGoobbue        = static_cast<std::int64_t>(0))
{
    Row row;
    row.push_back(static_cast<std::int64_t>(1));
    row.push_back(std::move(hasGoobbue));
    row.push_back(std::move(chocoboAppearance));
    row.push_back(std::move(chocoboName));
    row.push_back(static_cast<std::int64_t>(0));
    return row;
}

Row MakeTimersRow()
{
    Row row;
    for (std::int64_t value = 1000; value < 1020; ++value)
    {
        row.push_back(value);
    }

    return row;
}

Row MakeHotbarRow(
    std::uint16_t hotbarSlot = 3,
    std::uint32_t commandId  = 400,
    std::uint32_t recastTime = 1200)
{
    return Row{
        static_cast<std::int64_t>(hotbarSlot),
        static_cast<std::int64_t>(commandId),
        static_cast<std::int64_t>(recastTime)
    };
}

Row MakeScenarioQuestRow(
    std::uint16_t slot         = 2,
    std::uint32_t questId      = 90001,
    Cell          questData    = std::string("{\"phase\":1}"),
    Cell          questFlags   = static_cast<std::int64_t>(77),
    Cell          currentPhase = static_cast<std::int64_t>(4),
    std::uint16_t counter0     = 0,
    std::uint16_t counter1     = 0,
    std::uint16_t counter2     = 0,
    std::uint16_t counter3     = 0,
    std::uint16_t npcLsFrom    = 0,
    std::uint16_t npcLsMsgStep = 0)
{
    Row row;
    row.push_back(static_cast<std::int64_t>(slot));
    row.push_back(static_cast<std::int64_t>(questId));
    row.push_back(std::move(questData));
    row.push_back(std::move(questFlags));
    row.push_back(std::move(currentPhase));
    row.push_back(static_cast<std::int64_t>(counter0));
    row.push_back(static_cast<std::int64_t>(counter1));
    row.push_back(static_cast<std::int64_t>(counter2));
    row.push_back(static_cast<std::int64_t>(counter3));
    row.push_back(static_cast<std::int64_t>(npcLsFrom));
    row.push_back(static_cast<std::int64_t>(npcLsMsgStep));
    return row;
}

// Index of current_counter_2 in the row layout above; nulling it must fail the row.
constexpr std::size_t kScenarioQuestCounter2Index = 7;

Row MakeCompletedQuestRow(std::uint32_t questId = 90005)
{
    return Row{ static_cast<std::int64_t>(questId) };
}

Row MakeLocalGuildleveRow(
    std::uint16_t slot      = 1,
    std::uint32_t questId   = 91001,
    bool          abandoned = true,
    bool          completed = false)
{
    return Row{
        static_cast<std::int64_t>(slot),
        static_cast<std::int64_t>(questId),
        static_cast<std::int64_t>(abandoned ? 1 : 0),
        static_cast<std::int64_t>(completed ? 1 : 0),
        Cell{},
        Cell{},
        Cell{},
        Cell{}
    };
}

Row RegionalGuildleveRow(const bahamut::map::CharacterRegionalGuildleve& guildleve)
{
    using State = bahamut::map::CharacterRegionalGuildleve::AttemptState;
    return Row{
        static_cast<std::uint64_t>(guildleve.slot), static_cast<std::uint64_t>(guildleve.guildleveId), static_cast<std::int64_t>(guildleve.state == State::Completed || guildleve.state == State::Failed), static_cast<std::int64_t>(guildleve.state == State::Active || guildleve.state == State::Completed), static_cast<std::int64_t>(guildleve.state), static_cast<std::uint64_t>(guildleve.attemptCount), static_cast<std::uint64_t>(guildleve.difficulty), static_cast<std::uint64_t>(guildleve.startTime), static_cast<std::uint64_t>(guildleve.completionTime), static_cast<std::uint64_t>(guildleve.aimTargets[0]), static_cast<std::uint64_t>(guildleve.aimTargets[1]), static_cast<std::uint64_t>(guildleve.aimTargets[2]), static_cast<std::uint64_t>(guildleve.aimTargets[3]), static_cast<std::uint64_t>(guildleve.aimCurrent[0]), static_cast<std::uint64_t>(guildleve.aimCurrent[1]), static_cast<std::uint64_t>(guildleve.aimCurrent[2]), static_cast<std::uint64_t>(guildleve.aimCurrent[3]), static_cast<std::int64_t>(guildleve.rewardClaimed), static_cast<std::uint64_t>(guildleve.rewardGil), static_cast<std::uint64_t>(guildleve.rewardExp), static_cast<std::uint64_t>(guildleve.historyBonus), static_cast<std::uint64_t>(guildleve.clearSeconds), static_cast<std::int64_t>(guildleve.expPaid)
    };
}

Row MakeRegionalGuildleveRow(
    std::uint16_t slot        = 3,
    std::uint16_t guildleveId = 120,
    bool          abandoned   = false,
    bool          completed   = false)
{
    bahamut::map::CharacterRegionalGuildleve guildleve{ slot, guildleveId, abandoned, completed };
    using State = bahamut::map::CharacterRegionalGuildleve::AttemptState;
    guildleve.SetAttemptState(abandoned ? (completed ? State::Completed : State::Failed) : (completed ? State::Active : State::Accepted));
    guildleve.completionTime = abandoned ? 100 : 0;
    return RegionalGuildleveRow(guildleve);
}

Row MakeNpcLinkshellRow(
    std::uint16_t npcLinkshellId = 42,
    bool          isCalling      = true,
    bool          isExtra        = false)
{
    return Row{
        static_cast<std::int64_t>(npcLinkshellId),
        static_cast<std::int64_t>(isCalling ? 1 : 0),
        static_cast<std::int64_t>(isExtra ? 1 : 0)
    };
}

Row MakeCompanionRow(
    std::uint8_t     skin        = 3,
    std::uint8_t     personality = 1,
    std::int16_t     coordinate  = 0,
    std::string_view nickname    = "Momo")
{
    return Row{
        static_cast<std::int64_t>(skin),
        static_cast<std::int64_t>(personality),
        static_cast<std::int64_t>(coordinate),
        std::string(nickname)
    };
}

Row MakeCharacterVarRow(
    std::string_view name,
    std::int32_t     value,
    std::uint32_t    expiry = 0)
{
    return Row{
        std::string(name),
        static_cast<std::int64_t>(value),
        static_cast<std::int64_t>(expiry)
    };
}

Row MakeInventoryItemRow(
    std::uint64_t serverItemId      = 5001,
    std::uint32_t itemId            = 6001,
    std::uint32_t quantity          = 2,
    std::uint8_t  quality           = 3,
    bool          hasModifiers      = true,
    bool          hasDealing        = true,
    std::uint32_t catalogDurability = 0,
    std::uint32_t storedDurability  = 1500)
{
    Row row;
    row.push_back(static_cast<std::int64_t>(serverItemId));
    row.push_back(static_cast<std::int64_t>(itemId));
    row.push_back(hasModifiers ? Cell(static_cast<std::int64_t>(4294967296LL)) : Cell{});
    row.push_back(static_cast<std::int64_t>(quantity));
    row.push_back(static_cast<std::int64_t>(quality));

    for (std::int64_t value = 8; value <= 14; ++value)
    {
        row.push_back(hasDealing ? Cell(value) : Cell{});
    }

    row.push_back(hasModifiers ? Cell(static_cast<std::int64_t>(storedDurability)) : Cell{});
    for (std::int64_t value = 15; value <= 27; ++value)
    {
        row.push_back(hasModifiers ? Cell(value) : Cell{});
    }

    row.push_back(static_cast<std::int64_t>(catalogDurability));
    row.push_back(static_cast<std::int64_t>(0));

    return row;
}

Row MakeEquipmentRow(
    std::uint16_t equipSlot    = 0,
    std::uint64_t serverItemId = 5001)
{
    return Row{ static_cast<std::int64_t>(equipSlot), static_cast<std::int64_t>(serverItemId) };
}

std::vector<RowStep> MakeCharacterLoadSteps(Row characterRow = MakeCharacterRow())
{
    return {
        Sel(kCoreColumns, { std::move(characterRow) }),
        Sel(kClassLevelsColumns, { MakeClassLevelsRow() }),
        Sel(kClassExperienceColumns, { MakeClassExperienceRow() }),
        Sel(kAppearanceColumns, { MakeAppearanceRow() }),
        Sel(kStatusEffectColumns, { MakeStatusEffectRow(), MakeStatusEffectRow(223130) }),
        Sel(kChocoboColumns, { MakeChocoboRow(static_cast<std::int64_t>(7), std::string("Boko"), static_cast<std::int64_t>(1)) }),
        Sel(kTimersColumns, { MakeTimersRow() }),
        Sel(kHotbarColumns, { MakeHotbarRow(), MakeHotbarRow(5, 401, 1300) }),
        Sel(kScenarioQuestColumns,
            { MakeScenarioQuestRow(2, 90001, std::string("{\"phase\":1}"), static_cast<std::int64_t>(77), static_cast<std::int64_t>(4), 8, 0, 13, 21, 2, 3),
              MakeScenarioQuestRow(4, 90002) }),
        Sel(kCompletedQuestColumns, { MakeCompletedQuestRow() }),
        Sel(kAetheryteColumns, { Row{ static_cast<std::int64_t>(1280007) } }),
        Sel(kCommandColumns, { Row{ static_cast<std::int64_t>(29497) } }),
        Sel(kLocalGuildleveColumns, { MakeLocalGuildleveRow(), MakeLocalGuildleveRow(2, 91002, false, true) }),
        Sel(kRegionalGuildleveColumns, { MakeRegionalGuildleveRow(), MakeRegionalGuildleveRow(4, 121, true, false) }),
        Sel(kNpcLinkshellColumns, { MakeNpcLinkshellRow(), MakeNpcLinkshellRow(43, false, true) }),
        Sel(kItemPackageColumns, { MakeInventoryItemRow() }),
        Sel(kItemPackageColumns, { MakeInventoryItemRow(5002, 6002, 3, 4, false, false) }),
        Sel({}, {}),
        Sel(kItemPackageColumns, { MakeInventoryItemRow(5004, 6004, 1, 0) }),
        Sel({}, {}),
        Sel({}, {}),
        Sel(kEquipmentColumns, { MakeEquipmentRow(), MakeEquipmentRow(10, 9999) }),
        Sel(kCompanionColumns, { MakeCompanionRow() }),
        Sel(kCharacterVarColumns, {})
    };
}

TEST_CASE("Character core query maps rows", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, MakeCharacterLoadSteps());

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "character core query should succeed");
    BAHAMUT_REQUIRE(result.character.has_value(), "character core query should return character");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 27, "character core query should load core, character side tables, item packages, equipment, and vars");

    const auto&                        query     = fake.db.calls[0];
    const bahamut::map::CharacterCore& character = *result.character;
    BAHAMUT_REQUIRE(character.itemPackages.size() == bahamut::map::kCharacterLoadedItemPackages.size(), "character core should load all player item packages");

    for (std::size_t index = 0; index < bahamut::map::kCharacterLoadedItemPackages.size(); ++index)
    {
        const auto& itemPackageQuery = fake.db.calls[17 + index];
        BAHAMUT_REQUIRE(itemPackageQuery.query == bahamut::map::kGetCharacterItemPackageSql, "character core query should load item package");
        BAHAMUT_REQUIRE(itemPackageQuery.params.size() == 2, "character item package query should bind character id and package id");
        BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(itemPackageQuery.params[0]) == 100, "character item package query should bind requested character id");
        BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(itemPackageQuery.params[1]) == bahamut::map::kCharacterLoadedItemPackages[index], "character item package query should bind package id");
        BAHAMUT_REQUIRE(character.itemPackages[index].packageId == bahamut::map::kCharacterLoadedItemPackages[index], "character core should preserve package id order");
    }

    const auto& equipmentQuery = fake.db.calls[23];
    BAHAMUT_REQUIRE(equipmentQuery.query == bahamut::map::kGetCharacterEquipmentSql, "character core query should load active class equipment");
    BAHAMUT_REQUIRE(equipmentQuery.params.size() == 2, "character equipment query should bind character id and class id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(equipmentQuery.params[0]) == 100, "character equipment query should bind requested character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(equipmentQuery.params[1]) == 22, "character equipment query should bind active class id");
    BAHAMUT_REQUIRE(character.activeEquipment.classId == bahamut::ClassId::Thm, "character equipment should track active class id");
    BAHAMUT_REQUIRE(character.activeEquipment.entries.size() == 2, "character equipment should map equipment row count");
    BAHAMUT_REQUIRE(character.activeEquipment.entries[0].equipSlot == 0, "character equipment should map equip slot");
    BAHAMUT_REQUIRE(character.activeEquipment.entries[0].serverItemId == 5001, "character equipment should map server item id");
    BAHAMUT_REQUIRE((character.activeEquipment.entries[0].normalItemIndex.has_value() && *character.activeEquipment.entries[0].normalItemIndex == 0), "character equipment should reference matching normal item");
    BAHAMUT_REQUIRE(character.activeEquipment.entries[1].equipSlot == 10, "character equipment should preserve equipment row order");
    BAHAMUT_REQUIRE(!character.activeEquipment.entries[1].normalItemIndex.has_value(), "character equipment should allow unknown normal item references");

    const auto& companionQuery = fake.db.calls[24];
    BAHAMUT_REQUIRE(companionQuery.query == bahamut::map::kGetCharacterCompanionSql, "character core query should load companion");
    BAHAMUT_REQUIRE(companionQuery.params.size() == 1, "character companion query should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(companionQuery.params[0]) == 100, "character companion query should bind requested character id");
    BAHAMUT_REQUIRE(character.companion.skin == 3, "character core should map companion skin");
    BAHAMUT_REQUIRE(character.companion.personality == 1, "character core should map companion personality");
    BAHAMUT_REQUIRE(character.companion.coordinate == 0, "character core should map companion coordinate");
    BAHAMUT_REQUIRE(character.companion.nickname == "Momo", "character core should map companion nickname");

    const auto& varsQuery = fake.db.calls[26];
    BAHAMUT_REQUIRE(varsQuery.query == bahamut::map::kGetCharacterVarsSql, "character core query should load character vars");
    BAHAMUT_REQUIRE(varsQuery.params.size() == 1, "character vars query should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(varsQuery.params[0]) == 100, "character vars query should bind requested character id");
    BAHAMUT_REQUIRE(fake.db.calls[25].query == bahamut::map::kDeleteExpiredCharacterVarsSql, "character core query should delete expired vars before loading");
    BAHAMUT_REQUIRE(fake.db.calls[25].params.size() == 2, "expired-vars cleanup should bind character id and current time");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(fake.db.calls[25].params[0]) == 100, "expired-vars cleanup should bind requested character id");
    BAHAMUT_REQUIRE(character.vars.empty(), "character core should have no vars by default");

    BAHAMUT_REQUIRE(character.itemPackages[0].items.size() == 1, "character core should map normal item package rows");
    BAHAMUT_REQUIRE(character.itemPackages[1].items.size() == 1, "character core should map key item package rows");
    BAHAMUT_REQUIRE(character.itemPackages[3].items.size() == 1, "character core should map bazaar item package rows");
    BAHAMUT_REQUIRE(character.appearance.GetId(bahamut::map::CharacterAppearanceSlot::LeftWrist) == 1009, "character appearance should map the left wrist");
    BAHAMUT_REQUIRE(character.appearance.GetId(bahamut::map::CharacterAppearanceSlot::RightWrist) == 1010, "character appearance should map the right wrist");

    const bahamut::map::CharacterInventoryItem& normalItem = character.itemPackages[0].items[0];
    const bahamut::map::CharacterInventoryItem& keyItem    = character.itemPackages[1].items[0];
    BAHAMUT_REQUIRE(normalItem.serverItemId == 5001, "character item should map server item id");
    BAHAMUT_REQUIRE(normalItem.itemId == 6001, "character item should map item id");
    BAHAMUT_REQUIRE(normalItem.quantity == 2, "character item should map quantity");
    BAHAMUT_REQUIRE(normalItem.quality == 3, "character item should map quality");
    BAHAMUT_REQUIRE(normalItem.modifiers.has_value(), "character item should map modifiers");
    BAHAMUT_REQUIRE(normalItem.dealing.has_value(), "character item should map dealing state");
    BAHAMUT_REQUIRE(normalItem.modifiers->durability == 1500, "character item should map durability");
    BAHAMUT_REQUIRE(normalItem.modifiers->subQuality[2] == 18, "character item should map sub quality fields");
    BAHAMUT_REQUIRE(normalItem.modifiers->materia[4] == 27, "character item should map materia fields");
    BAHAMUT_REQUIRE(normalItem.dealing->dealingValue == 8, "character item should map dealing value");
    BAHAMUT_REQUIRE(normalItem.dealing->bazaarMode == 14, "character item should map bazaar mode");
    BAHAMUT_REQUIRE(keyItem.serverItemId == 5002, "character key item should map server item id");
    BAHAMUT_REQUIRE(!keyItem.modifiers.has_value(), "character key item should keep missing modifiers empty");
    BAHAMUT_REQUIRE(!keyItem.dealing.has_value(), "character key item should keep missing dealing empty");

    BAHAMUT_REQUIRE(query.query == bahamut::map::kGetCharacterCoreSql, "character core query should use Project character columns");
    BAHAMUT_REQUIRE(query.params.size() == 1, "character core query should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 100, "character core query should bind requested character id");
    BAHAMUT_REQUIRE(query.query.find("hp_max") == std::string::npos, "character core query should not read derived hpMax");
    BAHAMUT_REQUIRE(query.query.find("mp_max") == std::string::npos, "character core query should not read derived mpMax");
    BAHAMUT_REQUIRE(query.query.find("main_skill_level") == std::string::npos, "character core query should not read derived main skill level");
    BAHAMUT_REQUIRE(fake.db.calls[2].query == bahamut::map::kGetCharacterClassLevelsSql, "character core query should load class levels");
    BAHAMUT_REQUIRE(fake.db.calls[3].query == bahamut::map::kGetCharacterClassExperienceSql, "character core query should load class experience");
    BAHAMUT_REQUIRE(fake.db.calls[5].query == bahamut::map::kGetCharacterAppearanceSql, "character core query should load appearance");
    BAHAMUT_REQUIRE(fake.db.calls[6].query == bahamut::map::kGetCharacterStatusEffectsSql, "character core query should load status effects");
    BAHAMUT_REQUIRE(fake.db.calls[7].query == bahamut::map::kGetCharacterRentalChocoboSql, "character core query should load chocobo and rental expiry");
    BAHAMUT_REQUIRE(fake.db.calls[8].query == bahamut::map::kGetCharacterTimersSql, "character core query should load timers");
    BAHAMUT_REQUIRE(fake.db.calls[9].query == bahamut::map::kGetCharacterHotbarSql, "character core query should load active class hotbar");
    BAHAMUT_REQUIRE(fake.db.calls[9].params.size() == 2, "character hotbar query should bind character id and class id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(fake.db.calls[9].params[0]) == 100, "character hotbar query should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(fake.db.calls[9].params[1]) == 22, "character hotbar query should bind active class id");
    BAHAMUT_REQUIRE(fake.db.calls[10].query == bahamut::map::kGetCharacterScenarioQuestsSql, "character core query should load scenario quests");
    BAHAMUT_REQUIRE(fake.db.calls[10].params.size() == 1, "character scenario quest query should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(fake.db.calls[10].params[0]) == 100, "character scenario quest query should bind requested character id");
    BAHAMUT_REQUIRE(fake.db.calls[11].query == bahamut::map::kGetCharacterCompletedQuestsSql, "character core query should load completed quests");
    BAHAMUT_REQUIRE(fake.db.calls[11].params.size() == 1, "character completed quest query should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(fake.db.calls[11].params[0]) == 100, "character completed quest query should bind requested character id");
    BAHAMUT_REQUIRE(fake.db.calls[13].query == bahamut::map::kGetCharacterCommandsSql, "character core query should load acquired commands");
    BAHAMUT_REQUIRE(fake.db.calls[14].query == bahamut::map::kGetCharacterLocalGuildlevesSql, "character core query should load local guildleves");
    BAHAMUT_REQUIRE(fake.db.calls[14].params.size() == 1, "character local guildleve query should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(fake.db.calls[14].params[0]) == 100, "character local guildleve query should bind requested character id");
    BAHAMUT_REQUIRE(fake.db.calls[15].query == bahamut::map::kGetCharacterRegionalGuildlevesSql, "character core query should load regional guildleves");
    BAHAMUT_REQUIRE(fake.db.calls[15].params.size() == 1, "character regional guildleve query should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(fake.db.calls[15].params[0]) == 100, "character regional guildleve query should bind requested character id");
    BAHAMUT_REQUIRE(fake.db.calls[16].query == bahamut::map::kGetCharacterNpcLinkshellsSql, "character core query should load npc linkshells");
    BAHAMUT_REQUIRE(fake.db.calls[16].params.size() == 1, "character npc linkshell query should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(fake.db.calls[16].params[0]) == 100, "character npc linkshell query should bind requested character id");
    BAHAMUT_REQUIRE(character.id == 100, "character core should map id");
    BAHAMUT_REQUIRE(character.name == "Aldric", "character core should map name");
    BAHAMUT_REQUIRE(character.position.x == 10.5, "character core should map positionX");
    BAHAMUT_REQUIRE(character.position.y == 20.25, "character core should map positionY");
    BAHAMUT_REQUIRE(character.position.z == 30.75, "character core should map positionZ");
    BAHAMUT_REQUIRE(character.position.rotation == 1.5, "character core should map rotation");
    BAHAMUT_REQUIRE(character.actorState == 3, "character core should map actorState");
    BAHAMUT_REQUIRE(character.currentZoneId == 23001, "character core should map currentZoneId");
    BAHAMUT_REQUIRE(character.destinationZoneId == 0, "character core should map destinationZoneId");
    BAHAMUT_REQUIRE(character.EffectiveZoneId() == 23001, "character core should use current zone by default");
    BAHAMUT_REQUIRE(character.destinationSpawnType == 2, "character core should map destinationSpawnType");
    BAHAMUT_REQUIRE((character.currentPrivateArea.has_value() && *character.currentPrivateArea == "innRoom"), "character core should map currentPrivateArea");
    BAHAMUT_REQUIRE(character.currentPrivateAreaType == 7, "character core should map currentPrivateAreaType");
    BAHAMUT_REQUIRE(character.guardian == 4, "character core should map guardian");
    BAHAMUT_REQUIRE(character.birthDay == 8, "character core should map birthDay");
    BAHAMUT_REQUIRE(character.birthMonth == 5, "character core should map birthMonth");
    BAHAMUT_REQUIRE(character.initialTown == 2, "character core should map initialTown");
    BAHAMUT_REQUIRE(character.tribe == 11, "character core should map tribe");
    BAHAMUT_REQUIRE(character.gcCurrent == 1, "character core should map gcCurrent");
    BAHAMUT_REQUIRE(character.gcRankLimsa == 2, "character core should map gcLimsaRank");
    BAHAMUT_REQUIRE(character.gcRankGridania == 3, "character core should map gcGridaniaRank");
    BAHAMUT_REQUIRE(character.gcRankUldah == 4, "character core should map gcUldahRank");
    BAHAMUT_REQUIRE(character.currentTitle == 99, "character core should map currentTitle");
    BAHAMUT_REQUIRE(character.currentJob == bahamut::ClassId::Blm, "character core should map currentJob");
    BAHAMUT_REQUIRE(character.restBonus == 1200, "character core should map restBonus");
    BAHAMUT_REQUIRE(character.restBonusCheckpoint == 777, "character core should map rested checkpoint");
    BAHAMUT_REQUIRE(character.achievementPoints == 44, "character core should map achievementPoints");
    BAHAMUT_REQUIRE(character.playTime == 900, "character core should map playTime");
    BAHAMUT_REQUIRE(character.homepoint == 23001, "character core should map homepoint");
    BAHAMUT_REQUIRE(character.homepointInn == 1, "character core should map homepointInn");
    BAHAMUT_REQUIRE(character.parameters.hp == 321, "character core should map hp");
    BAHAMUT_REQUIRE(character.parameters.hpMax == 0, "character core should defer hpMax projection");
    BAHAMUT_REQUIRE(character.parameters.mp == 123, "character core should map mp");
    BAHAMUT_REQUIRE(character.parameters.mpMax == 0, "character core should defer mpMax projection");
    BAHAMUT_REQUIRE(character.parameters.strength == 0, "character core should defer strength projection");
    BAHAMUT_REQUIRE(character.parameters.vitality == 0, "character core should defer vitality projection");
    BAHAMUT_REQUIRE(character.parameters.fireResistance == 0, "character core should defer fire resistance projection");
    BAHAMUT_REQUIRE(character.parameters.iceResistance == 0, "character core should defer ice resistance projection");
    BAHAMUT_REQUIRE(character.parameters.mainSkill == bahamut::ClassId::Thm, "character core should map mainSkill");
    BAHAMUT_REQUIRE(character.parameters.mainSkillLevel == 44, "character core should derive mainSkillLevel from class levels");
    BAHAMUT_REQUIRE(character.classLevels.thm == 44, "character core should map THM level");
    BAHAMUT_REQUIRE((character.classLevels.GetLevelForClassId(bahamut::ClassId::Thm).has_value() && *character.classLevels.GetLevelForClassId(bahamut::ClassId::Thm) == 44), "character core should resolve class level by class id");
    BAHAMUT_REQUIRE(character.classExperience.pug == 100, "character core should map PUG experience");
    BAHAMUT_REQUIRE((character.classExperience.GetExperienceForClassId(bahamut::ClassId::Fsh).has_value() && *character.classExperience.GetExperienceForClassId(bahamut::ClassId::Fsh) == 117), "character core should resolve class experience by class id");
    BAHAMUT_REQUIRE(!character.classLevels.GetLevelForClassId(bahamut::ClassIdFromValue(99)).has_value(), "character core should reject unknown class level id");
    BAHAMUT_REQUIRE(character.appearance.baseId == bahamut::map::kCharacterAppearanceDefaultBaseId, "character core should map appearance base id");
    BAHAMUT_REQUIRE(character.appearance.modelId == 6, "character core should derive default appearance model id from tribe");
    BAHAMUT_REQUIRE(character.appearance.GetId(bahamut::map::CharacterAppearanceSlot::Size) == 2, "character core should map appearance size");
    BAHAMUT_REQUIRE(character.appearance.GetId(bahamut::map::CharacterAppearanceSlot::ColorInfo) == 6296580, "character core should pack appearance color info");
    BAHAMUT_REQUIRE(character.appearance.GetId(bahamut::map::CharacterAppearanceSlot::FaceInfo) == 919487297, "character core should pack appearance face info");
    BAHAMUT_REQUIRE(character.appearance.GetId(bahamut::map::CharacterAppearanceSlot::HighlightHair) == 9479, "character core should pack appearance highlight hair");
    BAHAMUT_REQUIRE(character.appearance.GetId(bahamut::map::CharacterAppearanceSlot::Voice) == 3, "character core should map appearance voice");
    BAHAMUT_REQUIRE(character.appearance.GetId(bahamut::map::CharacterAppearanceSlot::MainHand) == 1000, "character core should map appearance main hand");
    BAHAMUT_REQUIRE(character.appearance.GetId(bahamut::map::CharacterAppearanceSlot::LeftEar) == 1013, "character core should map appearance left ear");
    BAHAMUT_REQUIRE(character.appearance.GetId(bahamut::map::CharacterAppearanceSlot::RightRingFinger) == 1012, "character core should map appearance right ring");
    BAHAMUT_REQUIRE(character.statusEffects.size() == 2, "character core should map status effect row count");
    BAHAMUT_REQUIRE(character.statusEffects[0].statusId == 223129, "character core should map status effect id");
    BAHAMUT_REQUIRE(character.statusEffects[0].ClientStatusId() == 23129, "character core should expose client status id");
    BAHAMUT_REQUIRE(character.statusEffects[0].duration == 30000, "character core should map status effect duration");
    BAHAMUT_REQUIRE(character.statusEffects[0].magnitude == 4294967296ULL, "character core should map status effect magnitude");
    BAHAMUT_REQUIRE(character.statusEffects[0].tick == 2500, "character core should map status effect tick");
    BAHAMUT_REQUIRE(character.statusEffects[0].tier == 2, "character core should map status effect tier");
    BAHAMUT_REQUIRE(character.statusEffects[0].extra == 1099511627776ULL, "character core should map status effect extra");
    BAHAMUT_REQUIRE(character.chocobo.hasChocobo, "character core should map hasChocobo");
    BAHAMUT_REQUIRE(character.chocobo.hasGoobbue, "character core should map hasGoobbue");
    BAHAMUT_REQUIRE((character.chocobo.chocoboAppearance.has_value() && *character.chocobo.chocoboAppearance == 7), "character core should map chocobo appearance");
    BAHAMUT_REQUIRE(character.chocobo.chocoboName == "Boko", "character core should map chocobo name");
    BAHAMUT_REQUIRE(character.timers.GetValue(bahamut::map::CharacterTimerSlot::ThousandMaws) == 1000, "character core should map first timer");
    BAHAMUT_REQUIRE(character.timers.GetValue(bahamut::map::CharacterTimerSlot::ReturnTimer) == 1018, "character core should map return timer");
    BAHAMUT_REQUIRE(character.timers.GetValue(bahamut::map::CharacterTimerSlot::Skirmish) == 1019, "character core should map final timer");
    BAHAMUT_REQUIRE(character.hotbar.classId == bahamut::ClassId::Thm, "character core should map hotbar class id");
    BAHAMUT_REQUIRE(character.hotbar.commandBorder == bahamut::map::kCharacterHotbarCommandBorder, "character core should map hotbar command border");
    BAHAMUT_REQUIRE(character.hotbar.entries.size() == 2, "character core should map hotbar row count");
    BAHAMUT_REQUIRE(character.hotbar.entries[0].hotbarSlot == 3, "character core should map hotbar slot");
    BAHAMUT_REQUIRE(character.hotbar.entries[0].commandId == 400, "character core should map hotbar command id");
    BAHAMUT_REQUIRE(character.hotbar.entries[0].recastTime == 1200, "character core should map hotbar recast time");
    BAHAMUT_REQUIRE(character.hotbar.entries[0].PackedCommand() == (bahamut::map::kCharacterHotbarCommandPrefix | 400U), "character core should pack hotbar command id");
    BAHAMUT_REQUIRE(character.hotbar.entries[1].hotbarSlot == 5, "character core should preserve hotbar order from query");
    BAHAMUT_REQUIRE(character.scenarioQuests.size() == 2, "character core should map scenario quest row count");
    BAHAMUT_REQUIRE(character.scenarioQuests[0].slot == 2, "character core should map scenario quest slot");
    BAHAMUT_REQUIRE(character.scenarioQuests[0].questId == 90001, "character core should map scenario quest id");
    BAHAMUT_REQUIRE(character.scenarioQuests[0].PackedQuestId() == (bahamut::map::kCharacterScenarioQuestPrefix | 90001U), "character core should pack scenario quest id");
    BAHAMUT_REQUIRE(character.scenarioQuests[0].questData == "{\"phase\":1}", "character core should map scenario quest data");
    BAHAMUT_REQUIRE(character.scenarioQuests[0].questFlags == 77, "character core should map scenario quest flags");
    BAHAMUT_REQUIRE(character.scenarioQuests[0].currentPhase == 4, "character core should map scenario quest phase");
    BAHAMUT_REQUIRE(character.scenarioQuests[0].counters[0] == 8, "character core should map scenario quest counter 0");
    BAHAMUT_REQUIRE(character.scenarioQuests[0].counters[1] == 0, "character core should map scenario quest counter 1");
    BAHAMUT_REQUIRE(character.scenarioQuests[0].counters[2] == 13, "character core should map scenario quest counter 2");
    BAHAMUT_REQUIRE(character.scenarioQuests[0].counters[3] == 21, "character core should map scenario quest counter 3");
    BAHAMUT_REQUIRE(character.scenarioQuests[0].npcLsFrom == 2, "character core should map scenario quest npc linkshell from");
    BAHAMUT_REQUIRE(character.scenarioQuests[0].npcLsMsgStep == 3, "character core should map scenario quest npc linkshell message step");
    BAHAMUT_REQUIRE(character.scenarioQuests[1].slot == 4, "character core should preserve scenario quest row order");
    BAHAMUT_REQUIRE(character.completedQuests.size() == 1, "character core should map completed quest row count");
    BAHAMUT_REQUIRE(character.completedQuests[0] == 90005, "character core should map completed quest id");
    BAHAMUT_REQUIRE(character.unlockedAetherytes.size() == 1, "character core should map aetheryte row count");
    BAHAMUT_REQUIRE(character.unlockedAetherytes[0] == 1280007, "character core should map aetheryte id");
    BAHAMUT_REQUIRE(character.acquiredCommands.size() == 1, "character core should map acquired command row count");
    BAHAMUT_REQUIRE(character.acquiredCommands[0] == 29497, "character core should map acquired command id");
    BAHAMUT_REQUIRE(character.localGuildleves.size() == 2, "character core should map local guildleve row count");
    BAHAMUT_REQUIRE(character.localGuildleves[0].slot == 1, "character core should map local guildleve slot");
    BAHAMUT_REQUIRE(character.localGuildleves[0].questId == 91001, "character core should map local guildleve quest id");
    BAHAMUT_REQUIRE(character.localGuildleves[0].PackedQuestId() == (bahamut::map::kCharacterGuildleveQuestPrefix | 91001U), "character core should pack local guildleve quest id");
    BAHAMUT_REQUIRE(character.localGuildleves[0].abandoned, "character core should map local guildleve abandoned");
    BAHAMUT_REQUIRE(!character.localGuildleves[0].completed, "character core should map local guildleve completed");
    BAHAMUT_REQUIRE(character.localGuildleves[1].completed, "character core should preserve local guildleve row data");
    BAHAMUT_REQUIRE(character.regionalGuildleves.size() == 2, "character core should map regional guildleve row count");
    BAHAMUT_REQUIRE(character.regionalGuildleves[0].slot == 3, "character core should map regional guildleve slot");
    BAHAMUT_REQUIRE(character.regionalGuildleves[0].guildleveId == 120, "character core should map regional guildleve id");
    BAHAMUT_REQUIRE(!character.regionalGuildleves[0].abandoned, "character core should map regional guildleve abandoned");
    BAHAMUT_REQUIRE((!character.regionalGuildleves[0].completed && character.regionalGuildleves[0].state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Accepted), "character core should preserve accepted regional guildleve state");
    BAHAMUT_REQUIRE(character.regionalGuildleves[1].abandoned, "character core should preserve regional guildleve row data");
    BAHAMUT_REQUIRE(character.npcLinkshells.size() == 2, "character core should map npc linkshell row count");
    BAHAMUT_REQUIRE(character.npcLinkshells[0].npcLinkshellId == 42, "character core should map npc linkshell id");
    BAHAMUT_REQUIRE(character.npcLinkshells[0].isCalling, "character core should map npc linkshell calling flag");
    BAHAMUT_REQUIRE(!character.npcLinkshells[0].isExtra, "character core should map npc linkshell extra flag");
    BAHAMUT_REQUIRE(character.npcLinkshells[1].isExtra, "character core should preserve npc linkshell row data");
}

TEST_CASE("Character core initializes only missing item modifiers", "[map][character-persistence]")
{
    ScopedFakeDatabase   fake;
    std::vector<RowStep> steps = MakeCharacterLoadSteps();
    steps[15]                  = Sel(
        kItemPackageColumns,
        { MakeInventoryItemRow(5001, 6001, 1, 1, false, false, 87840),
          MakeInventoryItemRow(5002, 6002, 1, 1, true, false, 87840, 0) });
    EnqueueCharacterLoadSteps(fake.db, steps);

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);
    BAHAMUT_REQUIRE((result.Succeeded() && result.character.has_value()), "character modifier initialization should load");

    const auto& items = result.character->itemPackages[0].items;
    BAHAMUT_REQUIRE(items.size() == 2, "character modifier initialization should keep both items");
    BAHAMUT_REQUIRE((items[0].modifiers.has_value() && items[0].modifiers->durability == 87840), "missing modifier row should use catalog durability");
    BAHAMUT_REQUIRE((items[1].modifiers.has_value() && items[1].modifiers->durability == 0), "stored zero durability should remain broken");
}

TEST_CASE("Character core seeds item ID floor from persisted max", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, MakeCharacterLoadSteps(), Sel({ "MAX(id)" }, { Row{ static_cast<std::int64_t>(0x6400000005LL) } }));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "character core query should succeed");
    BAHAMUT_REQUIRE(result.character.has_value(), "character core query should return character");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 27, "character core query should read the persisted max server item id once");

    const auto& maxQuery = fake.db.calls[1];
    BAHAMUT_REQUIRE(maxQuery.query == bahamut::map::kSelectMaxServerItemIdSql, "max server item id query should select MAX(id) within the namespace");
    BAHAMUT_REQUIRE(maxQuery.params.size() == 2, "max server item id query should bind the namespace bounds");
    BAHAMUT_REQUIRE(ParamAs<std::uint64_t>(maxQuery.params[0]) == 429496729600ULL, "max server item id query should bind the namespace base");
    BAHAMUT_REQUIRE(ParamAs<std::uint64_t>(maxQuery.params[1]) == 0x64FFFFFFFFULL, "max server item id query should bind the namespace ceiling");
    BAHAMUT_REQUIRE(result.character->nextGeneratedServerItemIdFloor == 0x6400000006ULL, "generated id floor should seed one past the persisted max");
}

TEST_CASE("Character core item ID floor falls back when namespace empty", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, MakeCharacterLoadSteps(), Sel({ "MAX(id)" }, { Row{ Cell{} } }));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "character core query should succeed");
    BAHAMUT_REQUIRE(result.character.has_value(), "character core query should return character");
    BAHAMUT_REQUIRE(result.character->nextGeneratedServerItemIdFloor == 0x6400000001ULL, "an empty namespace should fall back to base + 1");
}

TEST_CASE("Character core fails when max item ID query fails", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, MakeCharacterLoadSteps(), Fail());

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "a failed max server item id query should fail the character load");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "a failed max server item id query should report a query failure");
    BAHAMUT_REQUIRE(!result.character.has_value(), "a failed max server item id query should not return a character");
}

TEST_CASE("Destination zone overrides current zone", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, MakeCharacterLoadSteps(MakeCharacterRow(23001, 24002)));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "destination zone character query should succeed");
    BAHAMUT_REQUIRE(result.character->currentZoneId == 23001, "character should preserve currentZoneId");
    BAHAMUT_REQUIRE(result.character->destinationZoneId == 24002, "character should preserve destinationZoneId");
    BAHAMUT_REQUIRE(result.character->EffectiveZoneId() == 24002, "destinationZoneId should override currentZoneId like Project");
}

TEST_CASE("Text float columns map to character position", "[map][character-persistence]")
{
    Row row = MakeCharacterRow();
    row[2]  = std::string("10.5"); // position_x as a DECIMAL-typed text cell

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, MakeCharacterLoadSteps(row));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "text float character query should succeed");
    BAHAMUT_REQUIRE(result.character->position.x == 10.5, "text float character query should map positionX");
}

TEST_CASE("Null and empty private areas map to no private area", "[map][character-persistence]")
{
    ScopedFakeDatabase nullFake;
    EnqueueCharacterLoadSteps(nullFake.db, MakeCharacterLoadSteps(MakeCharacterRow(23001, 0, Cell{})));
    bahamut::map::CharacterLoadResult nullResult = bahamut::map::LoadCharacterCore(100);

    ScopedFakeDatabase emptyFake;
    EnqueueCharacterLoadSteps(emptyFake.db, MakeCharacterLoadSteps(MakeCharacterRow(23001, 0, std::string(""))));
    bahamut::map::CharacterLoadResult emptyResult = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(nullResult.Succeeded(), "null private area character query should succeed");
    BAHAMUT_REQUIRE(!nullResult.character->currentPrivateArea.has_value(), "null currentPrivateArea should map to no private area");
    BAHAMUT_REQUIRE(emptyResult.Succeeded(), "empty private area character query should succeed");
    BAHAMUT_REQUIRE(!emptyResult.character->currentPrivateArea.has_value(), "empty currentPrivateArea should map to no private area");
}

TEST_CASE("Character core empty query maps to not found", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kCoreColumns, {});

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "missing character query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::NotFound, "missing character query should report not found");
    BAHAMUT_REQUIRE(!result.character.has_value(), "missing character query should not return character");
}

TEST_CASE("Character core query failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed character query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed character query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed character query should preserve db status");
    BAHAMUT_REQUIRE(!result.character.has_value(), "failed character query should not return character");
}

TEST_CASE("Character core rejects missing class levels", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, WithEmptyInventoryRows({ Sel(kCoreColumns, { MakeCharacterRow() }), Sel({}, {}), Sel({}, {}), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}) }));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "missing class levels should fail character load");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::NotFound, "missing class levels should report not found");
    BAHAMUT_REQUIRE(!result.character.has_value(), "missing class levels should not return a character");
}

TEST_CASE("Zero active class level derives level one", "[map][character-persistence]")
{
    Row levels = MakeClassLevelsRow();
    levels[5]  = static_cast<std::int64_t>(0);

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, WithEmptyInventoryRows({ Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { levels }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}) }));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "zero active class level should still load");
    BAHAMUT_REQUIRE(result.character->classLevels.thm == 0, "zero active class level should map the stored class value");
    BAHAMUT_REQUIRE(result.character->parameters.mainSkillLevel == 0, "zero active class level should defer the level-one runtime projection");
}

TEST_CASE("Explicit appearance base ID overrides tribe model", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, WithEmptyInventoryRows({ Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow(5000) }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}) }));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "explicit appearance base id query should succeed");
    BAHAMUT_REQUIRE(result.character->appearance.baseId == 5000, "explicit appearance base id should be preserved");
    BAHAMUT_REQUIRE(result.character->appearance.modelId == 5000, "explicit appearance base id should become model id");
}

TEST_CASE("Missing appearance row keeps defaults", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, WithEmptyInventoryRows({ Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}) }));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "missing appearance row should still succeed");
    BAHAMUT_REQUIRE(result.character->appearance.modelId == 0, "missing appearance row should keep default model id");
    BAHAMUT_REQUIRE(result.character->appearance.GetId(bahamut::map::CharacterAppearanceSlot::MainHand) == 0, "missing appearance row should keep default appearance ids");
}

TEST_CASE("Appearance query failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Fail() });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed appearance query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed appearance query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed appearance query should preserve db status");
}

TEST_CASE("Invalid appearance row maps to invalid row", "[map][character-persistence]")
{
    Row row             = MakeAppearanceRow();
    row[row.size() - 1] = Cell{}; // null right_ear: a required column missing from the row

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { row }) });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid appearance row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::InvalidRow, "invalid appearance row should report invalid row");
}

TEST_CASE("Missing status effect rows keep defaults", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, WithEmptyInventoryRows({ Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}) }));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "missing status effect rows should still succeed");
    BAHAMUT_REQUIRE(result.character->statusEffects.empty(), "missing status effect rows should keep empty status effects");
}

TEST_CASE("Status effects query failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Fail() });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed status effects query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed status effects query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed status effects query should preserve db status");
}

TEST_CASE("Invalid status effect rows map to invalid row", "[map][character-persistence]")
{
    Row row             = MakeStatusEffectRow();
    row[row.size() - 1] = Cell{}; // null extra: a required column missing from the row

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel(kStatusEffectColumns, { row }) });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid status effect row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::InvalidRow, "invalid status effect row should report invalid row");
}

TEST_CASE("Raw status effect IDs map to invalid row", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel(kStatusEffectColumns, { MakeStatusEffectRow(55) }) });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "raw status effect ids should not load");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::InvalidRow, "raw status effect ids should report invalid row");
}

TEST_CASE("Chocobo rental issue saves and reloads absolute expiry", "[map][mount][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);
    bahamut::map::CharacterCore issued;
    issued.id = 100U;
    REQUIRE(bahamut::map::StartChocoboRental(issued, 2U, 3999999880U).Succeeded());
    CHECK(issued.chocobo.rentalExpireTime == 4000000000U);
    CHECK(issued.chocobo.rentalMinLeft == 2U);
    REQUIRE(fake.db.calls.size() == 1U);
    CHECK(fake.db.calls.front().query == bahamut::map::kSaveChocoboRentalSql);
    const auto& params = fake.db.calls.front().params;
    REQUIRE(params.size() == 3U);
    CHECK(ParamAs<std::uint32_t>(params[0]) == 100U);
    CHECK(ParamAs<std::uint32_t>(params[1]) == 4000000000U);
    CHECK(ParamAs<std::uint32_t>(params[2]) == 4000000000U);

    auto              steps       = MakeCharacterLoadSteps();
    const std::size_t stateColumn = static_cast<std::size_t>(
        std::find(kCoreColumns.begin(), kCoreColumns.end(), "actor_state") - kCoreColumns.begin());
    // The running rental alone decides the mounted state, whatever the row holds.
    const auto storedState        = GENERATE(bahamut::protocol::map::kSetActorStatePassive, bahamut::protocol::map::kSetActorStateMounted);
    steps[0].rows[0][stateColumn] = static_cast<std::int64_t>(storedState);
    steps[5].rows[0][0]           = static_cast<std::int64_t>(0);
    steps[5].rows[0].back()       = static_cast<std::uint64_t>(ParamAs<std::uint32_t>(params[1]));
    EnqueueCharacterLoadSteps(fake.db, std::move(steps));
    const auto loaded = bahamut::map::LoadCharacterCore(100U);
    REQUIRE(loaded.Succeeded());
    CHECK(loaded.character->chocobo.rentalExpireTime == 4000000000U);
    CHECK(loaded.character->chocobo.rentalMinLeft == 255U);
    CHECK_FALSE(loaded.character->chocobo.hasChocobo);
    CHECK(loaded.character->chocobo.mountState == bahamut::map::kCharacterMountStateChocobo);
    CHECK(loaded.character->actorState == bahamut::protocol::map::kSetActorStateMounted);
}

TEST_CASE("Chocobo load ignores a stored mounted actor state", "[map][mount][character-persistence]")
{
    ScopedFakeDatabase fake;
    auto               steps       = MakeCharacterLoadSteps();
    const std::size_t  stateColumn = static_cast<std::size_t>(
        std::find(kCoreColumns.begin(), kCoreColumns.end(), "actor_state") - kCoreColumns.begin());
    steps[0].rows[0][stateColumn] = static_cast<std::int64_t>(bahamut::protocol::map::kSetActorStateMounted);
    steps[5].rows[0][0]           = static_cast<std::int64_t>(1);
    steps[5].rows[0].back()       = static_cast<std::uint64_t>(0);
    EnqueueCharacterLoadSteps(fake.db, std::move(steps));
    const auto loaded = bahamut::map::LoadCharacterCore(100U);
    REQUIRE(loaded.Succeeded());
    CHECK(loaded.character->chocobo.hasChocobo);
    CHECK(loaded.character->chocobo.mountState == bahamut::map::kCharacterMountStateNone);
    CHECK(loaded.character->actorState == bahamut::protocol::map::kSetActorStatePassive);
}

TEST_CASE("Chocobo non-login expired load has no rental write", "[map][mount][character-persistence]")
{
    ScopedFakeDatabase fake;
    auto               steps       = MakeCharacterLoadSteps();
    const std::size_t  stateColumn = static_cast<std::size_t>(
        std::find(kCoreColumns.begin(), kCoreColumns.end(), "actor_state") - kCoreColumns.begin());
    steps[0].rows[0][stateColumn] = static_cast<std::int64_t>(bahamut::protocol::map::kSetActorStateMounted);
    steps[5].rows[0][0]           = static_cast<std::int64_t>(0);
    steps[5].rows[0][1]           = static_cast<std::int64_t>(0);
    steps[5].rows[0].back()       = static_cast<std::uint64_t>(1);
    EnqueueCharacterLoadSteps(fake.db, std::move(steps));
    const auto loaded = bahamut::map::LoadCharacterCore(100U);
    REQUIRE(loaded.Succeeded());
    CHECK(fake.db.calls.size() == 27U);
    CHECK(std::none_of(fake.db.calls.begin(), fake.db.calls.end(), [](const auto& call)
                       {
                           return call.query.find("chara_chocobo") != std::string::npos &&
                                  !call.query.starts_with("SELECT ");
                       }));
    CHECK(loaded.character->chocobo.rentalExpireTime == 0U);
    CHECK(loaded.character->chocobo.rentalMinLeft == 0U);
    CHECK(loaded.character->chocobo.mountState == bahamut::map::kCharacterMountStateNone);
    CHECK(loaded.character->actorState == bahamut::protocol::map::kSetActorStatePassive);
    CHECK_FALSE(loaded.character->chocobo.hasChocobo);
}

TEST_CASE("Chocobo login after expiry tolerates failed cleanup", "[map][mount][character-persistence]")
{
    const bool         cleanupSucceeds = GENERATE(true, false);
    ScopedFakeDatabase fake;
    auto               steps   = MakeCharacterLoadSteps();
    const auto         setCore = [&](std::string_view column, Cell value)
    {
        const auto found = std::find(kCoreColumns.begin(), kCoreColumns.end(), column);
        REQUIRE(found != kCoreColumns.end());
        steps[0].rows[0][static_cast<std::size_t>(found - kCoreColumns.begin())] = std::move(value);
    };
    setCore("actor_state", static_cast<std::int64_t>(bahamut::protocol::map::kSetActorStateMounted));
    setCore("current_title", static_cast<std::int64_t>(0));
    steps[5].rows[0][0]     = static_cast<std::int64_t>(0);
    steps[5].rows[0][1]     = static_cast<std::int64_t>(0);
    steps[5].rows[0].back() = static_cast<std::uint64_t>(1);
    steps[13]               = Sel(kRegionalGuildleveColumns, {});
    fake.db.enqueueUpdate(0); // admission transaction begin
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::uint64_t>(100) } });
    fake.db.enqueueSelect({}, {}); // no airship booking
    EnqueueCharacterLoadSteps(fake.db, std::move(steps));
    fake.db.enqueueUpdate(0);      // admission transaction commit
    fake.db.enqueueSelect({}, {}); // no jail origin
    fake.db.enqueueSelect({}, {}); // no saved hotbar recasts
    if (cleanupSucceeds)
    {
        fake.db.enqueueUpdate(1);
    }
    else
    {
        fake.db.enqueueFailure(0);
    }

    bahamut::map::MapSessionContainer sessions;
    const auto                        plan = sessions.ApplySessionBegin(
        { 100U, true }, MakeZoneRegistry());
    REQUIRE(plan.Succeeded());
    const auto* session = sessions.GetSession(100U);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    CHECK(session->character->chocobo.rentalExpireTime == 0U);
    CHECK(session->character->chocobo.rentalMinLeft == 0U);
    CHECK(session->character->chocobo.mountState == bahamut::map::kCharacterMountStateNone);
    CHECK(session->character->actorState == bahamut::protocol::map::kSetActorStatePassive);
    const auto& cleanup = fake.db.calls.back();
    CHECK(cleanup.query == "UPDATE chara_chocobo SET rental_expire_time = 0 "
                           "WHERE character_id = ? AND rental_expire_time > 0 AND rental_expire_time <= ?");
    REQUIRE(cleanup.params.size() == 2U);
    CHECK(ParamAs<std::uint32_t>(cleanup.params[0]) == 100U);
    CHECK(ParamAs<std::uint32_t>(cleanup.params[1]) >= 1U);
}

TEST_CASE("Chocobo failed rental save preserves live state", "[map][mount][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);
    bahamut::map::CharacterCore character;
    character.id                       = 100U;
    character.chocobo.rentalExpireTime = 1700000600U;
    character.chocobo.rentalMinLeft    = 10U;
    CHECK_FALSE(bahamut::map::StartChocoboRental(character, 2U, 1700000000U).Succeeded());
    CHECK(character.chocobo.rentalExpireTime == 1700000600U);
    CHECK(character.chocobo.rentalMinLeft == 10U);
}

TEST_CASE("Missing chocobo rows keep defaults", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, WithEmptyInventoryRows({ Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel({}, {}), Sel(kTimersColumns, { MakeTimersRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}) }));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "missing chocobo row should still succeed");
    BAHAMUT_REQUIRE(!result.character->chocobo.hasChocobo, "missing chocobo row should keep hasChocobo default");
    BAHAMUT_REQUIRE(!result.character->chocobo.chocoboAppearance.has_value(), "missing chocobo row should keep appearance empty");
    BAHAMUT_REQUIRE(result.character->chocobo.chocoboName.empty(), "missing chocobo row should keep name empty");
}

TEST_CASE("Nullable chocobo fields keep defaults", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, WithEmptyInventoryRows({ Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow(Cell{}, Cell{}) }), Sel(kTimersColumns, { MakeTimersRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}) }));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "nullable chocobo fields should still succeed");
    BAHAMUT_REQUIRE(result.character->chocobo.hasChocobo, "nullable chocobo row should still map hasChocobo");
    BAHAMUT_REQUIRE(!result.character->chocobo.chocoboAppearance.has_value(), "nullable chocobo appearance should stay empty");
    BAHAMUT_REQUIRE(result.character->chocobo.chocoboName.empty(), "nullable chocobo name should map to empty string");
}

TEST_CASE("Chocobo query failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Fail() });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed chocobo query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed chocobo query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed chocobo query should preserve db status");
}

TEST_CASE("Invalid chocobo rows map to invalid row", "[map][character-persistence]")
{
    Row row = MakeChocoboRow();
    row[0]  = Cell{};

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { row }) });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid chocobo row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::InvalidRow, "invalid chocobo row should report invalid row");
}

TEST_CASE("Missing companion row keeps defaults", "[map][character-persistence]")
{
    std::vector<RowStep> steps = WithEmptyItemPackageRows({ Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel(kLocalGuildleveColumns, { MakeLocalGuildleveRow() }), Sel(kRegionalGuildleveColumns, { MakeRegionalGuildleveRow() }), Sel(kNpcLinkshellColumns, { MakeNpcLinkshellRow() }) });
    steps.push_back(Sel(kEquipmentColumns, { MakeEquipmentRow() }));
    steps.push_back(Sel({}, {})); // missing companion row
    steps.push_back(Sel(kCharacterVarColumns, {}));

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, std::move(steps));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    // A companionless character carries the same values chara_companion defaults
    // to and the 0x01A3 packet ships, so zero never reaches the client.
    BAHAMUT_REQUIRE(result.Succeeded(), "missing companion row should still succeed");
    BAHAMUT_REQUIRE(result.character->companion.skin == 1, "missing companion row should keep the skin default");
    BAHAMUT_REQUIRE(result.character->companion.personality == 1, "missing companion row should keep the personality default");
    BAHAMUT_REQUIRE(result.character->companion.coordinate == 1, "missing companion row should keep the coordinate default");
    BAHAMUT_REQUIRE(result.character->companion.nickname == "???", "missing companion row should keep the placeholder nickname");
}

TEST_CASE("Companion query failure maps to query failed", "[map][character-persistence]")
{
    std::vector<RowStep> steps = WithEmptyItemPackageRows({ Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel(kLocalGuildleveColumns, { MakeLocalGuildleveRow() }), Sel(kRegionalGuildleveColumns, { MakeRegionalGuildleveRow() }), Sel(kNpcLinkshellColumns, { MakeNpcLinkshellRow() }) });
    steps.push_back(Sel(kEquipmentColumns, { MakeEquipmentRow() }));
    steps.push_back(Fail());

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, std::move(steps));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed companion query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed companion query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed companion query should preserve db status");
}

TEST_CASE("Invalid companion rows map to invalid row", "[map][character-persistence]")
{
    Row row = MakeCompanionRow();
    row[0]  = Cell{};

    std::vector<RowStep> steps = WithEmptyItemPackageRows({ Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel(kLocalGuildleveColumns, { MakeLocalGuildleveRow() }), Sel(kRegionalGuildleveColumns, { MakeRegionalGuildleveRow() }), Sel(kNpcLinkshellColumns, { MakeNpcLinkshellRow() }) });
    steps.push_back(Sel(kEquipmentColumns, { MakeEquipmentRow() }));
    steps.push_back(Sel(kCompanionColumns, { row }));

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, std::move(steps));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid companion row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::InvalidRow, "invalid companion row should report invalid row");
}

TEST_CASE("Missing timer rows keep defaults", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, WithEmptyInventoryRows({ Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}) }));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "missing timer row should still succeed");
    BAHAMUT_REQUIRE(result.character->timers.GetValue(bahamut::map::CharacterTimerSlot::ThousandMaws) == 0, "missing timer row should keep first timer default");
    BAHAMUT_REQUIRE(result.character->timers.GetValue(bahamut::map::CharacterTimerSlot::Skirmish) == 0, "missing timer row should keep final timer default");
}

TEST_CASE("Timers query failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Fail() });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed timers query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed timers query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed timers query should preserve db status");
}

TEST_CASE("Invalid timer rows map to invalid row", "[map][character-persistence]")
{
    Row row             = MakeTimersRow();
    row[row.size() - 1] = Cell{}; // null skirmish: a required column missing from the row

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { row }) });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid timer row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::InvalidRow, "invalid timer row should report invalid row");
}

TEST_CASE("Missing hotbar rows keep defaults", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, WithEmptyInventoryRows({ Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}) }));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "missing hotbar rows should still succeed");
    BAHAMUT_REQUIRE(result.character->hotbar.classId == bahamut::ClassId::Thm, "missing hotbar rows should still track active class id");
    BAHAMUT_REQUIRE(result.character->hotbar.commandBorder == bahamut::map::kCharacterHotbarCommandBorder, "missing hotbar rows should keep command border");
    BAHAMUT_REQUIRE(result.character->hotbar.entries.empty(), "missing hotbar rows should keep empty entries");
}

TEST_CASE("Hotbar query failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Fail() });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed hotbar query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed hotbar query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed hotbar query should preserve db status");
}

TEST_CASE("Missing scenario quest rows keep defaults", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, WithEmptyInventoryRows({ Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}) }));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "missing scenario quest rows should still succeed");
    BAHAMUT_REQUIRE(result.character->scenarioQuests.empty(), "missing scenario quest rows should keep empty scenario quests");
    BAHAMUT_REQUIRE(result.character->completedQuests.empty(), "missing completed quest rows should keep empty completed quests");
}

TEST_CASE("Nullable scenario quest fields keep defaults", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, WithEmptyInventoryRows({ Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel(kScenarioQuestColumns, { MakeScenarioQuestRow(6, 90003, Cell{}, Cell{}, Cell{}) }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}) }));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "nullable scenario quest row should still succeed");
    BAHAMUT_REQUIRE(result.character->scenarioQuests.size() == 1, "nullable scenario quest row should be retained");
    BAHAMUT_REQUIRE(result.character->scenarioQuests[0].questData == "{}", "null scenario quest data should default to empty JSON");
    BAHAMUT_REQUIRE(result.character->scenarioQuests[0].questFlags == 0, "null scenario quest flags should default to zero");
    BAHAMUT_REQUIRE(result.character->scenarioQuests[0].currentPhase == 0, "null scenario quest phase should default to zero");
}

TEST_CASE("Completed quest rows map to completed quests", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, WithEmptyInventoryRows({ Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel({}, {}), Sel(kCompletedQuestColumns, { MakeCompletedQuestRow(90005), MakeCompletedQuestRow(90006) }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}) }));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "completed quest rows should succeed");
    BAHAMUT_REQUIRE(fake.db.calls[11].query == bahamut::map::kGetCharacterCompletedQuestsSql, "completed quest query should use the completed quest select");
    BAHAMUT_REQUIRE(result.character->completedQuests.size() == 2, "completed quest rows should map row count");
    BAHAMUT_REQUIRE(result.character->completedQuests[0] == 90005, "completed quest rows should map first quest id");
    BAHAMUT_REQUIRE(result.character->completedQuests[1] == 90006, "completed quest rows should preserve row order");
}

TEST_CASE("Completed quest query failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel({}, {}), Fail(), Sel({}, {}), Sel({}, {}) });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed completed quest query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed completed quest query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed completed quest query should preserve db status");
}

TEST_CASE("Invalid completed quest rows map to invalid row", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel({}, {}), Sel(kCompletedQuestColumns, { Row{ Cell{} } }), Sel({}, {}), Sel({}, {}) });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid completed quest row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::InvalidRow, "invalid completed quest row should report invalid row");
}

TEST_CASE("Scenario quest query failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Fail() });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed scenario quest query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed scenario quest query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed scenario quest query should preserve db status");
}

TEST_CASE("Invalid scenario quest rows map to invalid row", "[map][character-persistence]")
{
    Row row                          = MakeScenarioQuestRow();
    row[kScenarioQuestCounter2Index] = Cell{}; // null current_counter_2: a required column missing from the row

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel(kScenarioQuestColumns, { row }) });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid scenario quest row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::InvalidRow, "invalid scenario quest row should report invalid row");
}

TEST_CASE("Missing guildleve rows keep defaults", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, WithEmptyInventoryRows({ Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel({}, {}) }));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "missing guildleve rows should still succeed");
    BAHAMUT_REQUIRE(result.character->localGuildleves.empty(), "missing local guildleve rows should keep empty local guildleves");
    BAHAMUT_REQUIRE(result.character->regionalGuildleves.empty(), "missing regional guildleve rows should keep empty regional guildleves");
}

TEST_CASE("Local guildleve query failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Fail() });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed local guildleve query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed local guildleve query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed local guildleve query should preserve db status");
}

TEST_CASE("Invalid local guildleve rows map to invalid row", "[map][character-persistence]")
{
    Row row = MakeLocalGuildleveRow();
    row[3]  = Cell{}; // null completed: a required legacy column missing from the row

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel(kLocalGuildleveColumns, { row }) });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid local guildleve row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::InvalidRow, "invalid local guildleve row should report invalid row");
}

TEST_CASE("Regional guildleve query failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel(kLocalGuildleveColumns, { MakeLocalGuildleveRow() }), Fail() });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed regional guildleve query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed regional guildleve query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed regional guildleve query should preserve db status");
}

TEST_CASE("Invalid regional guildleve rows map to invalid row", "[map][character-persistence]")
{
    Row row             = MakeRegionalGuildleveRow();
    row[row.size() - 1] = Cell{}; // null completed: a required column missing from the row

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel(kLocalGuildleveColumns, { MakeLocalGuildleveRow() }), Sel(kRegionalGuildleveColumns, { row }) });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid regional guildleve row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::InvalidRow, "invalid regional guildleve row should report invalid row");
}

TEST_CASE("Missing NPC linkshell rows keep defaults", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, WithEmptyInventoryRows({ Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel(kLocalGuildleveColumns, { MakeLocalGuildleveRow() }), Sel(kRegionalGuildleveColumns, { MakeRegionalGuildleveRow() }), Sel({}, {}) }));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "missing npc linkshell rows should still succeed");
    BAHAMUT_REQUIRE(result.character->npcLinkshells.empty(), "missing npc linkshell rows should keep empty npc linkshells");
}

TEST_CASE("NPC linkshell query failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel(kLocalGuildleveColumns, { MakeLocalGuildleveRow() }), Sel(kRegionalGuildleveColumns, { MakeRegionalGuildleveRow() }), Fail() });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed npc linkshell query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed npc linkshell query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed npc linkshell query should preserve db status");
}

TEST_CASE("Invalid NPC linkshell rows map to invalid row", "[map][character-persistence]")
{
    Row row             = MakeNpcLinkshellRow();
    row[row.size() - 1] = Cell{}; // null is_extra: a required column missing from the row

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel(kLocalGuildleveColumns, { MakeLocalGuildleveRow() }), Sel(kRegionalGuildleveColumns, { MakeRegionalGuildleveRow() }), Sel(kNpcLinkshellColumns, { row }) });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid npc linkshell row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::InvalidRow, "invalid npc linkshell row should report invalid row");
}

TEST_CASE("Out of range NPC linkshell rows map to invalid row", "[map][character-persistence]")
{
    Row row = MakeNpcLinkshellRow(bahamut::map::kNpcLinkshellChatCount, true, false);

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel(kLocalGuildleveColumns, { MakeLocalGuildleveRow() }), Sel(kRegionalGuildleveColumns, { MakeRegionalGuildleveRow() }), Sel(kNpcLinkshellColumns, { row }) });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "out-of-range npc linkshell row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::InvalidRow, "out-of-range npc linkshell row should report invalid row");
}

TEST_CASE("Missing item package rows keep defaults", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, WithEmptyInventoryRows({ Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel(kLocalGuildleveColumns, { MakeLocalGuildleveRow() }), Sel(kRegionalGuildleveColumns, { MakeRegionalGuildleveRow() }), Sel(kNpcLinkshellColumns, { MakeNpcLinkshellRow() }) }));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "missing item package rows should still succeed");
    BAHAMUT_REQUIRE(result.character->itemPackages.size() == bahamut::map::kCharacterLoadedItemPackages.size(), "missing item package rows should still create package entries");

    for (const bahamut::map::CharacterItemPackage& itemPackage : result.character->itemPackages)
    {
        BAHAMUT_REQUIRE(itemPackage.items.empty(), "missing item package rows should keep package items empty");
    }
}

TEST_CASE("Item package query failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel(kLocalGuildleveColumns, { MakeLocalGuildleveRow() }), Sel(kRegionalGuildleveColumns, { MakeRegionalGuildleveRow() }), Sel(kNpcLinkshellColumns, { MakeNpcLinkshellRow() }), Fail() });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed item package query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed item package query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed item package query should preserve db status");
}

TEST_CASE("Invalid item package rows map to invalid row", "[map][character-persistence]")
{
    Row row             = MakeInventoryItemRow();
    row[row.size() - 3] = Cell{}; // null materia5: a required column missing from the row

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel(kLocalGuildleveColumns, { MakeLocalGuildleveRow() }), Sel(kRegionalGuildleveColumns, { MakeRegionalGuildleveRow() }), Sel(kNpcLinkshellColumns, { MakeNpcLinkshellRow() }), Sel(kItemPackageColumns, { row }) });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid item package row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::InvalidRow, "invalid item package row should report invalid row");
}

TEST_CASE("Missing equipment rows keep defaults", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, WithEmptyInventoryRows({ Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel(kLocalGuildleveColumns, { MakeLocalGuildleveRow() }), Sel(kRegionalGuildleveColumns, { MakeRegionalGuildleveRow() }), Sel(kNpcLinkshellColumns, { MakeNpcLinkshellRow() }) }));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "missing equipment rows should still succeed");
    BAHAMUT_REQUIRE(result.character->activeEquipment.classId == bahamut::ClassId::Thm, "missing equipment rows should still track active class id");
    BAHAMUT_REQUIRE(result.character->activeEquipment.entries.empty(), "missing equipment rows should keep equipment empty");
}

TEST_CASE("Equipment query failure maps to query failed", "[map][character-persistence]")
{
    std::vector<RowStep> steps = WithEmptyItemPackageRows({ Sel(kCoreColumns, { MakeCharacterRow() }),
                                                            Sel(kClassLevelsColumns, { MakeClassLevelsRow() }),
                                                            Sel(kClassExperienceColumns, { MakeClassExperienceRow() }),
                                                            Sel(kAppearanceColumns, { MakeAppearanceRow() }),
                                                            Sel({}, {}),
                                                            Sel(kChocoboColumns, { MakeChocoboRow() }),
                                                            Sel(kTimersColumns, { MakeTimersRow() }),
                                                            Sel(kHotbarColumns, { MakeHotbarRow() }),
                                                            Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }),
                                                            Sel({}, {}),
                                                            Sel({}, {}),
                                                            Sel({}, {}),
                                                            Sel(kLocalGuildleveColumns, { MakeLocalGuildleveRow() }),
                                                            Sel(kRegionalGuildleveColumns, { MakeRegionalGuildleveRow() }),
                                                            Sel(kNpcLinkshellColumns, { MakeNpcLinkshellRow() }) });
    steps.push_back(Fail());

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, std::move(steps));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed equipment query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed equipment query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed equipment query should preserve db status");
}

TEST_CASE("Invalid equipment rows map to invalid row", "[map][character-persistence]")
{
    std::vector<RowStep> steps       = WithEmptyItemPackageRows({ Sel(kCoreColumns, { MakeCharacterRow() }),
                                                                  Sel(kClassLevelsColumns, { MakeClassLevelsRow() }),
                                                                  Sel(kClassExperienceColumns, { MakeClassExperienceRow() }),
                                                                  Sel(kAppearanceColumns, { MakeAppearanceRow() }),
                                                                  Sel({}, {}),
                                                                  Sel(kChocoboColumns, { MakeChocoboRow() }),
                                                                  Sel(kTimersColumns, { MakeTimersRow() }),
                                                                  Sel(kHotbarColumns, { MakeHotbarRow() }),
                                                                  Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }),
                                                                  Sel({}, {}),
                                                                  Sel({}, {}),
                                                                  Sel({}, {}),
                                                                  Sel(kLocalGuildleveColumns, { MakeLocalGuildleveRow() }),
                                                                  Sel(kRegionalGuildleveColumns, { MakeRegionalGuildleveRow() }),
                                                                  Sel(kNpcLinkshellColumns, { MakeNpcLinkshellRow() }) });
    const std::uint16_t  invalidSlot = static_cast<std::uint16_t>(bahamut::map::kCharacterEquipmentCapacity);
    steps.push_back(Sel(kEquipmentColumns, { MakeEquipmentRow(invalidSlot, 5001) }));

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, std::move(steps));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid equipment row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::InvalidRow, "invalid equipment row should report invalid row");
}

TEST_CASE("Class progress query failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Fail() });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed class levels query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed class levels query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed class levels query should preserve db status");
}

TEST_CASE("Invalid class progress rows map to invalid row", "[map][character-persistence]")
{
    Row row             = MakeClassLevelsRow();
    row[row.size() - 1] = Cell{}; // null fsh: a required column missing from the row

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { row }) });

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid class levels row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::InvalidRow, "invalid class levels row should report invalid row");
}

TEST_CASE("Loading character jail maps exact public origin", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(
        kCharacterJailColumns,
        { Row{ static_cast<std::int64_t>(23001), 10.5, 20.25, 30.75, 1.5, static_cast<std::int64_t>(2), Cell{}, static_cast<std::int64_t>(0) } });

    bahamut::map::CharacterJailLoadResult result = bahamut::map::LoadCharacterJail(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "public jail origin load should succeed");
    BAHAMUT_REQUIRE(result.origin.has_value(), "public jail origin load should return an origin");

    const bahamut::map::CharacterJailOrigin& origin = *result.origin;
    BAHAMUT_REQUIRE(origin.zoneId == 23001, "jail origin should preserve public zone");
    BAHAMUT_REQUIRE((origin.position.x == 10.5 && origin.position.y == 20.25 && origin.position.z == 30.75 && origin.position.rotation == 1.5), "jail origin should preserve exact position");
    BAHAMUT_REQUIRE(origin.spawnType == 2, "jail origin should preserve spawn type");
    BAHAMUT_REQUIRE(!origin.privateArea.has_value(), "public jail origin should have no private area");
    BAHAMUT_REQUIRE(origin.privateAreaType == 0, "public jail origin should preserve zero private area type");
}

TEST_CASE("Loading character jail maps exact private origin", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(
        kCharacterJailColumns,
        { Row{ static_cast<std::int64_t>(180), -1.0, 2.0, 3.0, 0.25, static_cast<std::int64_t>(7), std::string("innRoom"), static_cast<std::int64_t>(9) } });

    bahamut::map::CharacterJailLoadResult result = bahamut::map::LoadCharacterJail(100);
    BAHAMUT_REQUIRE((result.Succeeded() && result.origin.has_value()), "private jail origin load should return an origin");
    BAHAMUT_REQUIRE((result.origin->zoneId == 180 && result.origin->position.x == -1.0), "private jail origin should preserve zone and position");
    BAHAMUT_REQUIRE(result.origin->spawnType == 7, "private jail origin should preserve spawn type");
    BAHAMUT_REQUIRE((result.origin->privateArea.has_value() && *result.origin->privateArea == "innRoom"), "private jail origin should preserve private area");
    BAHAMUT_REQUIRE(result.origin->privateAreaType == 9, "private jail origin should preserve private area type");
}

TEST_CASE("Loading character jail query failure fails closed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::CharacterJailLoadResult result = bahamut::map::LoadCharacterJail(100);
    BAHAMUT_REQUIRE(!result.Succeeded(), "failed jail origin query should fail closed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed jail origin query should report QueryFailed");
    BAHAMUT_REQUIRE(!result.origin.has_value(), "failed jail origin query should not return an origin");
}

bahamut::map::CharacterJailOrigin MakeJailOriginFixture()
{
    bahamut::map::CharacterJailOrigin origin;
    origin.zoneId          = 184;
    origin.position        = { 4.500, 5.500, 6.500, 0.750 };
    origin.spawnType       = 3;
    origin.privateArea     = "privateRoom";
    origin.privateAreaType = 11;
    return origin;
}

TEST_CASE("Saving character jail executes the upsert", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);
    const bahamut::map::CharacterJailOrigin origin = MakeJailOriginFixture();

    bahamut::map::CharacterSaveResult result = bahamut::map::SaveCharacterJail(100, origin);
    BAHAMUT_REQUIRE(result.Succeeded(), "save jail origin should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 1, "save jail origin should preserve affected rows");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "save jail origin should execute one upsert");

    const auto& query = fake.db.calls.front();
    BAHAMUT_REQUIRE(query.query == bahamut::map::kSaveCharacterJailSql, "save jail origin should use chara_jail upsert");
    BAHAMUT_REQUIRE(query.params.size() == 17, "save jail origin should bind insert and update fields");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 100, "save jail origin should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[1]) == 184, "save jail origin should bind zone id");
    BAHAMUT_REQUIRE((ParamAs<double>(query.params[2]) == 4.5 && ParamAs<double>(query.params[5]) == 0.75), "save jail origin should bind exact position");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(query.params[6]) == 3, "save jail origin should bind spawn type");
    BAHAMUT_REQUIRE(ParamAs<std::string>(query.params[7]) == "privateRoom", "save jail origin should bind private area");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[8]) == 11, "save jail origin should bind private area type");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[9]) == 184, "save jail origin should bind duplicate-key zone id");
}

TEST_CASE("Saving character jail failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::SaveCharacterJail(100, MakeJailOriginFixture());
    BAHAMUT_REQUIRE(!result.Succeeded(), "failed jail origin save should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed jail origin save should report QueryFailed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed jail origin save should preserve DB status");
}

TEST_CASE("Deleting character jail executes the delete", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    bahamut::map::CharacterSaveResult result = bahamut::map::DeleteCharacterJail(100);
    BAHAMUT_REQUIRE(result.Succeeded(), "delete jail origin should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 1, "delete jail origin should preserve affected rows");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "delete jail origin should execute one delete");

    BAHAMUT_REQUIRE(fake.db.calls.front().query == bahamut::map::kDeleteCharacterJailSql, "delete jail origin should use chara_jail delete");
    BAHAMUT_REQUIRE((fake.db.calls.front().params.size() == 1 && ParamAs<std::uint32_t>(fake.db.calls.front().params[0]) == 100), "delete jail origin should bind character id");
}

TEST_CASE("Saving player position executes the update", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    bahamut::map::CharacterCore character;
    character.id                     = 0x100;
    character.position.x             = 10.500;
    character.position.y             = 20.250;
    character.position.z             = 30.750;
    character.position.rotation      = 1.500;
    character.currentZoneId          = 24002;
    character.destinationZoneId      = 0;
    character.destinationSpawnType   = 0;
    character.currentPrivateArea     = "innRoom";
    character.currentPrivateAreaType = 7;

    bahamut::map::CharacterSaveResult result = bahamut::map::SavePlayerPosition(character);

    BAHAMUT_REQUIRE(result.Succeeded(), "save player position should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 1, "save player position should preserve affected row count");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "save player position should execute one update");

    const auto& query = fake.db.calls.front();

    BAHAMUT_REQUIRE(query.query == bahamut::map::kSavePlayerPositionSql, "save player position should use chara update");
    BAHAMUT_REQUIRE(query.params.size() == 19, "save player position should bind all update parameters");
    BAHAMUT_REQUIRE(ParamAs<double>(query.params[0]) == 10.5, "save player position should bind positionX");
    BAHAMUT_REQUIRE(ParamAs<double>(query.params[1]) == 20.25, "save player position should bind positionY");
    BAHAMUT_REQUIRE(ParamAs<double>(query.params[2]) == 30.75, "save player position should bind positionZ");
    BAHAMUT_REQUIRE(ParamAs<double>(query.params[3]) == 1.5, "save player position should bind rotation");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[4]) == 0, "save player position should bind cleared destinationZoneId");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(query.params[5]) == 0, "save player position should bind cleared destinationSpawnType");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[6]) == 24002, "save player position should bind currentZoneId");
    BAHAMUT_REQUIRE(ParamAs<std::string>(query.params[7]) == "innRoom", "save player position should bind currentPrivateArea");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[8]) == 7, "save player position should bind currentPrivateAreaType");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[9]) == 0, "save player position without a return point should bind a zero return zone");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[18]) == 0x100, "save player position should bind character id");
}

TEST_CASE("Saving player position binds content return point", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    bahamut::map::CharacterCore character;
    character.id            = 0x100;
    character.currentZoneId = 209;
    character.contentReturn = bahamut::map::CharacterContentReturn{
        206,
        bahamut::map::CharacterPosition{ 4.5, 5.5, 6.5, 0.75 }
    };

    bahamut::map::CharacterSaveResult result = bahamut::map::SavePlayerPosition(character);
    BAHAMUT_REQUIRE(result.Succeeded(), "save player position with a return point should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "save player position with a return point should execute one update");

    const auto& liveParams = fake.db.calls.front().params;
    BAHAMUT_REQUIRE((liveParams.size() == 19 && ParamAs<std::uint32_t>(liveParams[4]) == 0 && ParamAs<std::uint8_t>(liveParams[5]) == 0 && ParamAs<std::uint32_t>(liveParams[9]) == 206), "a live save inside content should keep the destination clear and bind the return point");

    fake.db.enqueueUpdate(1);
    result = bahamut::map::SavePlayerPosition(character, bahamut::map::PositionSaveRouting::SessionEnd);
    BAHAMUT_REQUIRE(result.Succeeded(), "session end save with a return point should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 2, "session end save with a return point should execute one update");

    const auto& params = fake.db.calls.back().params;
    BAHAMUT_REQUIRE(params.size() == 19, "save player position should bind every return point slot");
    BAHAMUT_REQUIRE((ParamAs<std::uint32_t>(params[4]) == 206 && ParamAs<std::uint8_t>(params[5]) == bahamut::map::kContentReturnSpawnType), "the session end save inside content should route the next login to the return zone");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(params[6]) == 209, "a save inside content should keep the current zone");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(params[9]) == 206, "return point should bind its zone");
    BAHAMUT_REQUIRE((ParamAs<std::uint32_t>(params[10]) == 206 && ParamAs<double>(params[11]) == 4.5), "return point should bind its zone guard and x");
    BAHAMUT_REQUIRE((ParamAs<std::uint32_t>(params[12]) == 206 && ParamAs<double>(params[13]) == 5.5), "return point should bind its zone guard and y");
    BAHAMUT_REQUIRE((ParamAs<std::uint32_t>(params[14]) == 206 && ParamAs<double>(params[15]) == 6.5), "return point should bind its zone guard and z");
    BAHAMUT_REQUIRE((ParamAs<std::uint32_t>(params[16]) == 206 && ParamAs<double>(params[17]) == 0.75), "return point should bind its zone guard and rotation");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(params[18]) == 0x100, "return point save should bind character id");
}

TEST_CASE("Character core loads content return point", "[map][character-persistence]")
{
    Row complete                           = MakeCharacterRow();
    complete[kContentReturnZoneColumn]     = static_cast<std::int64_t>(206);
    complete[kContentReturnZoneColumn + 1] = 4.5;
    complete[kContentReturnZoneColumn + 2] = 5.5;
    complete[kContentReturnZoneColumn + 3] = 6.5;
    complete[kContentReturnZoneColumn + 4] = 0.75;
    Row partial                            = complete;
    partial[kContentReturnZoneColumn + 2]  = Cell{};

    {
        ScopedFakeDatabase fake;
        EnqueueCharacterLoadSteps(fake.db, MakeCharacterLoadSteps(complete));
        const bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);
        BAHAMUT_REQUIRE((result.Succeeded() && result.character.has_value()), "return point character query should succeed");
        BAHAMUT_REQUIRE((result.character->contentReturn.has_value() && result.character->contentReturn->zoneId == 206 && result.character->contentReturn->position.x == 4.5 && result.character->contentReturn->position.y == 5.5 && result.character->contentReturn->position.z == 6.5 && result.character->contentReturn->position.rotation == 0.75), "a complete return point row should load");
    }

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, MakeCharacterLoadSteps(partial));
    const bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);
    BAHAMUT_REQUIRE((result.Succeeded() && result.character.has_value()), "partial return point character query should succeed");
    BAHAMUT_REQUIRE(!result.character->contentReturn.has_value(), "a partial return point row should load no return point");
}

TEST_CASE("Content return point restore consumes the recorded point", "[map][character-persistence]")
{
    bahamut::map::CharacterCore character;
    character.currentZoneId          = 209;
    character.position               = { 900.0, 10.0, -900.0, 1.0 };
    character.currentPrivateArea     = "SimpleContent30010";
    character.currentPrivateAreaType = 1;

    bahamut::map::CharacterCore unrecorded = character;
    BAHAMUT_REQUIRE(!bahamut::map::RestoreContentReturnPoint(unrecorded), "restore without a return point should report nothing restored");
    BAHAMUT_REQUIRE((unrecorded.currentPrivateArea == character.currentPrivateArea && unrecorded.position.x == 900.0 && unrecorded.destinationZoneId == 0), "restore without a return point should change nothing");

    character.contentReturn = bahamut::map::CharacterContentReturn{
        206,
        bahamut::map::CharacterPosition{ 4.5, 5.5, 6.5, 0.75 }
    };
    BAHAMUT_REQUIRE(bahamut::map::RestoreContentReturnPoint(character), "restore should use the recorded point");
    BAHAMUT_REQUIRE((character.currentZoneId == 209 && character.destinationZoneId == 206 && character.EffectiveZoneId() == 206), "restore should keep the current zone and route to the return zone");
    BAHAMUT_REQUIRE(character.destinationSpawnType == bahamut::map::kContentReturnSpawnType, "restore should use the content return spawn type");
    BAHAMUT_REQUIRE((character.position.x == 4.5 && character.position.y == 5.5 && character.position.z == 6.5 && character.position.rotation == 0.75), "restore should place the character at the return position");
    BAHAMUT_REQUIRE((!character.currentPrivateArea.has_value() && character.currentPrivateAreaType == 0), "restore should leave the content private area");
    BAHAMUT_REQUIRE(!character.contentReturn.has_value(), "restore should consume the return point");
}

TEST_CASE("Content return point record keeps first point inside content", "[map][character-persistence]")
{
    bahamut::map::CharacterCore character;
    character.currentZoneId = 206;
    character.position      = { 4.5, 5.5, 6.5, 0.75 };
    bahamut::map::RecordContentReturnPoint(character, character.currentZoneId, character.position);
    BAHAMUT_REQUIRE((character.contentReturn.has_value() && character.contentReturn->zoneId == 206 && character.contentReturn->position.x == 4.5), "entering content from the public area should record the return point");

    character.currentZoneId            = 209;
    character.currentPrivateArea       = "SimpleContent30010";
    character.currentContentInstanceId = (static_cast<std::uint64_t>(0x100) << 32) | 1U;
    character.position                 = { 900.0, 10.0, -900.0, 1.0 };
    bahamut::map::RecordContentReturnPoint(character, character.currentZoneId, character.position);
    BAHAMUT_REQUIRE((character.contentReturn.has_value() && character.contentReturn->zoneId == 206 && character.contentReturn->position.x == 4.5), "a move between content areas should keep the first return point");
}

TEST_CASE("Saving player position failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::CharacterCore character;
    character.id = 0x100;

    bahamut::map::CharacterSaveResult result = bahamut::map::SavePlayerPosition(character);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed save player position should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed save player position should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed save player position should preserve db status");
}

TEST_CASE("Saving player class job executes atomic update", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    const bahamut::map::CharacterSaveResult result =
        bahamut::map::SavePlayerClassJob(0x100, bahamut::ClassId::Thm, bahamut::ClassId::Blm);
    BAHAMUT_REQUIRE(result.Succeeded(), "save player class and job should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 1, "save player class and job should preserve affected rows");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "save player class and job should execute one update");

    const auto& query = fake.db.calls.front();
    BAHAMUT_REQUIRE(query.query == bahamut::map::kSavePlayerClassJobSql, "save player class and job should use the atomic update");
    BAHAMUT_REQUIRE(query.params.size() == 3, "save player class and job should bind three parameters");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(query.params[0]) == 22, "save player class and job should bind class first");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(query.params[1]) == 26, "save player class and job should bind job second");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[2]) == 0x100, "save player class and job should bind character last");
}

TEST_CASE("Saving player class job failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    const bahamut::map::CharacterSaveResult result =
        bahamut::map::SavePlayerClassJob(0x100, bahamut::ClassId::Thm, bahamut::ClassId::Blm);
    BAHAMUT_REQUIRE(!result.Succeeded(), "failed class and job save should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed class and job save should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed class and job save should preserve DB status");
}

TEST_CASE("Saving character equipment appearance maps slots", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    bahamut::map::CharacterAppearance appearance;
    constexpr std::array              slots = {
        bahamut::map::CharacterAppearanceSlot::MainHand,
        bahamut::map::CharacterAppearanceSlot::OffHand,
        bahamut::map::CharacterAppearanceSlot::HeadGear,
        bahamut::map::CharacterAppearanceSlot::BodyGear,
        bahamut::map::CharacterAppearanceSlot::HandsGear,
        bahamut::map::CharacterAppearanceSlot::LegsGear,
        bahamut::map::CharacterAppearanceSlot::FeetGear,
        bahamut::map::CharacterAppearanceSlot::WaistGear,
        bahamut::map::CharacterAppearanceSlot::NeckGear,
        bahamut::map::CharacterAppearanceSlot::LeftWrist,
        bahamut::map::CharacterAppearanceSlot::RightWrist,
        bahamut::map::CharacterAppearanceSlot::LeftRingFinger,
        bahamut::map::CharacterAppearanceSlot::RightRingFinger,
        bahamut::map::CharacterAppearanceSlot::LeftEar,
        bahamut::map::CharacterAppearanceSlot::RightEar,
    };
    for (std::size_t index = 0; index < slots.size(); ++index)
    {
        appearance.appearanceIds[static_cast<std::size_t>(slots[index])] =
            static_cast<std::uint32_t>(index + 1);
    }

    const bahamut::map::CharacterSaveResult result =
        bahamut::map::SaveCharacterEquipmentAppearance(0x100, appearance);
    BAHAMUT_REQUIRE(result.Succeeded(), "equipment appearance save should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "equipment appearance save should execute one update");

    const auto& query = fake.db.calls.front();
    BAHAMUT_REQUIRE(query.query == bahamut::map::kSaveCharacterEquipmentAppearanceSql, "equipment appearance save should use the appearance update");
    BAHAMUT_REQUIRE(query.params.size() == 16, "equipment appearance save should bind fifteen slots and the character");

    for (std::size_t index = 0; index < slots.size(); ++index)
    {
        BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[index]) == index + 1, "equipment appearance save should preserve slot order");
    }
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[15]) == 0x100, "equipment appearance save should bind character last");
}

TEST_CASE("Saving equipment change rolls back appearance failure", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);  // begin
    fake.db.enqueueUpdate(1);  // equipment
    fake.db.enqueueFailure(0); // appearance

    bahamut::map::CharacterEquipmentChange change;
    change.characterId  = 0x100;
    change.classId      = 22;
    change.equipSlot    = 13;
    change.serverItemId = 5001;

    const bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveEquipmentChangeInTransaction(change);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed equipment appearance save should fail the change");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed equipment appearance save should report query failed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 4, "failed equipment appearance save should roll back the equipment write");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "equipment change should begin a transaction");
    BAHAMUT_REQUIRE(fake.db.calls[1].query == bahamut::map::kEquipCharacterInventoryItemSql, "equipment change should write the equipment row first");
    BAHAMUT_REQUIRE(fake.db.calls[2].query == bahamut::map::kSaveCharacterEquipmentAppearanceSql, "equipment change should write the projected appearance second");
    BAHAMUT_REQUIRE(fake.db.calls[3].query == "ROLLBACK", "equipment change should roll back after an appearance failure");
}

TEST_CASE("Saving player play time executes the update", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::SavePlayerPlayTime(0x100, 1234);

    BAHAMUT_REQUIRE(result.Succeeded(), "save player playtime should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 1, "save player playtime should preserve affected row count");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "save player playtime should execute one update");

    const auto& query = fake.db.calls.front();

    BAHAMUT_REQUIRE(query.query == bahamut::map::kSavePlayerPlayTimeSql, "save player playtime should use chara update");
    BAHAMUT_REQUIRE(query.params.size() == 2, "save player playtime should bind playtime and character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 1234, "save player playtime should bind cumulative playTime first");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[1]) == 0x100, "save player playtime should bind character id second");
}

TEST_CASE("Saving player play time failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::SavePlayerPlayTime(0x100, 1234);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed save player playtime should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed save player playtime should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed save player playtime should preserve db status");
}

TEST_CASE("Granting chocobo executes the upsert", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(2);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::GrantChocobo(0x100, 7, "Boko");

    BAHAMUT_REQUIRE(result.Succeeded(), "issue player chocobo should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 2, "issue player chocobo should preserve affected row count");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "issue player chocobo should execute one upsert");

    const auto& query = fake.db.calls.front();

    BAHAMUT_REQUIRE(query.query == bahamut::map::kGrantChocoboSql, "issue player chocobo should use chocobo upsert");
    BAHAMUT_REQUIRE(query.params.size() == 7, "issue player chocobo should bind all upsert parameters");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 0x100, "issue player chocobo should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[1]) == 1, "issue player chocobo should bind owned chocobo flag");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(query.params[2]) == 7, "issue player chocobo should bind appearance");
    BAHAMUT_REQUIRE(ParamAs<std::string>(query.params[3]) == "Boko", "issue player chocobo should bind name");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[4]) == 1, "issue player chocobo should bind update owned flag");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(query.params[5]) == 7, "issue player chocobo should bind update appearance");
    BAHAMUT_REQUIRE(ParamAs<std::string>(query.params[6]) == "Boko", "issue player chocobo should bind update name");
}

TEST_CASE("Granting chocobo failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::GrantChocobo(0x100, 7, "Boko");

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed issue player chocobo should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed issue player chocobo should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed issue player chocobo should preserve db status");
}

TEST_CASE("Setting chocobo appearance executes the update", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::SetChocoboAppearance(0x100, 9);

    BAHAMUT_REQUIRE(result.Succeeded(), "change player chocobo appearance should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 1, "change player chocobo appearance should preserve affected row count");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "change player chocobo appearance should execute one update");

    const auto& query = fake.db.calls.front();

    BAHAMUT_REQUIRE(query.query == bahamut::map::kSetChocoboAppearanceSql, "change player chocobo appearance should use update");
    BAHAMUT_REQUIRE(query.params.size() == 2, "change player chocobo appearance should bind appearance and character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(query.params[0]) == 9, "change player chocobo appearance should bind appearance");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[1]) == 0x100, "change player chocobo appearance should bind character id");
}

TEST_CASE("Setting chocobo appearance failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::SetChocoboAppearance(0x100, 9);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed chocobo appearance change should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed chocobo appearance change should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed chocobo appearance change should preserve db status");
}

TEST_CASE("Setting companion executes the upsert", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::SetCompanion(0x100, 3, 1, 7, "Momo");

    BAHAMUT_REQUIRE(result.Succeeded(), "set companion should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 1, "set companion should preserve affected row count");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "set companion should execute one upsert");

    const auto& query = fake.db.calls.front();

    BAHAMUT_REQUIRE(query.query == bahamut::map::kSaveCharacterCompanionSql, "set companion should use companion upsert");
    BAHAMUT_REQUIRE(query.params.size() == 9, "set companion should bind all upsert parameters");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 0x100, "set companion should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(query.params[1]) == 3, "set companion should bind insert skin");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(query.params[2]) == 1, "set companion should bind insert personality");
    BAHAMUT_REQUIRE(ParamAs<std::int16_t>(query.params[3]) == 7, "set companion should bind insert coordinate");
    BAHAMUT_REQUIRE(ParamAs<std::string>(query.params[4]) == "Momo", "set companion should bind insert nickname");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(query.params[5]) == 3, "set companion should bind update skin");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(query.params[6]) == 1, "set companion should bind update personality");
    BAHAMUT_REQUIRE(ParamAs<std::int16_t>(query.params[7]) == 7, "set companion should bind update coordinate");
    BAHAMUT_REQUIRE(ParamAs<std::string>(query.params[8]) == "Momo", "set companion should bind update nickname");
}

TEST_CASE("Setting companion failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::SetCompanion(0x100, 3, 1, 7, "Momo");

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed set companion should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed set companion should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed set companion should preserve db status");
}

TEST_CASE("Saving scenario quest executes the upsert", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(2);

    bahamut::map::CharacterScenarioQuest quest;
    quest.slot         = 3;
    quest.questId      = 110001;
    quest.currentPhase = 12;
    quest.questData    = "{\"step\":1}";
    quest.questFlags   = 77;
    quest.counters     = { 6, 0, 11, 4 };
    quest.npcLsFrom    = 2;
    quest.npcLsMsgStep = 3;

    bahamut::map::CharacterSaveResult result =
        bahamut::map::SaveScenarioQuest(0x100, quest);

    BAHAMUT_REQUIRE(result.Succeeded(), "save scenario quest should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 2, "save scenario quest should preserve affected row count");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "save scenario quest should execute one upsert");

    const auto& query = fake.db.calls.front();

    BAHAMUT_REQUIRE(query.query == bahamut::map::kSaveCharacterScenarioQuestSql, "save scenario quest should use upsert");
    BAHAMUT_REQUIRE(query.params.size() == 22, "save scenario quest should bind all upsert parameters");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 0x100, "save scenario quest should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(query.params[1]) == 3, "save scenario quest should bind scenario slot");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[2]) == 110001, "save scenario quest should bind quest id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[3]) == 12, "save scenario quest should bind current phase");
    BAHAMUT_REQUIRE(ParamAs<std::string>(query.params[4]) == "{\"step\":1}", "save scenario quest should bind quest data");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[5]) == 77, "save scenario quest should bind quest flags");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(query.params[6]) == 6, "save scenario quest should bind counter 0");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(query.params[7]) == 0, "save scenario quest should bind counter 1");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(query.params[8]) == 11, "save scenario quest should bind counter 2");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(query.params[9]) == 4, "save scenario quest should bind counter 3");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(query.params[10]) == 2, "save scenario quest should bind npc linkshell from");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(query.params[11]) == 3, "save scenario quest should bind npc linkshell message step");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[12]) == 110001, "save scenario quest should bind update quest id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[13]) == 12, "save scenario quest should bind update current phase");
    BAHAMUT_REQUIRE(ParamAs<std::string>(query.params[14]) == "{\"step\":1}", "save scenario quest should bind update quest data");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[15]) == 77, "save scenario quest should bind update quest flags");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(query.params[16]) == 6, "save scenario quest should bind update counter 0");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(query.params[17]) == 0, "save scenario quest should bind update counter 1");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(query.params[18]) == 11, "save scenario quest should bind update counter 2");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(query.params[19]) == 4, "save scenario quest should bind update counter 3");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(query.params[20]) == 2, "save scenario quest should bind update npc linkshell from");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(query.params[21]) == 3, "save scenario quest should bind update npc linkshell message step");
}

TEST_CASE("Saving class experience executes the upsert", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    bahamut::map::CharacterClassExperience experience;
    experience.pug = 100;
    experience.thm = 750;
    experience.lnc = 50;

    bahamut::map::CharacterSaveResult result =
        bahamut::map::SaveClassExperience(0x100, experience);

    BAHAMUT_REQUIRE(result.Succeeded(), "save class experience should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "save class experience should execute one upsert");

    const auto& query = fake.db.calls.front();

    BAHAMUT_REQUIRE(query.query == bahamut::map::kSaveCharacterClassExperienceSql, "save class experience should use upsert sql");
    BAHAMUT_REQUIRE(query.params.size() == 37, "save class experience should bind 37 parameters");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 0x100, "save class experience should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[1]) == 100, "save class experience should bind insert pug");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[6]) == 750, "save class experience should bind insert thm at index 6");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[5]) == 50, "save class experience should bind insert lnc at index 5");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[19]) == 100, "save class experience should bind update pug");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[24]) == 750, "save class experience should bind update thm");
}

TEST_CASE("A missing character attribute allocation row keeps defaults", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, MakeCharacterLoadSteps());

    const bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);
    BAHAMUT_REQUIRE(result.Succeeded(), "missing attribute allocation row should still load");
    BAHAMUT_REQUIRE(result.character->attributeAllocation.AllZero(), "missing attribute allocation row should keep zero defaults");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 27, "missing attribute allocation row should execute the complete load sequence");

    const auto& query = fake.db.calls[4];
    BAHAMUT_REQUIRE(query.query == bahamut::map::kGetCharacterAttributeAllocationSql, "attribute allocation load should use its select");
    BAHAMUT_REQUIRE(query.params.size() == 2, "attribute allocation load should bind character and active class");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 100, "attribute allocation load should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(query.params[1]) == 22, "attribute allocation load should bind active class id");
    BAHAMUT_REQUIRE(fake.db.calls[2].query == bahamut::map::kGetCharacterClassLevelsSql, "attribute allocation load should follow class levels");
    BAHAMUT_REQUIRE(fake.db.calls[3].query == bahamut::map::kGetCharacterClassExperienceSql, "attribute allocation load should follow class experience");
}

TEST_CASE("A positive character attribute allocation row maps its fields", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(
        fake.db,
        MakeCharacterLoadSteps(),
        std::nullopt,
        Sel(kAttributeAllocationColumns, { MakeAttributeAllocationRow(10, 20, 30, 40, 50, 60) }));

    const bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);
    BAHAMUT_REQUIRE(result.Succeeded(), "positive attribute allocation row should load");
    BAHAMUT_REQUIRE(result.character->attributeAllocation.strength == 10, "attribute allocation load should map strength");
    BAHAMUT_REQUIRE(result.character->attributeAllocation.vitality == 20, "attribute allocation load should map vitality");
    BAHAMUT_REQUIRE(result.character->attributeAllocation.dexterity == 30, "attribute allocation load should map dexterity");
    BAHAMUT_REQUIRE(result.character->attributeAllocation.intelligence == 40, "attribute allocation load should map intelligence");
    BAHAMUT_REQUIRE(result.character->attributeAllocation.mind == 50, "attribute allocation load should map mind");
    BAHAMUT_REQUIRE(result.character->attributeAllocation.piety == 60, "attribute allocation load should map piety");

    BAHAMUT_REQUIRE(result.character->parameters.hp == 321, "attribute allocation load should preserve hp");
    BAHAMUT_REQUIRE(result.character->parameters.mp == 123, "attribute allocation load should preserve mp");
    BAHAMUT_REQUIRE(result.character->parameters.mainSkillLevel == 44, "attribute allocation load should preserve main skill level");
}

TEST_CASE("A malformed character attribute allocation row is rejected", "[map][character-persistence]")
{
    Row row = MakeAttributeAllocationRow(10, 20, 30, 40, 50, 60);
    row[2]  = std::string("not-an-unsigned-integer");

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(
        fake.db,
        MakeCharacterLoadSteps(),
        std::nullopt,
        Sel(kAttributeAllocationColumns, { row }));

    const bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);
    BAHAMUT_REQUIRE(!result.Succeeded(), "malformed attribute allocation row should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::InvalidRow, "malformed attribute allocation row should report invalid row");
}

TEST_CASE("Saving character attribute allocation executes the upsert", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(2);

    bahamut::map::CharacterAttributeAllocation allocation;
    allocation.strength     = 10;
    allocation.vitality     = 20;
    allocation.dexterity    = 30;
    allocation.intelligence = 40;
    allocation.mind         = 50;
    allocation.piety        = 60;

    const bahamut::map::CharacterSaveResult result =
        bahamut::map::SaveCharacterAttributeAllocation(0x100, bahamut::ClassId::Thm, allocation);
    BAHAMUT_REQUIRE(result.Succeeded(), "positive attribute allocation save should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 2, "positive attribute allocation save should preserve affected rows");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "positive attribute allocation save should use one statement");

    const auto& query = fake.db.calls.front();
    BAHAMUT_REQUIRE(query.query == bahamut::map::kSaveCharacterAttributeAllocationSql, "positive attribute allocation save should use its upsert");
    BAHAMUT_REQUIRE(query.params.size() == 14, "positive attribute allocation save should bind insert and update values");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 0x100, "positive attribute allocation save should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(query.params[1]) == 22, "positive attribute allocation save should bind class id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[2]) == 10, "positive attribute allocation save should bind insert strength");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[3]) == 20, "positive attribute allocation save should bind insert vitality");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[4]) == 30, "positive attribute allocation save should bind insert dexterity");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[5]) == 40, "positive attribute allocation save should bind insert intelligence");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[6]) == 50, "positive attribute allocation save should bind insert mind");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[7]) == 60, "positive attribute allocation save should bind insert piety");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[8]) == 10, "positive attribute allocation save should bind update strength");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[13]) == 60, "positive attribute allocation save should bind update piety");
}

TEST_CASE("Saving character attribute allocation zero executes the delete", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    const bahamut::map::CharacterSaveResult result =
        bahamut::map::SaveCharacterAttributeAllocation(0x100, bahamut::ClassId::Thm, {});
    BAHAMUT_REQUIRE(result.Succeeded(), "zero attribute allocation save should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 1, "zero attribute allocation delete should preserve affected rows");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "zero attribute allocation save should use one statement");

    const auto& query = fake.db.calls.front();
    BAHAMUT_REQUIRE(query.query == bahamut::map::kDeleteCharacterAttributeAllocationSql, "zero attribute allocation save should use its delete");
    BAHAMUT_REQUIRE(query.params.size() == 2, "zero attribute allocation delete should bind character and class");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 0x100, "zero attribute allocation delete should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(query.params[1]) == 22, "zero attribute allocation delete should bind class id");
}

TEST_CASE("Class experience sets experience for a class ID", "[map][character-persistence]")
{
    bahamut::map::CharacterClassExperience experience;
    const bool                             setPug     = experience.SetExperienceForClassId(bahamut::ClassId::Pug, 1234);
    const bool                             setThm     = experience.SetExperienceForClassId(bahamut::ClassId::Thm, 5678);
    const bool                             setUnknown = experience.SetExperienceForClassId(bahamut::ClassIdFromValue(99), 99);

    BAHAMUT_REQUIRE((setPug && experience.pug == 1234), "SetExperienceForClassId should write pug for class id 2");
    BAHAMUT_REQUIRE((setThm && experience.thm == 5678), "SetExperienceForClassId should write thm for class id 22");
    BAHAMUT_REQUIRE(!setUnknown, "SetExperienceForClassId should reject unknown class ids");
    BAHAMUT_REQUIRE(experience.lnc == 0, "SetExperienceForClassId should not touch unrelated columns");
}

TEST_CASE("Saving scenario quest failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::CharacterScenarioQuest quest;
    quest.slot    = 3;
    quest.questId = 110001;

    bahamut::map::CharacterSaveResult result =
        bahamut::map::SaveScenarioQuest(0x100, quest);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed save scenario quest should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed save scenario quest should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed save scenario quest should preserve db status");
}

bahamut::map::CharacterRegionalGuildleve MakeSavedRegionalGuildleve()
{
    bahamut::map::CharacterRegionalGuildleve value{ 3, 12487, false, false };
    value.attemptCount = 3;
    value.aimTargets   = { 2, 0, 0, 0 };
    value.rewardGil    = 777;
    value.rewardExp    = 888;
    return value;
}

void EnqueueRegionalLock(FakeDatabase& database, const bahamut::map::CharacterRegionalGuildleve& guildleve)
{
    auto columns = kRegionalGuildleveColumns;
    columns.insert(columns.begin(), "id");
    auto row = RegionalGuildleveRow(guildleve);
    row.insert(row.begin(), static_cast<std::uint64_t>(17));
    database.enqueueSelect(columns, { row });
}

TEST_CASE("Saving regional guildleve locks and updates exact row", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    const auto         accepted = MakeSavedRegionalGuildleve();
    auto               active   = accepted;
    active.SetAttemptState(bahamut::map::CharacterRegionalGuildleve::AttemptState::Active);
    active.startTime  = 500;
    active.difficulty = 3;
    // A paid flag left on a row that is not completed is stale and must not survive a save.
    auto stored    = accepted;
    stored.expPaid = true;
    fake.db.enqueueUpdate(0);
    EnqueueRegionalLock(fake.db, stored);
    fake.db.enqueueUpdate(1);
    fake.db.enqueueUpdate(0);
    const auto result = bahamut::map::SaveRegionalGuildleve(0x100, active);
    BAHAMUT_REQUIRE((result.Succeeded() && fake.db.calls.size() == 4), "start should commit the locked accepted attempt");
    BAHAMUT_REQUIRE(fake.db.calls[1].query == bahamut::map::kFindCharacterRegionalGuildleveForUpdateSql, "start should lock the exact regional row");
    BAHAMUT_REQUIRE((fake.db.calls[2].params.size() == 20 && ParamAs<std::uint8_t>(fake.db.calls[2].params[2]) == 1 && ParamAs<std::uint32_t>(fake.db.calls[2].params[4]) == 500 && ParamAs<std::uint32_t>(fake.db.calls[2].params[14]) == 777 && ParamAs<std::uint32_t>(fake.db.calls[2].params[15]) == 888 && ParamAs<std::uint16_t>(fake.db.calls[2].params[19]) == 3), "start should persist canonical state, time, and locked attempt identity");
    BAHAMUT_REQUIRE(!ParamAs<bool>(fake.db.calls[2].params[16]), "start should clear a stale paid flag");
}

TEST_CASE("Saving regional guildleve maps existing flags to state", "[map][character-persistence]")
{
    using State = bahamut::map::CharacterRegionalGuildleve::AttemptState;
    auto active = MakeSavedRegionalGuildleve();
    active.SetAttemptState(State::Active);
    active.startTime  = 500;
    active.aimCurrent = active.aimTargets;
    for (const auto outcome : { State::Completed, State::Failed })
    {
        ScopedFakeDatabase fake;
        auto               terminal = active;
        terminal.SetAttemptState(outcome);
        terminal.startTime      = 0;
        terminal.completionTime = 700;
        fake.db.enqueueUpdate(0);
        EnqueueRegionalLock(fake.db, active);
        fake.db.enqueueUpdate(1);
        fake.db.enqueueSelect({ "difficulty", "outcome", "reward_gil", "reward_exp", "claimed" }, {});
        fake.db.enqueueUpdate(1);
        fake.db.enqueueUpdate(0); // terminal interaction cleanup
        fake.db.enqueueUpdate(0); // COMMIT
        const auto result = bahamut::map::SaveRegionalGuildleve(0x100, terminal);
        BAHAMUT_REQUIRE((result.Succeeded() && fake.db.calls.size() == 7), "terminal state and frozen quote history should commit together");
        BAHAMUT_REQUIRE((ParamAs<std::uint32_t>(fake.db.calls[4].params[8]) == 777 && ParamAs<std::uint32_t>(fake.db.calls[4].params[9]) == 888), "terminal history should use the acceptance quote");
        BAHAMUT_REQUIRE((fake.db.calls[5].query == bahamut::map::kDeleteGuildleveEvidenceSql && ParamAs<std::uint32_t>(fake.db.calls[5].params[0]) == 0x100 && ParamAs<std::uint16_t>(fake.db.calls[5].params[1]) == terminal.guildleveId && ParamAs<std::uint16_t>(fake.db.calls[5].params[2]) == terminal.attemptCount && fake.db.calls[6].query == "COMMIT"), "terminal evidence cleanup should commit with the exact attempt receipt");
    }
}

TEST_CASE("Saving a completed regional guildleve writes its final reward and lowered difficulty", "[map][character-persistence]")
{
    using State = bahamut::map::CharacterRegionalGuildleve::AttemptState;
    auto active = MakeSavedRegionalGuildleve();
    active.SetAttemptState(State::Active);
    active.startTime  = 500;
    active.difficulty = 3;
    active.aimCurrent = active.aimTargets;
    auto completed    = active;
    completed.SetAttemptState(State::Completed);
    completed.startTime      = 0;
    completed.completionTime = 700;
    completed.difficulty     = 1;
    completed.rewardGil      = 3257;
    completed.rewardExp      = 1488;
    completed.expPaid        = true;
    {
        ScopedFakeDatabase fake;
        fake.db.enqueueUpdate(0);
        EnqueueRegionalLock(fake.db, active);
        fake.db.enqueueUpdate(1);
        fake.db.enqueueSelect({ "difficulty", "outcome", "reward_gil", "reward_exp", "claimed" }, {});
        fake.db.enqueueUpdate(1);
        fake.db.enqueueUpdate(0); // terminal interaction cleanup
        fake.db.enqueueUpdate(0); // COMMIT
        const auto result = bahamut::map::SaveRegionalGuildleve(0x100, completed);
        BAHAMUT_REQUIRE((result.Succeeded() && fake.db.calls.size() == 7), "completion should save the final reward");
        BAHAMUT_REQUIRE((ParamAs<std::uint8_t>(fake.db.calls[2].params[3]) == 1 && ParamAs<std::uint32_t>(fake.db.calls[2].params[14]) == 3257 && ParamAs<std::uint32_t>(fake.db.calls[2].params[15]) == 1488), "the row should carry the lowered difficulty and final reward");
        BAHAMUT_REQUIRE(ParamAs<bool>(fake.db.calls[2].params[16]), "completion should write the paid flag it was given");
        BAHAMUT_REQUIRE((ParamAs<std::uint8_t>(fake.db.calls[4].params[6]) == 1 && ParamAs<std::uint32_t>(fake.db.calls[4].params[8]) == 3257 && ParamAs<std::uint32_t>(fake.db.calls[4].params[9]) == 1488), "the history receipt should record the final reward");
    }
    for (const bool raised : { true, false })
    {
        ScopedFakeDatabase fake;
        auto               refused = completed;
        if (raised)
        {
            refused.difficulty = 4;
        }
        else
        {
            refused.SetAttemptState(State::Failed);
        }
        fake.db.enqueueUpdate(0);
        EnqueueRegionalLock(fake.db, active);
        const auto result = bahamut::map::SaveRegionalGuildleve(0x100, refused);
        BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::InvalidRow, "a raised difficulty or a failed run with a changed reward should be refused");
    }
}

TEST_CASE("Saving regional guildleve rejects missing row", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);
    fake.db.enqueueSelect({ "id" }, {});
    fake.db.enqueueUpdate(0);
    const auto result = bahamut::map::SaveRegionalGuildleve(0x100, MakeSavedRegionalGuildleve());
    BAHAMUT_REQUIRE((result.error == bahamut::map::CharacterRepositoryError::NotFound && fake.db.calls.back().query == "ROLLBACK"), "missing regional row should roll back without writing");
}

TEST_CASE("Saving regional guildleve rejects ambiguous row", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);
    auto columns = kRegionalGuildleveColumns;
    columns.insert(columns.begin(), "id");
    auto first = RegionalGuildleveRow(MakeSavedRegionalGuildleve());
    first.insert(first.begin(), std::uint64_t{ 17 });
    auto second = first;
    second[0]   = std::uint64_t{ 18 };
    fake.db.enqueueSelect(columns, { first, second });
    fake.db.enqueueUpdate(0);
    const auto result = bahamut::map::SaveRegionalGuildleve(0x100, MakeSavedRegionalGuildleve());
    BAHAMUT_REQUIRE((result.error == bahamut::map::CharacterRepositoryError::InvalidRow && fake.db.calls.back().query == "ROLLBACK"), "ambiguous regional row should roll back without writing");
}

TEST_CASE("Saving regional guildleve rolls back failed update", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    const auto         accepted = MakeSavedRegionalGuildleve();
    auto               active   = accepted;
    active.SetAttemptState(bahamut::map::CharacterRegionalGuildleve::AttemptState::Active);
    active.startTime = 500;
    fake.db.enqueueUpdate(0);
    EnqueueRegionalLock(fake.db, accepted);
    fake.db.enqueueFailure(0);
    fake.db.enqueueUpdate(0);
    const auto result = bahamut::map::SaveRegionalGuildleve(0x100, active);
    BAHAMUT_REQUIRE((result.error == bahamut::map::CharacterRepositoryError::QueryFailed && fake.db.calls.back().query == "ROLLBACK"), "rejected regional update should roll back before projection");
}

TEST_CASE("Saving regional guildleve rolls back failed commit", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    const auto         accepted = MakeSavedRegionalGuildleve();
    auto               active   = accepted;
    active.SetAttemptState(bahamut::map::CharacterRegionalGuildleve::AttemptState::Active);
    active.startTime = 500;
    fake.db.enqueueUpdate(0);
    EnqueueRegionalLock(fake.db, accepted);
    fake.db.enqueueUpdate(1);
    fake.db.enqueueFailure(0);
    fake.db.enqueueUpdate(0);
    const auto result = bahamut::map::SaveRegionalGuildleve(0x100, active);
    BAHAMUT_REQUIRE((result.error == bahamut::map::CharacterRepositoryError::TransactionFailed && fake.db.calls.back().query == "ROLLBACK"), "failed regional commit should report transaction failure and attempt rollback");
}

TEST_CASE("Saving quest transition writes journal prog and marker in one transaction", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0); // START TRANSACTION
    fake.db.enqueueUpdate(1); // scenario quest
    fake.db.enqueueUpdate(1); // Prog
    fake.db.enqueueUpdate(1); // milestone marker
    fake.db.enqueueUpdate(3); // COMMIT

    bahamut::map::CharacterScenarioQuest quest;
    quest.slot         = 2;
    quest.questId      = 110005;
    quest.currentPhase = 7;
    quest.counters     = { 3, 4, 9, 6 };
    const bahamut::map::QuestTransitionSaveResult result =
        bahamut::map::SaveQuestTransition(
            0x100,
            quest,
            "Quest[110005]Prog",
            1,
            "Quest[110005]Milestone:food:rumor_1");

    BAHAMUT_REQUIRE(result.Succeeded(), "quest transition should commit all saved writes");
    BAHAMUT_REQUIRE(result.outcome == bahamut::map::QuestTransitionStoreResult::Applied, "quest transition commit should report applied");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 5, "quest transition should execute begin, three writes, and commit");
    BAHAMUT_REQUIRE(fake.db.calls[1].query == bahamut::map::kSaveCharacterScenarioQuestSql, "quest transition should write the scenario quest row");
    BAHAMUT_REQUIRE((ParamAs<std::uint32_t>(fake.db.calls[1].params[3]) == 7 && ParamAs<std::uint16_t>(fake.db.calls[1].params[8]) == 9), "quest transition should persist the already-folded journal candidate");
    BAHAMUT_REQUIRE((fake.db.calls[2].query == bahamut::map::kSaveQuestTransitionVarSql && ParamAs<std::string>(fake.db.calls[2].params[1]) == "Quest[110005]Prog"), "quest transition should write the Prog chara var");
    BAHAMUT_REQUIRE((fake.db.calls[3].query == bahamut::map::kSaveQuestTransitionVarSql && ParamAs<std::string>(fake.db.calls[3].params[1]) == "Quest[110005]Milestone:food:rumor_1"), "quest transition should write the milestone chara var");
}

TEST_CASE("Saving quest transition rolls back when marker write fails", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);  // START TRANSACTION
    fake.db.enqueueUpdate(1);  // scenario quest
    fake.db.enqueueUpdate(1);  // Prog
    fake.db.enqueueFailure(0); // milestone marker
    fake.db.enqueueUpdate(0);  // ROLLBACK

    bahamut::map::CharacterScenarioQuest quest;
    quest.slot    = 2;
    quest.questId = 110005;

    const bahamut::map::QuestTransitionSaveResult result =
        bahamut::map::SaveQuestTransition(
            0x100,
            quest,
            "Quest[110005]Prog",
            1,
            "Quest[110005]Milestone:food:rumor_1");

    BAHAMUT_REQUIRE(!result.Succeeded(), "marker write failure should fail the transition");
    BAHAMUT_REQUIRE(result.outcome == bahamut::map::QuestTransitionStoreResult::PersistenceFailed, "marker write failure should report persistence failure");
    BAHAMUT_REQUIRE((fake.db.calls.size() == 5 && fake.db.calls.back().query == "ROLLBACK"), "marker write failure should roll back the transaction");
}

TEST_CASE("Saving quest transition rolls back when journal write fails", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);  // START TRANSACTION
    fake.db.enqueueFailure(0); // scenario quest
    fake.db.enqueueUpdate(0);  // ROLLBACK

    bahamut::map::CharacterScenarioQuest quest;
    quest.slot    = 2;
    quest.questId = 110005;
    const bahamut::map::QuestTransitionSaveResult result =
        bahamut::map::SaveQuestTransition(
            0x100,
            quest,
            "Quest[110005]Prog",
            1,
            "Quest[110005]Milestone:food:rumor_1");

    BAHAMUT_REQUIRE(!result.Succeeded(), "journal write failure should fail the transition");
    BAHAMUT_REQUIRE(result.outcome == bahamut::map::QuestTransitionStoreResult::PersistenceFailed, "journal write failure should report persistence failure");
    BAHAMUT_REQUIRE((fake.db.calls.size() == 3 && fake.db.calls.back().query == "ROLLBACK"), "journal write failure should roll back before Prog or marker writes");
}

TEST_CASE("Saving quest transition rolls back when prog write fails", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);  // START TRANSACTION
    fake.db.enqueueUpdate(1);  // scenario quest
    fake.db.enqueueFailure(0); // Prog
    fake.db.enqueueUpdate(0);  // ROLLBACK

    bahamut::map::CharacterScenarioQuest quest;
    quest.slot    = 2;
    quest.questId = 110005;
    const bahamut::map::QuestTransitionSaveResult result =
        bahamut::map::SaveQuestTransition(
            0x100,
            quest,
            "Quest[110005]Prog",
            1,
            "Quest[110005]Milestone:food:rumor_1");

    BAHAMUT_REQUIRE(!result.Succeeded(), "Prog write failure should fail the transition");
    BAHAMUT_REQUIRE(result.outcome == bahamut::map::QuestTransitionStoreResult::PersistenceFailed, "Prog write failure should report persistence failure");
    BAHAMUT_REQUIRE((fake.db.calls.size() == 4 && fake.db.calls.back().query == "ROLLBACK"), "Prog write failure should roll back before the marker write");
}

// Broad status saves preserve the eight rows owned by attribute transactions.
constexpr std::string_view kExpectedNormalStatusDeleteSql =
    "DELETE FROM chara_status_effects WHERE character_id = ? AND status_id NOT IN "
    "(300005,300007,300008,300009,300010,300011,300014,300015)";

TEST_CASE("Saving player status effects empty input clears rows", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0); // begin
    fake.db.enqueueUpdate(0); // delete
    fake.db.enqueueUpdate(0); // commit

    bahamut::map::CharacterSaveResult result =
        bahamut::map::SavePlayerStatusEffects(0x100, {});

    BAHAMUT_REQUIRE(result.Succeeded(), "empty status save should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 0, "empty status save should not report replaced rows");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 3, "empty status save should still delete existing rows");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "empty status save should begin a transaction");
    BAHAMUT_REQUIRE(fake.db.calls[1].query == kExpectedNormalStatusDeleteSql, "empty status save should issue the delete query");
    BAHAMUT_REQUIRE((fake.db.calls[1].params.size() == 1 && ParamAs<std::uint32_t>(fake.db.calls[1].params[0]) == 0x100), "empty status save delete should bind character id");
    BAHAMUT_REQUIRE(fake.db.calls[2].query == "COMMIT", "empty status save should commit inside one transaction");
}

TEST_CASE("Saving player status effects executes replace in transaction", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0); // begin
    fake.db.enqueueUpdate(1); // delete
    fake.db.enqueueUpdate(1); // replace 1
    fake.db.enqueueUpdate(1); // replace 2
    fake.db.enqueueUpdate(0); // commit

    std::vector<bahamut::map::CharacterStatusEffect> statusEffects = {
        { 223129, 30000, 4294967296ULL, 2500, 2, 1099511627776ULL },
        { 223130, 12000, 9, 1000, 1, 0 }
    };

    bahamut::map::CharacterSaveResult result =
        bahamut::map::SavePlayerStatusEffects(0x100, statusEffects);

    BAHAMUT_REQUIRE(result.Succeeded(), "save status effects should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 2, "save status effects should accumulate replaced row count (the clearing delete is not counted)");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 5, "save status effects should begin, delete, replace each row, then commit");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "save status effects should begin transaction");
    BAHAMUT_REQUIRE(fake.db.calls[1].query == kExpectedNormalStatusDeleteSql, "save status effects should clear existing rows first");
    BAHAMUT_REQUIRE(fake.db.calls[4].query == "COMMIT", "save status effects should commit after status rows");

    const auto& query = fake.db.calls[2];

    BAHAMUT_REQUIRE(query.query == bahamut::map::kSavePlayerStatusEffectSql, "save status effects should use REPLACE query");
    BAHAMUT_REQUIRE(query.params.size() == 7, "save status effects should bind all status columns");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 0x100, "save status effects should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[1]) == 223129, "save status effects should bind server status id");
    BAHAMUT_REQUIRE(ParamAs<std::uint64_t>(query.params[2]) == 4294967296ULL, "save status effects should bind magnitude");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[3]) == 30000, "save status effects should bind duration");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[4]) == 2500, "save status effects should bind tick");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(query.params[5]) == 2, "save status effects should bind tier");
    BAHAMUT_REQUIRE(ParamAs<std::uint64_t>(query.params[6]) == 1099511627776ULL, "save status effects should bind extra");
}

TEST_CASE("Saving player status effects failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);  // begin
    fake.db.enqueueFailure(0); // delete fails

    std::vector<bahamut::map::CharacterStatusEffect> statusEffects = {
        { 223129, 30000, 1, 2500, 2, 0 }
    };

    bahamut::map::CharacterSaveResult result =
        bahamut::map::SavePlayerStatusEffects(0x100, statusEffects);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed status save should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed status save should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed status save should preserve db status");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 3, "failed status save should begin, fail the delete, and rollback");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "failed status save should begin transaction");
    BAHAMUT_REQUIRE(fake.db.calls[2].query == "ROLLBACK", "failed status save should rollback transaction");
}

TEST_CASE("Saving player status effects rolls back mid row failure", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);  // begin
    fake.db.enqueueUpdate(0);  // delete
    fake.db.enqueueUpdate(1);  // first row succeeds
    fake.db.enqueueFailure(0); // second row fails

    std::vector<bahamut::map::CharacterStatusEffect> statusEffects = {
        { 223129, 30000, 1, 2500, 2, 0 },
        { 223130, 12000, 2, 1000, 1, 0 }
    };

    bahamut::map::CharacterSaveResult result =
        bahamut::map::SavePlayerStatusEffects(0x100, statusEffects);

    BAHAMUT_REQUIRE(!result.Succeeded(), "mid-row status save should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "mid-row status save should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "mid-row status save should preserve query status");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 5, "mid-row status save should execute through failed row then rollback");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "mid-row status save should begin transaction");
    BAHAMUT_REQUIRE(fake.db.calls[4].query == "ROLLBACK", "mid-row status save should rollback transaction");
}

TEST_CASE("Saving player status effects reports begin transaction failure", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0); // begin fails

    std::vector<bahamut::map::CharacterStatusEffect> statusEffects = {
        { 223129, 30000, 1, 2500, 2, 0 }
    };

    bahamut::map::CharacterSaveResult result =
        bahamut::map::SavePlayerStatusEffects(0x100, statusEffects);

    BAHAMUT_REQUIRE(!result.Succeeded(), "status save begin failure should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::TransactionFailed, "status save begin failure should report transaction failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::TransactionFailed, "status save begin failure should preserve transaction status");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "status save begin failure should only attempt to begin");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "status save begin failure should record begin");
}

TEST_CASE("Saving player status effects reports commit transaction failure", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);  // begin
    fake.db.enqueueUpdate(0);  // delete
    fake.db.enqueueUpdate(1);  // replace
    fake.db.enqueueFailure(0); // commit fails
    fake.db.enqueueUpdate(0);  // rollback

    std::vector<bahamut::map::CharacterStatusEffect> statusEffects = {
        { 223129, 30000, 1, 2500, 2, 0 }
    };

    bahamut::map::CharacterSaveResult result =
        bahamut::map::SavePlayerStatusEffects(0x100, statusEffects);

    BAHAMUT_REQUIRE(!result.Succeeded(), "status save commit failure should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::TransactionFailed, "status save commit failure should report transaction failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::TransactionFailed, "status save commit failure should preserve transaction status");
    BAHAMUT_REQUIRE(result.rowsAffected == 1, "status save commit failure should preserve affected rows (the clearing delete is not counted)");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 5, "status save commit failure should begin delete replace commit then rollback");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "status save commit failure should begin transaction");
    BAHAMUT_REQUIRE(fake.db.calls[3].query == "COMMIT", "status save commit failure should attempt commit");
    BAHAMUT_REQUIRE(fake.db.calls[4].query == "ROLLBACK", "status save commit failure should attempt rollback");
}

TEST_CASE("Completing scenario quest executes insert", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::CompleteScenarioQuest(
            0x100,
            bahamut::map::kCharacterScenarioQuestPrefix | 120005U);

    BAHAMUT_REQUIRE(result.Succeeded(), "complete quest should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "complete quest should execute one insert");

    const auto& query = fake.db.calls.front();

    BAHAMUT_REQUIRE(query.query == bahamut::map::kCompleteCharacterScenarioQuestSql, "complete quest should use completed quest insert");
    BAHAMUT_REQUIRE(query.params.size() == 2, "complete quest should bind character and quest");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 0x100, "complete quest should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[1]) == 120005, "complete quest should mask packed scenario quest id");
}

TEST_CASE("Completing scenario quest failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::CompleteScenarioQuest(
            0x100,
            bahamut::map::kCharacterScenarioQuestPrefix | 120005U);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed complete scenario quest should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed complete scenario quest should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed complete scenario quest should preserve db status");
}

TEST_CASE("Removing scenario quest executes the delete", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::RemoveScenarioQuest(
            0x100,
            bahamut::map::kCharacterScenarioQuestPrefix | 120005U);

    BAHAMUT_REQUIRE(result.Succeeded(), "remove quest should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "remove quest should execute one delete");

    const auto& query = fake.db.calls.front();

    BAHAMUT_REQUIRE(query.query == bahamut::map::kRemoveCharacterScenarioQuestSql, "remove quest should use scenario quest delete");
    BAHAMUT_REQUIRE(query.params.size() == 2, "remove quest should bind character and quest");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 0x100, "remove quest should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[1]) == 120005, "remove quest should mask packed scenario quest id");
}

TEST_CASE("Removing scenario quest failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::RemoveScenarioQuest(
            0x100,
            bahamut::map::kCharacterScenarioQuestPrefix | 120005U);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed remove scenario quest should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed remove scenario quest should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed remove scenario quest should preserve db status");
}

TEST_CASE("Removing completed quest executes the delete", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::RemoveCompletedQuest(
            0x100,
            bahamut::map::kCharacterScenarioQuestPrefix | 90005U);

    BAHAMUT_REQUIRE(result.Succeeded(), "remove completed quest should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "remove completed quest should execute one delete");

    const auto& query = fake.db.calls.front();

    BAHAMUT_REQUIRE(query.query == bahamut::map::kRemoveCharacterCompletedQuestSql, "remove completed quest should use completed quest delete");
    BAHAMUT_REQUIRE(query.params.size() == 2, "remove completed quest should bind character and quest");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 0x100, "remove completed quest should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[1]) == 90005, "remove completed quest should mask a packed quest id to plain");
}

TEST_CASE("Removing completed quest failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::RemoveCompletedQuest(0x100, 90005U);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed remove completed quest should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed remove completed quest should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed remove completed quest should preserve db status");
}

TEST_CASE("Completing scenario quest and remove active commits mutation", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0); // begin
    fake.db.enqueueUpdate(1); // complete
    fake.db.enqueueUpdate(1); // remove
    fake.db.enqueueUpdate(0); // commit

    bahamut::map::CharacterSaveResult result =
        bahamut::map::CompleteScenarioQuestAndRemoveActive(
            0x100,
            bahamut::map::kCharacterScenarioQuestPrefix | 120005U);

    BAHAMUT_REQUIRE(result.Succeeded(), "complete and remove active quest should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 2, "complete and remove active quest should accumulate affected rows");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 4, "complete and remove active quest should begin complete remove then commit");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "complete and remove active quest should begin transaction");
    BAHAMUT_REQUIRE(fake.db.calls[3].query == "COMMIT", "complete and remove active quest should commit transaction");

    const auto& completeQuery = fake.db.calls[1];
    const auto& removeQuery   = fake.db.calls[2];

    BAHAMUT_REQUIRE(completeQuery.query == bahamut::map::kCompleteCharacterScenarioQuestSql, "complete and remove active quest should complete first");
    BAHAMUT_REQUIRE(completeQuery.params.size() == 2, "complete and remove active quest should bind complete fields");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(completeQuery.params[0]) == 0x100, "complete and remove active quest should bind complete character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(completeQuery.params[1]) == 120005, "complete and remove active quest should mask complete quest id");
    BAHAMUT_REQUIRE(removeQuery.query == bahamut::map::kRemoveCharacterScenarioQuestSql, "complete and remove active quest should delete active row second");
    BAHAMUT_REQUIRE(removeQuery.params.size() == 2, "complete and remove active quest should bind remove fields");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(removeQuery.params[0]) == 0x100, "complete and remove active quest should bind remove character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(removeQuery.params[1]) == 120005, "complete and remove active quest should mask remove quest id");
}

TEST_CASE("Completing scenario quest and remove active reports begin transaction failure", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0); // begin fails

    bahamut::map::CharacterSaveResult result =
        bahamut::map::CompleteScenarioQuestAndRemoveActive(
            0x100,
            bahamut::map::kCharacterScenarioQuestPrefix | 120005U);

    BAHAMUT_REQUIRE(!result.Succeeded(), "quest completion begin failure should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::TransactionFailed, "quest completion begin failure should report transaction failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::TransactionFailed, "quest completion begin failure should preserve transaction status");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "quest completion begin failure should only attempt to begin");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "quest completion begin failure should record begin");
}

TEST_CASE("Completing scenario quest and remove active rolls back when complete fails", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);  // begin
    fake.db.enqueueFailure(0); // complete fails

    bahamut::map::CharacterSaveResult result =
        bahamut::map::CompleteScenarioQuestAndRemoveActive(
            0x100,
            bahamut::map::kCharacterScenarioQuestPrefix | 120005U);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed quest complete should fail operation");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed quest complete should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed quest complete should preserve query status");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 3, "failed quest complete should not execute delete");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "failed quest complete should begin transaction");
    BAHAMUT_REQUIRE(fake.db.calls[2].query == "ROLLBACK", "failed quest complete should rollback transaction");
}

TEST_CASE("Completing scenario quest and remove active rolls back when remove fails", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);  // begin
    fake.db.enqueueUpdate(1);  // complete
    fake.db.enqueueFailure(0); // remove fails

    bahamut::map::CharacterSaveResult result =
        bahamut::map::CompleteScenarioQuestAndRemoveActive(
            0x100,
            bahamut::map::kCharacterScenarioQuestPrefix | 120005U);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed quest delete should fail operation");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed quest delete should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed quest delete should preserve query status");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 4, "failed quest delete should execute insert and delete then rollback");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "failed quest delete should begin transaction");
    BAHAMUT_REQUIRE(fake.db.calls[3].query == "ROLLBACK", "failed quest delete should rollback transaction");
}

TEST_CASE("Completing scenario quest and remove active reports commit transaction failure", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);  // begin
    fake.db.enqueueUpdate(1);  // complete
    fake.db.enqueueUpdate(1);  // remove
    fake.db.enqueueFailure(0); // commit fails
    fake.db.enqueueUpdate(0);  // rollback

    bahamut::map::CharacterSaveResult result =
        bahamut::map::CompleteScenarioQuestAndRemoveActive(
            0x100,
            bahamut::map::kCharacterScenarioQuestPrefix | 120005U);

    BAHAMUT_REQUIRE(!result.Succeeded(), "quest completion commit failure should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::TransactionFailed, "quest completion commit failure should report transaction failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::TransactionFailed, "quest completion commit failure should preserve transaction status");
    BAHAMUT_REQUIRE(result.rowsAffected == 2, "quest completion commit failure should preserve affected rows");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 5, "quest completion commit failure should begin complete remove commit then rollback");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "quest completion commit failure should begin transaction");
    BAHAMUT_REQUIRE(fake.db.calls[3].query == "COMMIT", "quest completion commit failure should attempt commit");
    BAHAMUT_REQUIRE(fake.db.calls[4].query == "ROLLBACK", "quest completion commit failure should attempt rollback");
}

TEST_CASE("Saving inventory add executes the inserts", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0); // begin
    fake.db.enqueueUpdate(1); // server item insert
    fake.db.enqueueUpdate(1); // inventory link insert
    fake.db.enqueueUpdate(0); // commit

    bahamut::map::ItemChange operation;
    operation.kind              = bahamut::map::ItemChangeKind::AddItem;
    operation.packageId         = bahamut::map::kCharacterItemPackageNormal;
    operation.slot              = 2;
    operation.item.serverItemId = 5003;
    operation.item.itemId       = 6003;
    operation.item.quantity     = 3;
    operation.item.quality      = 1;

    bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChange(0x100, operation);

    BAHAMUT_REQUIRE(result.Succeeded(), "save inventory add should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 2, "save inventory add should sum affected rows");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 4, "save inventory add should begin insert insert then commit");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "save inventory add should begin a transaction");
    BAHAMUT_REQUIRE(fake.db.calls[3].query == "COMMIT", "save inventory add should commit after both inserts");

    const auto& itemQuery      = fake.db.calls[1];
    const auto& inventoryQuery = fake.db.calls[2];

    BAHAMUT_REQUIRE(itemQuery.query == bahamut::map::kInsertServerItemSql, "save inventory add should insert server item");
    BAHAMUT_REQUIRE(itemQuery.params.size() == 4, "save inventory add should bind server item fields");
    BAHAMUT_REQUIRE(ParamAs<std::uint64_t>(itemQuery.params[0]) == 5003, "save inventory add should bind deterministic server item id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(itemQuery.params[1]) == 6003, "save inventory add should bind item id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(itemQuery.params[2]) == 3, "save inventory add should bind quantity");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(itemQuery.params[3]) == 1, "save inventory add should bind quality");
    BAHAMUT_REQUIRE(inventoryQuery.query == bahamut::map::kInsertCharacterInventoryItemSql, "save inventory add should insert character inventory row");
    BAHAMUT_REQUIRE(inventoryQuery.params.size() == 4, "save inventory add should bind character inventory fields");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(inventoryQuery.params[0]) == 0x100, "save inventory add should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(inventoryQuery.params[1]) == bahamut::map::kCharacterItemPackageNormal, "save inventory add should bind item package");
    BAHAMUT_REQUIRE(ParamAs<std::uint64_t>(inventoryQuery.params[2]) == 5003, "save inventory add should bind server item id");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(inventoryQuery.params[3]) == 2, "save inventory add should bind slot");
}

TEST_CASE("Saving inventory add persists modifiers atomically", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0); // begin
    fake.db.enqueueUpdate(1); // item
    fake.db.enqueueUpdate(1); // modifiers
    fake.db.enqueueUpdate(1); // inventory link
    fake.db.enqueueUpdate(0); // commit

    bahamut::map::ItemChange operation;
    operation.kind                       = bahamut::map::ItemChangeKind::AddItem;
    operation.packageId                  = bahamut::map::kCharacterItemPackageNormal;
    operation.slot                       = 2;
    operation.item.serverItemId          = 5003;
    operation.item.itemId                = 4030010;
    operation.item.quantity              = 1;
    operation.item.quality               = 1;
    operation.item.modifiers             = bahamut::map::CharacterItemModifiers{};
    operation.item.modifiers->durability = 87840;

    const bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChange(0x100, operation);
    BAHAMUT_REQUIRE(result.Succeeded(), "modifier-backed inventory add should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 3, "modifier-backed inventory add should count all three rows");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 5, "modifier-backed inventory add should use one transaction");

    const auto& modifierQuery = fake.db.calls[2];
    BAHAMUT_REQUIRE((fake.db.calls[0].query == "START TRANSACTION" && fake.db.calls[1].query == bahamut::map::kInsertServerItemSql && modifierQuery.query == bahamut::map::kInsertItemModifiersSql && fake.db.calls[3].query == bahamut::map::kInsertCharacterInventoryItemSql && fake.db.calls[4].query == "COMMIT"), "modifier-backed inventory add should order atomic writes");
    BAHAMUT_REQUIRE(modifierQuery.params.size() == 15, "modifier insert should bind every persisted field");
    BAHAMUT_REQUIRE((ParamAs<std::uint64_t>(modifierQuery.params[0]) == 5003 && ParamAs<std::uint32_t>(modifierQuery.params[1]) == 87840), "modifier insert should bind item identity and full durability");
}

TEST_CASE("Saving inventory add rolls back when modifier insert fails", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);  // begin
    fake.db.enqueueUpdate(1);  // item
    fake.db.enqueueFailure(0); // modifiers
    fake.db.enqueueUpdate(0);  // rollback

    bahamut::map::ItemChange operation;
    operation.kind                       = bahamut::map::ItemChangeKind::AddItem;
    operation.packageId                  = bahamut::map::kCharacterItemPackageNormal;
    operation.slot                       = 2;
    operation.item.serverItemId          = 5003;
    operation.item.itemId                = 4030010;
    operation.item.quantity              = 1;
    operation.item.quality               = 1;
    operation.item.modifiers             = bahamut::map::CharacterItemModifiers{};
    operation.item.modifiers->durability = 87840;

    const bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChange(0x100, operation);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed modifier insert should fail the inventory add");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed modifier insert should report query failure");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 4, "failed modifier insert should stop before inventory linking and rollback");
    BAHAMUT_REQUIRE((fake.db.calls[1].query == bahamut::map::kInsertServerItemSql && fake.db.calls[2].query == bahamut::map::kInsertItemModifiersSql && fake.db.calls[3].query == "ROLLBACK"), "failed modifier insert should rollback the item row");
}

TEST_CASE("Saving inventory remove executes the delete", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0); // begin
    fake.db.enqueueUpdate(1); // delete
    fake.db.enqueueUpdate(0); // commit

    bahamut::map::ItemChange operation;
    operation.kind              = bahamut::map::ItemChangeKind::RemoveItem;
    operation.item.serverItemId = 5001;
    operation.expectedQuantity  = 3;

    bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChange(0x100, operation);

    BAHAMUT_REQUIRE(result.Succeeded(), "save inventory remove should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 3, "save inventory remove should begin delete then commit");

    const auto& query = fake.db.calls[1];

    BAHAMUT_REQUIRE(query.query == bahamut::map::kDeleteCharacterInventoryItemSql, "save inventory remove should delete character inventory row");
    BAHAMUT_REQUIRE(query.params.size() == 3, "save inventory remove should bind delete fields");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 0x100, "save inventory remove should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint64_t>(query.params[1]) == 5001, "save inventory remove should bind server item id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[2]) == 3, "save inventory remove should bind the expected quantity");
}

TEST_CASE("Saving inventory quantity executes the update", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0); // begin
    fake.db.enqueueUpdate(1); // update
    fake.db.enqueueUpdate(0); // commit

    bahamut::map::ItemChange operation;
    operation.kind              = bahamut::map::ItemChangeKind::UpdateItemQuantity;
    operation.item.serverItemId = 5001;
    operation.item.quantity     = 7;
    operation.expectedQuantity  = 10;

    bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChange(0x100, operation);

    BAHAMUT_REQUIRE(result.Succeeded(), "save inventory quantity should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 3, "save inventory quantity should begin update then commit");

    const auto& query = fake.db.calls[1];

    BAHAMUT_REQUIRE(query.query == bahamut::map::kUpdateServerItemQuantitySql, "save inventory quantity should update server item");
    BAHAMUT_REQUIRE(query.params.size() == 5, "save inventory quantity should bind update fields and ownership");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 7, "save inventory quantity should bind quantity");
    BAHAMUT_REQUIRE(ParamAs<std::uint64_t>(query.params[1]) == 5001, "save inventory quantity should bind server item id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[2]) == 10, "save inventory quantity should bind the expected quantity");
    BAHAMUT_REQUIRE((ParamAs<std::uint32_t>(query.params[3]) == 0x100 && ParamAs<std::uint16_t>(query.params[4]) == operation.packageId), "save inventory quantity should bind character and package ownership");
}

TEST_CASE("Saving inventory slot executes the update", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0); // begin
    fake.db.enqueueUpdate(1); // update
    fake.db.enqueueUpdate(0); // commit

    bahamut::map::ItemChange operation;
    operation.kind              = bahamut::map::ItemChangeKind::UpdateItemSlot;
    operation.slot              = 4;
    operation.item.serverItemId = 5002;

    bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChange(0x100, operation);

    BAHAMUT_REQUIRE(result.Succeeded(), "save inventory slot should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 3, "save inventory slot should begin update then commit");

    const auto& query = fake.db.calls[1];

    BAHAMUT_REQUIRE(query.query == bahamut::map::kUpdateCharacterInventorySlotSql, "save inventory slot should update character inventory position");
    BAHAMUT_REQUIRE(query.params.size() == 2, "save inventory slot should bind slot update fields");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(query.params[0]) == 4, "save inventory slot should bind slot");
    BAHAMUT_REQUIRE(ParamAs<std::uint64_t>(query.params[1]) == 5002, "save inventory slot should bind server item id");
}

TEST_CASE("Saving inventory equip item executes the upsert", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0); // begin
    fake.db.enqueueUpdate(1); // upsert
    fake.db.enqueueUpdate(0); // commit

    bahamut::map::ItemChange operation;
    operation.kind              = bahamut::map::ItemChangeKind::EquipItem;
    operation.packageId         = 3;
    operation.slot              = 10;
    operation.item.serverItemId = 5004;

    bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChange(0x100, operation);

    BAHAMUT_REQUIRE(result.Succeeded(), "save equip item should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 3, "save equip item should begin upsert then commit");

    const auto& query = fake.db.calls[1];

    BAHAMUT_REQUIRE(query.query == bahamut::map::kEquipCharacterInventoryItemSql, "save equip item should upsert character equipment row");
    BAHAMUT_REQUIRE(query.params.size() == 5, "save equip item should bind equipment fields");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 0x100, "save equip item should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(query.params[1]) == 3, "save equip item should bind equipment class id");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(query.params[2]) == 10, "save equip item should bind equip slot");
    BAHAMUT_REQUIRE(ParamAs<std::uint64_t>(query.params[3]) == 5004, "save equip item should bind server item id");
    BAHAMUT_REQUIRE(ParamAs<std::uint64_t>(query.params[4]) == 5004, "save equip item should bind duplicate update item id");
}

TEST_CASE("Saving item change failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);  // begin
    fake.db.enqueueFailure(0); // update fails

    bahamut::map::ItemChange operation;
    operation.kind              = bahamut::map::ItemChangeKind::UpdateItemQuantity;
    operation.item.serverItemId = 5001;
    operation.item.quantity     = 7;
    operation.expectedQuantity  = 10;

    bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChange(0x100, operation);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed save inventory operation should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed save inventory operation should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed save inventory operation should preserve db status");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 3, "failed save inventory operation should begin fail then rollback");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "failed save inventory operation should begin transaction");
    BAHAMUT_REQUIRE(fake.db.calls[2].query == "ROLLBACK", "failed save inventory operation should rollback transaction");
}

TEST_CASE("Saving inventory add rolls back when inventory insert fails", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);  // begin
    fake.db.enqueueUpdate(1);  // server item insert succeeds
    fake.db.enqueueUpdate(1);  // modifier insert succeeds
    fake.db.enqueueFailure(0); // inventory link insert fails

    bahamut::map::ItemChange operation;
    operation.kind              = bahamut::map::ItemChangeKind::AddItem;
    operation.packageId         = bahamut::map::kCharacterItemPackageNormal;
    operation.slot              = 2;
    operation.item.serverItemId = 5003;
    operation.item.itemId       = 6003;
    operation.item.quantity     = 3;
    operation.item.quality      = 1;
    operation.item.modifiers    = bahamut::map::CharacterItemModifiers{ .durability = 2400 };

    bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChange(0x100, operation);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed inventory row insert should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed inventory row insert should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed inventory row insert should preserve query status");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 5, "failed inventory row insert should run the item row group then rollback");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "failed inventory row insert should begin transaction");
    BAHAMUT_REQUIRE(fake.db.calls[2].query == bahamut::map::kInsertItemModifiersSql, "failed inventory row insert should write modifiers before linking inventory");
    BAHAMUT_REQUIRE(fake.db.calls[4].query == "ROLLBACK", "failed inventory row insert should rollback transaction");
}

TEST_CASE("Saving item change reports begin transaction failure", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0); // begin fails

    bahamut::map::ItemChange operation;
    operation.kind              = bahamut::map::ItemChangeKind::UpdateItemQuantity;
    operation.item.serverItemId = 5001;
    operation.item.quantity     = 7;
    operation.expectedQuantity  = 10;

    bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChange(0x100, operation);

    BAHAMUT_REQUIRE(!result.Succeeded(), "inventory operation begin failure should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::TransactionFailed, "inventory operation begin failure should report transaction failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::TransactionFailed, "inventory operation begin failure should preserve transaction status");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "inventory operation begin failure should only attempt to begin");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "inventory operation begin failure should record begin");
}

TEST_CASE("Saving item change reports commit transaction failure", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);  // begin
    fake.db.enqueueUpdate(1);  // update
    fake.db.enqueueFailure(0); // commit fails
    fake.db.enqueueUpdate(0);  // rollback

    bahamut::map::ItemChange operation;
    operation.kind              = bahamut::map::ItemChangeKind::UpdateItemQuantity;
    operation.item.serverItemId = 5001;
    operation.item.quantity     = 7;
    operation.expectedQuantity  = 10;

    bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChange(0x100, operation);

    BAHAMUT_REQUIRE(!result.Succeeded(), "inventory operation commit failure should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::TransactionFailed, "inventory operation commit failure should report transaction failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::TransactionFailed, "inventory operation commit failure should preserve transaction status");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 4, "inventory operation commit failure should execute update then attempt commit and rollback");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "inventory operation commit failure should begin transaction");
    BAHAMUT_REQUIRE(fake.db.calls[2].query == "COMMIT", "inventory operation commit failure should attempt commit");
    BAHAMUT_REQUIRE(fake.db.calls[3].query == "ROLLBACK", "inventory operation commit failure should attempt rollback");
}

TEST_CASE("Saving an item change rejects an unknown kind", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0); // begin
    fake.db.enqueueUpdate(0); // rollback

    bahamut::map::ItemChange operation;
    operation.kind = static_cast<bahamut::map::ItemChangeKind>(0xFF);

    bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChange(0x100, operation);

    BAHAMUT_REQUIRE(!result.Succeeded(), "unknown inventory operation should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "unknown inventory operation should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "unknown inventory operation should preserve query failed status");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 2, "unknown inventory operation should not execute queries beyond begin and rollback");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "unknown inventory operation should begin transaction");
    BAHAMUT_REQUIRE(fake.db.calls[1].query == "ROLLBACK", "unknown inventory operation should rollback transaction");
}

bahamut::map::ItemChange MakeDurabilityChange(
    std::uint32_t expectedDurability = 100,
    std::uint32_t targetDurability   = 500)
{
    bahamut::map::ItemChange operation;
    operation.kind               = bahamut::map::ItemChangeKind::UpdateItemDurability;
    operation.packageId          = bahamut::map::kCharacterItemPackageNormal;
    operation.slot               = 0;
    operation.expectedDurability = expectedDurability;
    operation.item.serverItemId  = 7001;
    operation.item.itemId        = 6020004;
    operation.item.quantity      = 1;
    operation.item.quality       = 1;
    operation.item.modifiers.emplace();
    operation.item.modifiers->durability = targetDurability;
    return operation;
}

TEST_CASE("Saving repair changes saves the condition and debit together", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0); // begin
    fake.db.enqueueUpdate(1); // conditional durability update
    fake.db.enqueueUpdate(1); // resource quantity update
    fake.db.enqueueUpdate(0); // commit

    bahamut::map::ItemChange resource;
    resource.kind               = bahamut::map::ItemChangeKind::UpdateItemQuantity;
    resource.packageId          = bahamut::map::kCharacterItemPackageCurrencyCrystals;
    resource.item.serverItemId  = 9001;
    resource.item.itemId        = 1000001;
    resource.item.quantity      = 400;
    resource.item.quality       = 1;
    resource.expectedQuantity   = 500;
    const std::array operations = { MakeDurabilityChange(), resource };

    const bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChanges(0x100, operations);
    BAHAMUT_REQUIRE(result.Succeeded(), "repair persistence should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 2, "repair persistence should count condition and debit rows");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 4, "repair persistence should use one transaction");
    BAHAMUT_REQUIRE(fake.db.calls[1].query == bahamut::map::kUpdateItemDurabilitySql, "repair persistence should update durability first");
    BAHAMUT_REQUIRE((ParamAs<std::uint32_t>(fake.db.calls[1].params.at(0)) == 500 && ParamAs<std::uint16_t>(fake.db.calls[1].params.at(1)) == 0 && ParamAs<std::uint64_t>(fake.db.calls[1].params.at(2)) == 7001 && ParamAs<std::uint32_t>(fake.db.calls[1].params.at(3)) == 100), "repair persistence should bind target, spiritbind, identity, and quoted condition");
    BAHAMUT_REQUIRE(fake.db.calls[2].query == bahamut::map::kUpdateServerItemQuantitySql, "repair persistence should debit the resource before commit");
    BAHAMUT_REQUIRE((ParamAs<std::uint32_t>(fake.db.calls[2].params.at(0)) == 400 && ParamAs<std::uint64_t>(fake.db.calls[2].params.at(1)) == 9001 && ParamAs<std::uint32_t>(fake.db.calls[2].params.at(2)) == 500 && fake.db.calls[2].params.size() == 5 && ParamAs<std::uint32_t>(fake.db.calls[2].params.at(3)) == 0x100 && ParamAs<std::uint16_t>(fake.db.calls[2].params.at(4)) == 99), "repair persistence should bind the debit and quoted resource quantity");
    BAHAMUT_REQUIRE(fake.db.calls[3].query == "COMMIT", "repair persistence should commit both writes together");
}

TEST_CASE("Saving repair change rejects stale condition", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0); // begin
    fake.db.enqueueUpdate(0); // conditional durability update misses
    fake.db.enqueueUpdate(0); // existing modifiers prevent materialization
    fake.db.enqueueUpdate(0); // rollback

    const std::array                        operations = { MakeDurabilityChange() };
    const bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChanges(0x100, operations);
    BAHAMUT_REQUIRE(!result.Succeeded(), "stale repair persistence should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "stale repair persistence should report a failed conditional write");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 4, "stale repair persistence should stop before any resource debit");
    BAHAMUT_REQUIRE(fake.db.calls[2].query == bahamut::map::kInsertMissingItemDurabilitySql, "missing update must only try absent modifiers");
    BAHAMUT_REQUIRE(fake.db.calls[3].query == "ROLLBACK", "stale repair persistence should roll back");
}

TEST_CASE("Durability persistence materializes only the catalog fallback", "[map][inventory][database][character-persistence]")
{
    using namespace bahamut::map;
    CharacterCore seed;
    seed.name                      = "Durability Fallback";
    seed.currentZoneId             = 23001U;
    seed.tribe                     = 1U;
    seed.parameters.mainSkill      = bahamut::ClassId::Arc;
    seed.parameters.mainSkillLevel = seed.classLevels.arc = 25U;
    seed.itemPackages.push_back({ kCharacterItemPackageNormal, { { 0U, 4070001U, 1U, 1U } } });
    auto fixture = bahamut::test::TestChar::Create(std::move(seed));
    REQUIRE(fixture.Error().empty());
    const auto loaded = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(loaded.Succeeded());
    const auto& item = loaded.character->itemPackages.front().items.front();
    REQUIRE(item.modifiers);
    REQUIRE(item.modifiers->durability > 2U);
    auto operation                       = MakeDurabilityChange(item.modifiers->durability, item.modifiers->durability - 1U);
    operation.item                       = item;
    operation.item.modifiers->durability = item.modifiers->durability - 1U;
    operation.item.modifiers->spiritbind = 1U;
    bool stale                           = false;
    bool storedRow                       = false;
    SECTION("missing row saves with schema defaults")
    {
    }
    SECTION("existing different durability stays stale")
    {
        REQUIRE(bahamut::db::PreparedStmt(
            "INSERT INTO item_instance_modifiers (item_instance_id,durability) VALUES (?,?)",
            item.serverItemId,
            item.modifiers->durability - 2U));
        stale     = true;
        storedRow = true;
    }
    SECTION("missing row refuses a noncatalog before")
    {
        --*operation.expectedDurability;
        stale = true;
    }
    const auto transaction = RunCharacterTransaction(
        fixture.CharacterId(),
        [&]
        {
            return WriteItemChangesInCurrentTransaction(fixture.CharacterId(), std::span(&operation, 1U));
        });
    const auto& saved = transaction.save;
    CHECK(saved.Succeeded() == !stale);
    CHECK(transaction.outcome == (stale ? InventorySaveResult::NotSaved : InventorySaveResult::Saved));
    auto rows = bahamut::db::PreparedStmt("SELECT * FROM item_instance_modifiers WHERE item_instance_id=?", item.serverItemId);
    REQUIRE(rows);
    if (stale)
    {
        REQUIRE(rows->Next() == storedRow);
        if (storedRow)
        {
            CHECK(rows->Get<std::uint32_t>("durability") == item.modifiers->durability - 2U);
            CHECK(rows->Get<std::uint16_t>("spiritbind") == 0U);
        }
    }
    else
    {
        REQUIRE(rows->Next());
        CHECK(rows->Get<std::uint32_t>("durability") == operation.item.modifiers->durability);
        CHECK(rows->Get<std::uint16_t>("spiritbind") == 1U);
        for (const auto column : { "main_quality", "sub_quality1", "sub_quality2", "sub_quality3", "param1", "param2", "param3", "materia1", "materia2", "materia3", "materia4", "materia5" })
        {
            CHECK(rows->Get<std::uint32_t>(column) == 0U);
        }
        CHECK_FALSE(rows->Next());
        CHECK(saved.rowsAffected == 1U);
        CHECK_FALSE(bahamut::test::SaveItemChanges(fixture.CharacterId(), std::span(&operation, 1U)).Succeeded());
    }
}

TEST_CASE("Saving repair changes roll back debit failure", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);  // begin
    fake.db.enqueueUpdate(1);  // conditional durability update
    fake.db.enqueueFailure(0); // resource debit fails
    fake.db.enqueueUpdate(0);  // rollback

    bahamut::map::ItemChange resource;
    resource.kind               = bahamut::map::ItemChangeKind::UpdateItemQuantity;
    resource.item.serverItemId  = 9001;
    resource.item.quantity      = 400;
    resource.expectedQuantity   = 500;
    const std::array operations = { MakeDurabilityChange(), resource };

    const bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChanges(0x100, operations);
    BAHAMUT_REQUIRE(!result.Succeeded(), "failed repair debit should fail the transaction");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 4, "failed repair debit should roll back the prior durability write");
    BAHAMUT_REQUIRE(fake.db.calls[3].query == "ROLLBACK", "failed repair debit should roll back both writes");
}

TEST_CASE("Saving repair changes reject stale resource quantity", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0); // begin
    fake.db.enqueueUpdate(1); // conditional durability update
    fake.db.enqueueUpdate(0); // conditional resource debit misses
    fake.db.enqueueUpdate(0); // rollback

    bahamut::map::ItemChange resource;
    resource.kind               = bahamut::map::ItemChangeKind::UpdateItemQuantity;
    resource.item.serverItemId  = 9001;
    resource.item.quantity      = 400;
    resource.expectedQuantity   = 500;
    const std::array operations = { MakeDurabilityChange(), resource };

    const bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChanges(0x100, operations);
    BAHAMUT_REQUIRE(!result.Succeeded(), "stale repair resource should fail the transaction");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "stale repair resource should report a failed conditional write");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 4, "stale repair resource should roll back the prior durability write");
    BAHAMUT_REQUIRE(fake.db.calls[3].query == "ROLLBACK", "stale repair resource should prevent a partial repair commit");
}

bahamut::map::ItemChange MakeAddItemChange(
    std::uint64_t serverItemId,
    std::uint32_t itemId    = 6001,
    std::uint16_t packageId = bahamut::map::kCharacterItemPackageNormal)
{
    bahamut::map::ItemChange operation;
    operation.kind              = bahamut::map::ItemChangeKind::AddItem;
    operation.packageId         = packageId;
    operation.slot              = 0;
    operation.item.serverItemId = serverItemId;
    operation.item.itemId       = itemId;
    operation.item.quantity     = 1;
    operation.item.quality      = 1;
    return operation;
}

TEST_CASE("Saving item changes commits a batch in one transaction", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0); // begin
    fake.db.enqueueUpdate(1); // operation 1: server item insert
    fake.db.enqueueUpdate(1); // operation 1: inventory link insert
    fake.db.enqueueUpdate(1); // operation 2: server item insert
    fake.db.enqueueUpdate(1); // operation 2: inventory link insert
    fake.db.enqueueUpdate(0); // commit

    const std::vector<bahamut::map::ItemChange> operations = {
        MakeAddItemChange(5001, 6001, bahamut::map::kCharacterItemPackageNormal),
        MakeAddItemChange(5002, 1000001, bahamut::map::kCharacterItemPackageCurrencyCrystals)
    };

    bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChanges(0x100, operations);

    BAHAMUT_REQUIRE(result.Succeeded(), "batch inventory save should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 4, "batch inventory save should sum affected rows across operations");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 6, "batch inventory save should begin execute every operation's statements then commit");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "batch inventory save should begin once");
    BAHAMUT_REQUIRE(fake.db.calls[5].query == "COMMIT", "batch inventory save should commit once after every operation");
}

TEST_CASE("Normal inventory resultCode distinguishes rollback from save uncertainty", "[map][character-persistence]")
{
    using namespace bahamut::map;
    const std::string_view fault = GENERATE(
        "none", "statement", "connection gone", "connection lost", "save", "throwing save");
    CAPTURE(fault);

    auto character                              = MakeCharacterWithItemPackage();
    character.itemPackages[0].items[0].quantity = 12;
    character.itemPackages[0].items[0].quality  = 1;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
    const auto&                                               seeded = dbInterface.db.character();

    ItemChange operation;
    operation.kind             = ItemChangeKind::UpdateItemQuantity;
    operation.packageId        = kCharacterItemPackageNormal;
    operation.item             = seeded.itemPackages[0].items[0];
    operation.item.quantity    = 9;
    operation.expectedQuantity = 12;

    const bool beforeCommit = (fault == "statement" || fault == "connection gone" || fault == "connection lost");
    if (beforeCommit)
    {
        const unsigned int error = (fault == "connection gone") ? 2006U : ((fault == "connection lost") ? 2013U : 1064U);
        dbInterface.db.onFailureOnce(std::string(kUpdateServerItemQuantitySql), error);
    }
    else if (fault == "save")
    {
        dbInterface.db.onFailureOnce("COMMIT", 1213U);
    }
    else if (fault == "throwing save")
    {
        dbInterface.db.onNextCommit([]
                                    {
                                        throw std::runtime_error("commit acknowledgement exception");
                                    });
    }

    bool rollbackAcknowledged = false;
    dbInterface.db.onNextRealQuery("ROLLBACK", [&]
                                   {
                                       rollbackAcknowledged = true;
                                   });
    const auto firstCall   = dbInterface.db.calls().size();
    const auto transaction = RunCharacterTransaction(
        seeded.id,
        [&]
        {
            return WriteItemChangesInCurrentTransaction(seeded.id, std::span{ &operation, std::size_t{ 1 } });
        });
    const auto& result = transaction.save;

    const auto expected = (fault == "none") ? InventorySaveResult::Saved : ((fault == "statement") ? InventorySaveResult::NotSaved : InventorySaveResult::Unknown);
    BAHAMUT_REQUIRE(transaction.outcome == expected, "save resultCode should preserve the transaction outcome");
    BAHAMUT_REQUIRE(result.Succeeded() == (fault == "none"), "only acknowledged COMMIT should report success");
    BAHAMUT_REQUIRE(rollbackAcknowledged == (fault != "none"), "every failed save should receive a successful later ROLLBACK");
    const auto&       calls         = dbInterface.db.calls();
    const std::size_t expectedCalls = (fault == "none" || beforeCommit) ? 4 : 5;
    BAHAMUT_REQUIRE(calls.size() == firstCall + expectedCalls, "save should stop at the failing phase and roll back once");
    BAHAMUT_REQUIRE(calls[firstCall].query == "START TRANSACTION", "save should start before locking");
    BAHAMUT_REQUIRE(calls[firstCall + 1].query == kLockCharacterRowSql, "resultCode-aware save should lock the character before DML");
    BAHAMUT_REQUIRE(calls[firstCall + 1].params.size() == 1, "character lock should bind one id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(calls[firstCall + 1].params[0]) == seeded.id, "character lock should bind the saved character id");
    BAHAMUT_REQUIRE(calls[firstCall + 2].query == kUpdateServerItemQuantitySql, "quantity DML should follow the character lock");
    BAHAMUT_REQUIRE(calls[firstCall + 3].query == (beforeCommit ? "ROLLBACK" : "COMMIT"), "pre-COMMIT failure should roll back without attempting COMMIT");
    if (fault != "none")
    {
        BAHAMUT_REQUIRE(calls.back().query == "ROLLBACK", "acknowledged ROLLBACK after a COMMIT attempt must not prove non-save");
        BAHAMUT_REQUIRE(result.error == (beforeCommit ? CharacterRepositoryError::QueryFailed : CharacterRepositoryError::TransactionFailed), "save should retain the failing phase's repository error");
    }
}

TEST_CASE("Saving item changes rolls back a mid-batch failure", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);  // begin
    fake.db.enqueueUpdate(1);  // operation 1: server item insert
    fake.db.enqueueUpdate(1);  // operation 1: inventory link insert
    fake.db.enqueueFailure(0); // operation 2: server item insert fails

    const std::vector<bahamut::map::ItemChange> operations = {
        MakeAddItemChange(5001),
        MakeAddItemChange(5002)
    };

    bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChanges(0x100, operations);

    BAHAMUT_REQUIRE(!result.Succeeded(), "mid-batch inventory save should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "mid-batch inventory save should report query failed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 5, "mid-batch inventory save should stop at the failing statement then rollback");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "mid-batch inventory save should begin once");
    BAHAMUT_REQUIRE(fake.db.calls[4].query == "ROLLBACK", "mid-batch inventory save should roll back the earlier operation's rows");
}

TEST_CASE("Saving inventory and experience rolls back together", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);  // begin
    fake.db.enqueueUpdate(1);  // server item insert
    fake.db.enqueueUpdate(1);  // inventory link insert
    fake.db.enqueueUpdate(1);  // class experience update
    fake.db.enqueueFailure(0); // rested experience write fails
    fake.db.enqueueUpdate(0);  // rollback

    const std::vector<bahamut::map::ItemChange> operations = {
        MakeAddItemChange(5001)
    };
    bahamut::map::CharacterExperienceProgress experience;
    experience.characterId    = 0x100;
    experience.experience.pug = 250;
    experience.restBonus      = 17;
    experience.checkpoint     = 1234;

    const bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChangesWithExperience(
            0x100, operations, experience);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed experience persistence should reject the combined award");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "combined award should preserve the experience query error");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 6, "combined award should roll back after the final experience write fails");
    BAHAMUT_REQUIRE(fake.db.calls.front().query == "START TRANSACTION", "combined award should begin one transaction");
    BAHAMUT_REQUIRE((fake.db.calls[1].query == bahamut::map::kInsertServerItemSql && fake.db.calls[2].query == bahamut::map::kInsertCharacterInventoryItemSql), "combined award should stage both inventory rows before experience");
    BAHAMUT_REQUIRE((fake.db.calls[3].query == bahamut::map::kSaveCharacterClassExperienceSql && fake.db.calls[4].query == bahamut::map::kSaveRestedExperienceSql), "combined award should include class and rested experience in that transaction");
    BAHAMUT_REQUIRE(fake.db.calls.back().query == "ROLLBACK", "experience failure should roll back the staged item and class experience");
    BAHAMUT_REQUIRE(std::none_of(fake.db.calls.begin(), fake.db.calls.end(), [](const auto& call)
                                 {
                                     return call.query == "COMMIT";
                                 }),
                    "combined award must not commit any part when experience fails");
}

TEST_CASE("Saving an item transfer rolls back both characters", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);                                                     // begin
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(0x100) } }); // lock first character
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(0x200) } }); // lock second character
    fake.db.enqueueUpdate(1);                                                     // first character: server item insert
    fake.db.enqueueUpdate(1);                                                     // first character: inventory link insert
    fake.db.enqueueFailure(0);                                                    // second character: server item insert fails

    const std::vector<bahamut::map::ItemChange> firstChanges = {
        MakeAddItemChange(5001)
    };
    const std::vector<bahamut::map::ItemChange> secondChanges = {
        MakeAddItemChange(5002)
    };
    const auto transaction = bahamut::map::RunTwoCharacterTransaction(
        0x100,
        0x200,
        [&]
        {
            return bahamut::map::WriteItemTransferInCurrentTransaction({ 0x100, firstChanges }, { 0x200, secondChanges });
        });
    const bahamut::map::CharacterSaveResult& result = transaction.save;

    BAHAMUT_REQUIRE(!result.Succeeded(), "multi-character inventory save should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "multi-character inventory save should preserve the second character failure");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 7, "multi-character inventory save should lock both characters, stop after the second character failure and roll back");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "multi-character inventory save should begin once");
    BAHAMUT_REQUIRE(fake.db.calls[6].query == "ROLLBACK", "multi-character inventory save should roll back both characters");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(fake.db.calls[4].params.at(0)) == 0x100, "first inventory link should target the first character");
}

TEST_CASE("Saving item transfer detaches before attach", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);                                                     // begin
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(0x100) } }); // lock first character
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(0x200) } }); // lock second character
    fake.db.enqueueUpdate(1);                                                     // first character: detach
    fake.db.enqueueUpdate(1);                                                     // second character: detach
    fake.db.enqueueUpdate(1);                                                     // first character: attach existing item
    fake.db.enqueueUpdate(1);                                                     // second character: attach existing item
    fake.db.enqueueUpdate(0);                                                     // commit

    bahamut::map::ItemChange firstDetach;
    firstDetach.kind              = bahamut::map::ItemChangeKind::RemoveItem;
    firstDetach.item.serverItemId = 5001;
    firstDetach.item.quantity     = 1;
    firstDetach.expectedQuantity  = 1;

    bahamut::map::ItemChange firstAttach;
    firstAttach.kind              = bahamut::map::ItemChangeKind::AttachItem;
    firstAttach.packageId         = bahamut::map::kCharacterItemPackageNormal;
    firstAttach.slot              = 0;
    firstAttach.item.serverItemId = 6001;

    bahamut::map::ItemChange secondDetach;
    secondDetach.kind              = bahamut::map::ItemChangeKind::RemoveItem;
    secondDetach.item.serverItemId = 6001;
    secondDetach.item.quantity     = 1;
    secondDetach.expectedQuantity  = 1;

    bahamut::map::ItemChange secondAttach;
    secondAttach.kind              = bahamut::map::ItemChangeKind::AttachItem;
    secondAttach.packageId         = bahamut::map::kCharacterItemPackageNormal;
    secondAttach.slot              = 1;
    secondAttach.item.serverItemId = 5001;

    const std::array<bahamut::map::ItemChange, 2> firstChanges = {
        firstDetach,
        firstAttach
    };
    const std::array<bahamut::map::ItemChange, 2> secondChanges = {
        secondDetach,
        secondAttach
    };
    const auto transaction = bahamut::map::RunTwoCharacterTransaction(
        0x100,
        0x200,
        [&]
        {
            return bahamut::map::WriteItemTransferInCurrentTransaction({ 0x100, firstChanges }, { 0x200, secondChanges });
        });
    const bahamut::map::CharacterSaveResult& result = transaction.save;

    BAHAMUT_REQUIRE(result.Succeeded(), "detach-before-attach inventory save should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 8, "detach-before-attach save should execute both phases in one transaction");
    BAHAMUT_REQUIRE((fake.db.calls[3].query == bahamut::map::kDeleteCharacterInventoryItemSql && fake.db.calls[4].query == bahamut::map::kDeleteCharacterInventoryItemSql), "detach-before-attach save should detach both source links first");
    BAHAMUT_REQUIRE((ParamAs<std::uint32_t>(fake.db.calls[3].params.at(2)) == 1 && ParamAs<std::uint32_t>(fake.db.calls[4].params.at(2)) == 1), "both detach statements should validate their source quantities");
    BAHAMUT_REQUIRE((fake.db.calls[5].query == bahamut::map::kInsertCharacterInventoryItemSql && fake.db.calls[6].query == bahamut::map::kInsertCharacterInventoryItemSql), "detach-before-attach save should attach existing links after every detach");
    BAHAMUT_REQUIRE((ParamAs<std::uint64_t>(fake.db.calls[5].params.at(2)) == 6001 && ParamAs<std::uint64_t>(fake.db.calls[6].params.at(2)) == 5001), "attach statements should preserve the moved server item identities");
}

TEST_CASE("Saving item changes reports begin transaction failure", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0); // begin fails

    const std::vector<bahamut::map::ItemChange> operations = {
        MakeAddItemChange(5001)
    };

    bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChanges(0x100, operations);

    BAHAMUT_REQUIRE(!result.Succeeded(), "batch begin failure should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::TransactionFailed, "batch begin failure should report transaction failed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "batch begin failure should only attempt to begin");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "batch begin failure should record begin");
}

TEST_CASE("Saving item changes reports commit transaction failure", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);  // begin
    fake.db.enqueueUpdate(1);  // operation: server item insert
    fake.db.enqueueUpdate(1);  // operation: inventory link insert
    fake.db.enqueueFailure(0); // commit fails
    fake.db.enqueueUpdate(0);  // rollback

    const std::vector<bahamut::map::ItemChange> operations = {
        MakeAddItemChange(5001)
    };

    bahamut::map::CharacterSaveResult result =
        bahamut::test::SaveItemChanges(0x100, operations);

    BAHAMUT_REQUIRE(!result.Succeeded(), "batch commit failure should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::TransactionFailed, "batch commit failure should report transaction failed");
    BAHAMUT_REQUIRE(result.rowsAffected == 2, "batch commit failure should preserve affected rows");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 5, "batch commit failure should begin commit and rollback");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == "START TRANSACTION", "batch commit failure should begin");
    BAHAMUT_REQUIRE(fake.db.calls[3].query == "COMMIT", "batch commit failure should attempt commit");
    BAHAMUT_REQUIRE(fake.db.calls[4].query == "ROLLBACK", "batch commit failure should roll back after a failed commit");
}

TEST_CASE("Saving an empty item change batch commits cleanly", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0); // begin
    fake.db.enqueueUpdate(0); // commit

    const std::vector<bahamut::map::ItemChange> operations;
    bahamut::map::CharacterSaveResult           result =
        bahamut::test::SaveItemChanges(0x100, operations);

    BAHAMUT_REQUIRE(result.Succeeded(), "empty batch inventory save should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 0, "empty batch inventory save should affect no rows");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 2, "empty batch inventory save should only begin and commit");
}

TEST_CASE("Saving NPC linkshell chat executes the upsert", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::SaveNpcLinkshellChat(0x100, 5, true, false);

    BAHAMUT_REQUIRE(result.Succeeded(), "save npc linkshell chat should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 1, "save npc linkshell chat should preserve affected rows");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "save npc linkshell chat should execute one upsert");

    const auto& query = fake.db.calls.front();

    BAHAMUT_REQUIRE(query.query == bahamut::map::kSaveCharacterNpcLinkshellSql, "save npc linkshell chat should use upsert");
    BAHAMUT_REQUIRE(query.params.size() == 8, "save npc linkshell chat should bind insert and update fields");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 0x100, "save npc linkshell chat should bind insert character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(query.params[1]) == 5, "save npc linkshell chat should bind insert linkshell id");
    BAHAMUT_REQUIRE(ParamAs<bool>(query.params[2]), "save npc linkshell chat should bind insert calling flag");
    BAHAMUT_REQUIRE(!ParamAs<bool>(query.params[3]), "save npc linkshell chat should bind insert extra flag");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[4]) == 0x100, "save npc linkshell chat should bind update character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(query.params[5]) == 5, "save npc linkshell chat should bind update linkshell id");
    BAHAMUT_REQUIRE(ParamAs<bool>(query.params[6]), "save npc linkshell chat should bind update calling flag");
    BAHAMUT_REQUIRE(!ParamAs<bool>(query.params[7]), "save npc linkshell chat should bind update extra flag");
}

TEST_CASE("Saving NPC linkshell chat failure maps to query failed", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::SaveNpcLinkshellChat(0x100, 5, true, false);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed save npc linkshell chat should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::CharacterRepositoryError::QueryFailed, "failed save npc linkshell chat should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed save npc linkshell chat should preserve db status");
}

TEST_CASE("Character variables skip expired rows", "[map][character-persistence]")
{
    std::vector<RowStep> steps = WithEmptyItemPackageRows({ Sel(kCoreColumns, { MakeCharacterRow() }),
                                                            Sel(kClassLevelsColumns, { MakeClassLevelsRow() }),
                                                            Sel(kClassExperienceColumns, { MakeClassExperienceRow() }),
                                                            Sel(kAppearanceColumns, { MakeAppearanceRow() }),
                                                            Sel({}, {}),
                                                            Sel(kChocoboColumns, { MakeChocoboRow() }),
                                                            Sel(kTimersColumns, { MakeTimersRow() }),
                                                            Sel(kHotbarColumns, { MakeHotbarRow() }),
                                                            Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }),
                                                            Sel({}, {}),
                                                            Sel({}, {}),
                                                            Sel({}, {}),
                                                            Sel(kLocalGuildleveColumns, { MakeLocalGuildleveRow() }),
                                                            Sel(kRegionalGuildleveColumns, { MakeRegionalGuildleveRow() }),
                                                            Sel(kNpcLinkshellColumns, { MakeNpcLinkshellRow() }) });
    steps.push_back(Sel(kEquipmentColumns, { MakeEquipmentRow() }));
    steps.push_back(Sel(kCompanionColumns, { MakeCompanionRow() }));
    steps.push_back(Sel(kCharacterVarColumns,
                        { MakeCharacterVarRow("bahamut.test.expired", 99, 1),
                          MakeCharacterVarRow("bahamut.test.permanent", 42, 0),
                          MakeCharacterVarRow("bahamut.test.future", -5, 4294967295U) }));

    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, std::move(steps));

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "character vars load should succeed");
    BAHAMUT_REQUIRE(fake.db.calls[25].query == bahamut::map::kDeleteExpiredCharacterVarsSql, "character vars load should delete expired vars before loading");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(fake.db.calls[25].params[0]) == 100, "expired-vars cleanup should bind character id first");

    const bahamut::map::CharacterCore& character = *result.character;
    BAHAMUT_REQUIRE(character.vars.size() == 2, "expired var row should be skipped");
    BAHAMUT_REQUIRE(character.vars[0].name == "bahamut.test.permanent", "permanent var should map name");
    BAHAMUT_REQUIRE(character.vars[0].value == 42, "permanent var should map value");
    BAHAMUT_REQUIRE(character.vars[0].expiry == 0, "permanent var should map zero expiry");
    BAHAMUT_REQUIRE(character.vars[1].name == "bahamut.test.future", "future var should map name");
    BAHAMUT_REQUIRE(character.vars[1].value == -5, "future var should map negative signed value");
    BAHAMUT_REQUIRE(character.vars[1].expiry == 4294967295U, "future var should map far-future expiry");
}

TEST_CASE("Setting character variable executes the upsert for nonzero value", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::SetCharacterVar(0x100, "bahamut.test.var", 42, 3600);

    BAHAMUT_REQUIRE(result.Succeeded(), "set character var should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "set character var should execute one upsert");

    const auto& query = fake.db.calls.front();

    BAHAMUT_REQUIRE(query.query == bahamut::map::kSaveCharacterVarSql, "set character var should use upsert");
    BAHAMUT_REQUIRE(query.params.size() == 6, "set character var should bind all upsert parameters");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 0x100, "set character var should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::string>(query.params[1]) == "bahamut.test.var", "set character var should bind name");
    BAHAMUT_REQUIRE(ParamAs<std::int32_t>(query.params[2]) == 42, "set character var should bind insert value");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[3]) == 3600, "set character var should bind insert expiry");
    BAHAMUT_REQUIRE(ParamAs<std::int32_t>(query.params[4]) == 42, "set character var should bind update value");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[5]) == 3600, "set character var should bind update expiry");
}

TEST_CASE("Setting character variable zero executes the delete", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::SetCharacterVar(0x100, "bahamut.test.var", 0, 0);

    BAHAMUT_REQUIRE(result.Succeeded(), "zero character var should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "zero character var should execute one delete");

    const auto& query = fake.db.calls.front();

    BAHAMUT_REQUIRE(query.query == bahamut::map::kDeleteCharacterVarSql, "zero character var should delete instead of upsert");
    BAHAMUT_REQUIRE(query.params.size() == 2, "zero character var delete should bind character and name");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 0x100, "zero character var delete should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::string>(query.params[1]) == "bahamut.test.var", "zero character var delete should bind name");
}

TEST_CASE("Deleting character variable executes the delete", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::DeleteCharacterVar(0x100, "bahamut.test.var");

    BAHAMUT_REQUIRE(result.Succeeded(), "delete character var should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "delete character var should execute one delete");

    const auto& query = fake.db.calls.front();

    BAHAMUT_REQUIRE(query.query == bahamut::map::kDeleteCharacterVarSql, "delete character var should use delete statement");
    BAHAMUT_REQUIRE(query.params.size() == 2, "delete character var should bind character and name");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 0x100, "delete character var should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::string>(query.params[1]) == "bahamut.test.var", "delete character var should bind name");
}

TEST_CASE("Incrementing character variable executes atomic upsert", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::IncrementCharacterVar(0x100, "bahamut.test.counter", -3);

    BAHAMUT_REQUIRE(result.Succeeded(), "increment character var should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "increment character var should execute one upsert");

    const auto& query = fake.db.calls.front();

    BAHAMUT_REQUIRE(query.query == bahamut::map::kIncrementCharacterVarSql, "increment character var should use atomic upsert");
    BAHAMUT_REQUIRE(query.params.size() == 4, "increment character var should bind character, name, and delta twice");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 0x100, "increment character var should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::string>(query.params[1]) == "bahamut.test.counter", "increment character var should bind name");
    BAHAMUT_REQUIRE(ParamAs<std::int32_t>(query.params[2]) == -3, "increment character var should bind signed delta");
    BAHAMUT_REQUIRE(ParamAs<std::int32_t>(query.params[3]) == -3, "increment character var should bind signed delta again for the update arm");
}

TEST_CASE("Deleting character variables by prefix binds wildcard suffix", "[map][character-persistence]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(2);

    bahamut::map::CharacterSaveResult result =
        bahamut::map::DeleteCharacterVarsByPrefix(0x100, "bahamut.test.");

    BAHAMUT_REQUIRE(result.Succeeded(), "delete character vars by prefix should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 2, "delete character vars by prefix should preserve affected row count");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "delete character vars by prefix should execute one delete");

    const auto& query = fake.db.calls.front();

    BAHAMUT_REQUIRE(query.query == bahamut::map::kDeleteCharacterVarsByPrefixSql, "delete character vars by prefix should use LIKE delete");
    BAHAMUT_REQUIRE(query.params.size() == 2, "delete character vars by prefix should bind character and pattern");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(query.params[0]) == 0x100, "delete character vars by prefix should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::string>(query.params[1]) == "bahamut.test.%", "delete character vars by prefix should append wildcard suffix");
}

} // namespace

TEST_CASE("Class transitions save incremental hotbar rows atomically", "[map][class-actions][character-persistence]")
{
    using namespace bahamut::map;
    for (const bool failRow : { false, true })
    {
        CAPTURE(failRow);
        ScopedFakeDatabase fake;
        fake.db.enqueueUpdate(0);
        fake.db.enqueueUpdate(1);
        fake.db.enqueueUpdate(1);
        if (failRow)
        {
            fake.db.enqueueFailure(0);
        }
        else
        {
            fake.db.enqueueUpdate(1);
            fake.db.enqueueUpdate(0);
        }
        const std::array<CharacterHotbarChange, 2> rows = {
            CharacterHotbarChange{ bahamut::ClassId::Arc, 0, 27259, 0 },
            CharacterHotbarChange{ bahamut::ClassId::Arc, 2, 27228, 12345 }
        };
        const auto result = SavePlayerClassJob(0x100, bahamut::ClassId::Arc, bahamut::kNoClassId, rows);
        CHECK(result.Succeeded() == !failRow);
        REQUIRE(fake.db.calls.size() == 5);
        CHECK(fake.db.calls[0].query == "START TRANSACTION");
        CHECK(fake.db.calls[1].query == kSavePlayerClassJobSql);
        CHECK(fake.db.calls[2].query == kEquipCharacterHotbarSql);
        CHECK(fake.db.calls[3].query == kEquipCharacterHotbarSql);
        CHECK(fake.db.calls[4].query == (failRow ? "ROLLBACK" : "COMMIT"));
        CHECK(ParamAs<std::uint8_t>(fake.db.calls[2].params[1]) == 7);
        CHECK(ParamAs<std::uint16_t>(fake.db.calls[3].params[2]) == 2);
        CHECK(ParamAs<std::uint32_t>(fake.db.calls[3].params[4]) == 12345);
    }
}

TEST_CASE("Equipment class changes roll back when hotbar backfill fails", "[map][class-actions][character-persistence]")
{
    using namespace bahamut::map;
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);
    fake.db.enqueueUpdate(1);
    fake.db.enqueueUpdate(1);
    fake.db.enqueueUpdate(1);
    fake.db.enqueueFailure(0);
    CharacterEquipmentChange change;
    change.characterId   = 0x100;
    change.classId       = 7;
    change.changesClass  = true;
    change.equipSlot     = 0;
    change.serverItemId  = 5001;
    change.hotbarChanges = { { bahamut::ClassId::Arc, 0, 27259, 0 } };
    const auto result    = bahamut::test::SaveEquipmentChangeInTransaction(change);
    CHECK_FALSE(result.Succeeded());
    REQUIRE(fake.db.calls.size() == 6);
    CHECK(fake.db.calls[0].query == "START TRANSACTION");
    CHECK(fake.db.calls[1].query == kSavePlayerClassJobSql);
    CHECK(fake.db.calls[2].query == kEquipCharacterInventoryItemSql);
    CHECK(fake.db.calls[3].query == kSaveCharacterEquipmentAppearanceSql);
    CHECK(fake.db.calls[4].query == kEquipCharacterHotbarSql);
    CHECK(fake.db.calls[5].query == "ROLLBACK");
}

TEST_CASE("First class use saves its initialized level with hotbar rows", "[map][class-actions][character-persistence]")
{
    using namespace bahamut::map;
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);
    fake.db.enqueueUpdate(1);
    fake.db.enqueueUpdate(1);
    fake.db.enqueueUpdate(1);
    fake.db.enqueueUpdate(0);
    CharacterClassLevels levels;
    levels.arc                                      = 1;
    const std::array<CharacterHotbarChange, 1> rows = {
        CharacterHotbarChange{ bahamut::ClassId::Arc, 0, 27259, 0 }
    };
    const auto result = SavePlayerClassJob(0x100, bahamut::ClassId::Arc, bahamut::kNoClassId, rows, &levels);
    REQUIRE(result.Succeeded());
    REQUIRE(fake.db.calls.size() == 5);
    CHECK(fake.db.calls[0].query == "START TRANSACTION");
    CHECK(fake.db.calls[1].query == kSavePlayerClassJobSql);
    CHECK(fake.db.calls[2].query == kSaveCharacterClassLevelsSql);
    CHECK(fake.db.calls[3].query == kEquipCharacterHotbarSql);
    CHECK(fake.db.calls[4].query == "COMMIT");
    CHECK(ParamAs<std::uint8_t>(fake.db.calls[1].params[0]) == static_cast<std::uint8_t>(bahamut::ClassId::Arc));
    CHECK(ParamAs<std::uint16_t>(fake.db.calls[2].params[4]) == 1);
    CHECK(ParamAs<std::uint8_t>(fake.db.calls[3].params[1]) == static_cast<std::uint8_t>(bahamut::ClassId::Arc));
}

TEST_CASE("First class use rolls back when its level row fails", "[map][class-actions][character-persistence]")
{
    using namespace bahamut::map;
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);
    fake.db.enqueueUpdate(1);
    fake.db.enqueueFailure(0);
    fake.db.enqueueUpdate(0);
    CharacterClassLevels levels;
    levels.arc                                      = 1;
    const std::array<CharacterHotbarChange, 1> rows = {
        CharacterHotbarChange{ bahamut::ClassId::Arc, 0, 27259, 0 }
    };
    const auto result = SavePlayerClassJob(0x100, bahamut::ClassId::Arc, bahamut::kNoClassId, rows, &levels);
    CHECK_FALSE(result.Succeeded());
    REQUIRE(fake.db.calls.size() == 4);
    CHECK(fake.db.calls[0].query == "START TRANSACTION");
    CHECK(fake.db.calls[1].query == kSavePlayerClassJobSql);
    CHECK(fake.db.calls[2].query == kSaveCharacterClassLevelsSql);
    CHECK(fake.db.calls[3].query == "ROLLBACK");
}

TEST_CASE("Equipment class change rolls back when initialized level save fails", "[map][class-actions][character-persistence]")
{
    using namespace bahamut::map;
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);
    fake.db.enqueueUpdate(1);
    fake.db.enqueueFailure(0);
    fake.db.enqueueUpdate(0);
    CharacterClassLevels levels;
    levels.arc = 1;
    CharacterEquipmentChange change;
    change.characterId       = 0x100;
    change.classId           = static_cast<std::uint8_t>(bahamut::ClassId::Arc);
    change.jobId             = bahamut::kNoClassId;
    change.changesClass      = true;
    change.equipSlot         = 0;
    change.serverItemId      = 5001;
    change.initializedLevels = levels;
    const auto result        = bahamut::test::SaveEquipmentChangeInTransaction(change);
    CHECK_FALSE(result.Succeeded());
    REQUIRE(fake.db.calls.size() == 4);
    CHECK(fake.db.calls[0].query == "START TRANSACTION");
    CHECK(fake.db.calls[1].query == kSavePlayerClassJobSql);
    CHECK(fake.db.calls[2].query == kSaveCharacterClassLevelsSql);
    CHECK(fake.db.calls[3].query == "ROLLBACK");
}

TEST_CASE("Pack removal unlinks only the consumed character instance atomically", "[map][inventory][ammo][character-persistence]")
{
    using namespace bahamut::map;
    for (int failure = 0; failure < 3; ++failure)
    {
        ScopedFakeDatabase fake;
        fake.db.enqueueUpdate(0);
        fake.db.enqueueUpdate(failure == 1 ? 0 : 1);
        if (failure != 1)
        {
            if (failure == 2)
            {
                fake.db.enqueueFailure(1);
            }
            else
            {
                fake.db.enqueueUpdate(2);
            }
        }
        fake.db.enqueueUpdate(0);
        ItemChange consumed;
        consumed.kind                      = ItemChangeKind::RemoveItem;
        consumed.packageId                 = kCharacterItemPackageNormal;
        consumed.item.serverItemId         = 7101;
        consumed.item.itemId               = 3920016;
        consumed.expectedQuantity          = 1;
        consumed.unlinkEquipmentReferences = true;
        const CharacterSaveResult result   = bahamut::test::SaveItemChanges(0x100,
                                                                            std::span<const ItemChange>(&consumed, 1));
        CHECK(result.Succeeded() == (failure == 0));
        REQUIRE(fake.db.calls.size() == (failure == 1 ? 3 : 4));
        CHECK(fake.db.calls.front().query == "START TRANSACTION");
        CHECK(fake.db.calls[1].query == kDeleteCharacterInventoryItemSql);
        CHECK(fake.db.calls.back().query == (failure == 0 ? "COMMIT" : "ROLLBACK"));
        if (failure != 1)
        {
            const auto& unlink = fake.db.calls[2];
            CHECK(unlink.query == kUnlinkCharacterInventoryEquipmentSql);
            REQUIRE(unlink.params.size() == 2);
            CHECK(ParamAs<std::uint32_t>(unlink.params[0]) == 0x100);
            CHECK(ParamAs<std::uint64_t>(unlink.params[1]) == 7101);
        }
    }
}

TEST_CASE("Starter inventory and appearance share one save transaction", "[map][inventory][starter][character-persistence]")
{
    using namespace bahamut::map;
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::uint64_t>(0x100) } });
    fake.db.enqueueUpdate(1);
    fake.db.enqueueUpdate(1);
    fake.db.enqueueUpdate(1);
    fake.db.enqueueFailure(1);
    fake.db.enqueueUpdate(0);
    ItemChange add;
    add.kind      = ItemChangeKind::AddItem;
    add.packageId = kCharacterItemPackageNormal;
    add.item      = { 7101, 3920016, 999, 1, std::nullopt, std::nullopt };
    ItemChange equip;
    equip.kind                                  = ItemChangeKind::EquipItem;
    equip.packageId                             = static_cast<std::uint8_t>(bahamut::ClassId::Arc);
    equip.slot                                  = 5;
    equip.item                                  = add.item;
    const std::array                 operations = { add, equip };
    CharacterAppearance              appearance;
    const CharacterTransactionResult result = SaveItemChangesWithLoadout(0x100, operations, appearance, nullptr);
    CHECK_FALSE(result.save.Succeeded());
    CHECK(result.outcome == InventorySaveResult::NotSaved);
    REQUIRE(fake.db.calls.size() == 7);
    CHECK(fake.db.calls[1].query == kLockCharacterRowSql);
    CHECK(fake.db.calls[2].query == kInsertServerItemSql);
    CHECK(fake.db.calls[3].query == kInsertCharacterInventoryItemSql);
    CHECK(fake.db.calls[4].query == kEquipCharacterInventoryItemSql);
    CHECK(fake.db.calls[5].query == kSaveCharacterEquipmentAppearanceSql);
    CHECK(fake.db.calls[6].query == "ROLLBACK");
}

TEST_CASE("Starter completion marker failure rolls back the grant and link", "[map][inventory][starter][character-persistence]")
{
    using namespace bahamut::map;
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::uint64_t>(0x100) } });
    fake.db.enqueueUpdate(1);
    fake.db.enqueueUpdate(1);
    fake.db.enqueueUpdate(1);
    fake.db.enqueueUpdate(1);
    fake.db.enqueueFailure(1);
    fake.db.enqueueUpdate(0);
    ItemChange add;
    add.kind      = ItemChangeKind::AddItem;
    add.packageId = kCharacterItemPackageNormal;
    add.item      = { 7101, 3920016, 999, 1, std::nullopt, std::nullopt };
    ItemChange equip;
    equip.kind                                  = ItemChangeKind::EquipItem;
    equip.packageId                             = static_cast<std::uint8_t>(bahamut::ClassId::Arc);
    equip.slot                                  = 5;
    equip.item                                  = add.item;
    const std::array                 operations = { add, equip };
    CharacterAppearance              appearance;
    const CharacterVar               marker{ "StarterArcherArrows", 1, 0 };
    const CharacterTransactionResult result = SaveItemChangesWithLoadout(0x100, operations, appearance, &marker);
    CHECK_FALSE(result.save.Succeeded());
    CHECK(result.outcome == InventorySaveResult::NotSaved);
    REQUIRE(fake.db.calls.size() == 8);
    CHECK(fake.db.calls[5].query == kSaveCharacterEquipmentAppearanceSql);
    CHECK(fake.db.calls[6].query == kSaveCharacterVarSql);
    CHECK(ParamAs<std::string>(fake.db.calls[6].params[1]) == "StarterArcherArrows");
    CHECK(fake.db.calls[7].query == "ROLLBACK");
}

TEST_CASE("Quantity persistence requires the actual character package link", "[map][inventory][database][character-persistence]")
{
    using namespace bahamut::map;
    CharacterCore seed;
    seed.name                      = "QuantityOwner";
    seed.currentZoneId             = 23001;
    seed.tribe                     = 1;
    seed.parameters.mainSkill      = bahamut::ClassId::Thm;
    seed.parameters.mainSkillLevel = 25;
    seed.classLevels.thm           = 25;
    CharacterItemPackage currency;
    currency.packageId = kCharacterItemPackageCurrencyCrystals;
    currency.items.push_back({ 0, 1000001, 100, 1, std::nullopt, std::nullopt });
    seed.itemPackages.push_back(currency);
    auto fixture = bahamut::test::TestChar::Create(std::move(seed));
    auto loaded  = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(loaded.Succeeded());
    const auto found = std::find_if(loaded.character->itemPackages.begin(), loaded.character->itemPackages.end(), [](const auto& package)
                                    {
                                        return package.packageId == kCharacterItemPackageCurrencyCrystals;
                                    });
    REQUIRE(found != loaded.character->itemPackages.end());
    REQUIRE(found->items.size() == 1);
    ItemChange update;
    update.kind             = ItemChangeKind::UpdateItemQuantity;
    update.packageId        = 0;
    update.item             = found->items.front();
    update.item.quantity    = 101;
    update.expectedQuantity = 100;
    CHECK_FALSE(bahamut::test::SaveItemChange(fixture.CharacterId(), update).Succeeded());
    update.packageId = kCharacterItemPackageCurrencyCrystals;
    CHECK_FALSE(bahamut::test::SaveItemChange(fixture.CharacterId() + 1, update).Succeeded());
    REQUIRE(bahamut::test::SaveItemChange(fixture.CharacterId(), update).Succeeded());
    ItemChange consume;
    consume.kind             = ItemChangeKind::RemoveItem;
    consume.packageId        = update.packageId;
    consume.item             = update.item;
    consume.expectedQuantity = 101;
    REQUIRE(bahamut::test::SaveItemChange(fixture.CharacterId(), consume).Succeeded());
    update.expectedQuantity = 101;
    update.item.quantity    = 201;
    CHECK_FALSE(bahamut::test::SaveItemChange(fixture.CharacterId(), update).Succeeded());
    auto orphan = bahamut::db::PreparedStmt("SELECT quantity FROM item_instances WHERE id=?", update.item.serverItemId);
    REQUIRE(orphan);
    REQUIRE(orphan->Next());
    CHECK(orphan->Get<std::uint32_t>("quantity") == 101);
    REQUIRE(fixture.Cleanup());
}

namespace
{

bahamut::map::NpcRepairCatalog NpcRepositoryCatalog()
{
    bahamut::map::QueryItems repository;
    const auto               catalog = repository.GetItems();
    REQUIRE(catalog.Succeeded());
    const auto item = std::find_if(catalog.entries.begin(), catalog.entries.end(), [](const auto& entry)
                                   {
                                       return entry.itemId == 8011608;
                                   });
    REQUIRE(item != catalog.entries.end());
    return { item->itemId, item->isRepairable, item->durability, item->equipmentLevel };
}

bahamut::map::CharacterCore NpcRepositorySeed(std::uint32_t gil)
{
    using namespace bahamut::map;
    CharacterCore seed;
    seed.name                      = "Repository Seed";
    seed.currentZoneId             = 150;
    seed.tribe                     = 1;
    seed.parameters.mainSkill      = bahamut::ClassId::Thm;
    seed.parameters.mainSkillLevel = 50;
    seed.classLevels.thm           = 50;
    CharacterItemPackage normal;
    normal.packageId = kCharacterItemPackageNormal;
    CharacterInventoryItem item;
    item.itemId   = 8011608;
    item.quantity = 1;
    item.quality  = 1;
    CharacterItemModifiers modifiers;
    modifiers.durability  = 500;
    modifiers.spiritbind  = 17;
    modifiers.mainQuality = 2;
    modifiers.subQuality  = { 3, 4, 5 };
    modifiers.param1      = 123;
    modifiers.param2      = 456;
    modifiers.param3      = 789;
    item.modifiers        = modifiers;
    normal.items.push_back(item);
    seed.itemPackages.push_back(normal);
    CharacterItemPackage currency;
    currency.packageId = kCharacterItemPackageCurrencyCrystals;
    if (gil)
    {
        currency.items.push_back({ 0, 1000001, gil, 1, std::nullopt, std::nullopt });
    }
    seed.itemPackages.push_back(currency);
    // TestChar binds this cached index to its allocated full-width instance.
    seed.activeEquipment.classId = seed.parameters.mainSkill;
    seed.activeEquipment.entries = { { 8, 0, item.itemId, std::size_t{ 0 } } };
    return seed;
}

bahamut::map::NpcRepairQuote NpcRepositoryQuote(const bahamut::map::CharacterCore&    core,
                                                const bahamut::map::NpcRepairCatalog& catalog,
                                                std::uint16_t                         slot      = 0,
                                                std::uint16_t                         equipSlot = 8)
{
    using namespace bahamut::map;
    const auto* normal = FindCharacterItemPackage(core, kCharacterItemPackageNormal);
    REQUIRE(normal);
    REQUIRE(slot < normal->items.size());
    const auto& item = normal->items[slot];
    REQUIRE(item.modifiers);
    NpcRepairQuote quote;
    quote.slot               = slot;
    quote.packageId          = kCharacterItemPackageNormal;
    quote.serverItemId       = item.serverItemId;
    quote.itemId             = item.itemId;
    quote.quantity           = item.quantity;
    quote.quality            = item.quality;
    quote.classId            = core.parameters.mainSkill;
    quote.equipSlot          = equipSlot;
    quote.expectedDurability = item.modifiers->durability;
    quote.targetDurability   = catalog.durability;
    quote.gil                = NpcRepairPrice(catalog.equipmentLevel);
    return quote;
}

class NpcRepositoryFault final : public bahamut::db::Database
{
public:
    enum class Fault
    {
        Debit,
        LostAck,
        RollbackLost
    };

    NpcRepositoryFault(bahamut::db::Database& production, Fault fault)
    : production_(production)
    , fault_(fault)
    {
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string&                          sql,
                                                    const std::vector<bahamut::db::BoundValue>& params) override
    {
        if (sql == bahamut::map::kUpdateNpcRepairDurabilitySql)
        {
            condition_ = true;
        }
        if (condition_ && (sql == bahamut::map::kDeleteCharacterInventoryItemSql || sql == bahamut::map::kUpdateServerItemQuantitySql) &&
            fault_ != Fault::LostAck)
        {
            bahamut::db::detail::SetLastErrorNumber(1);
            return nullptr;
        }
        auto actual = production_.Execute(sql, params);
        if (actual && ((sql == "COMMIT" && fault_ == Fault::LostAck) || (sql == "ROLLBACK" && fault_ == Fault::RollbackLost)))
        {
            bahamut::db::detail::SetLastErrorNumber(2013);
            return nullptr;
        }
        return actual;
    }

    std::string GetVersion() override
    {
        return production_.GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return production_.GetDriverVersion();
    }

private:
    bahamut::db::Database& production_;
    Fault                  fault_;
    bool                   condition_ = false;
};

} // namespace

TEST_CASE("NPC repair repository preserves raw modifiers and typed owned predicates", "[map][inventory][npc][database][character-persistence]")
{
    using namespace bahamut::map;
    const auto catalog = NpcRepositoryCatalog();
    auto       fixture = bahamut::test::TestChar::Create(NpcRepositorySeed(NpcRepairPrice(catalog.equipmentLevel)));
    auto       loaded  = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(loaded.Succeeded());
    const auto quote = NpcRepositoryQuote(*loaded.character, catalog);
    REQUIRE(quote.serverItemId > 9007199254740991ULL);
    REQUIRE(MatchesNpcRepairQuote(*loaded.character, quote));
    for (const std::string field : { "slot", "instance", "item", "quantity", "quality", "class", "equipment", "condition" })
    {
        INFO(field);
        auto stale = quote;
        if (field == "slot")
        {
            ++stale.slot;
        }
        else if (field == "instance")
        {
            ++stale.serverItemId;
        }
        else if (field == "item")
        {
            ++stale.itemId;
        }
        else if (field == "quantity")
        {
            ++stale.quantity;
        }
        else if (field == "quality")
        {
            ++stale.quality;
        }
        else if (field == "class")
        {
            stale.classId = bahamut::ClassIdFromValue(bahamut::ClassIdValue(stale.classId) + 1U);
        }
        else if (field == "equipment")
        {
            ++stale.equipSlot;
        }
        else
        {
            ++stale.expectedDurability;
        }
        CHECK_FALSE(MatchesNpcRepairQuote(*loaded.character, stale));
        const auto refused = SaveNpcRepairForGil(fixture.CharacterId(), fixture.CharacterId(), std::array{ stale }, std::array{ catalog });
        CHECK(refused.resultCode == InventorySaveResult::NotSaved);
        CHECK(refused.clientSends.empty());
        CHECK_FALSE(refused.character);
    }
    for (const bool wrongTarget : { false, true })
    {
        auto wrong = quote;
        if (wrongTarget)
        {
            --wrong.targetDurability;
        }
        else
        {
            ++wrong.gil;
        }
        const auto refused = SaveNpcRepairForGil(fixture.CharacterId(), fixture.CharacterId(), std::array{ wrong }, std::array{ catalog });
        CHECK(refused.error == InventoryOperationError::InvalidRepairTarget);
        CHECK(refused.resultCode == InventorySaveResult::NotSaved);
    }
    fixture.TrackServerItemIdForCleanup(quote.serverItemId);
    const auto* currency = FindCharacterItemPackage(*loaded.character, kCharacterItemPackageCurrencyCrystals);
    REQUIRE((currency && currency->items.size() == 1));
    fixture.TrackServerItemIdForCleanup(currency->items.front().serverItemId);
    const auto saved = SaveNpcRepairForGil(fixture.CharacterId(), fixture.CharacterId(), std::array{ quote }, std::array{ catalog });
    REQUIRE(saved.resultCode == InventorySaveResult::Saved);
    REQUIRE(saved.character);
    CHECK(saved.error == InventoryOperationError::None);
    CHECK(saved.repositoryError == CharacterRepositoryError::None);
    REQUIRE_FALSE(saved.clientSends.empty());
    const auto savedCore = LoadCharacterCore(fixture.CharacterId());
    REQUIRE(savedCore.Succeeded());
    const auto* normal = FindCharacterItemPackage(*savedCore.character, kCharacterItemPackageNormal);
    REQUIRE((normal && normal->items.size() == 1));
    CHECK(normal->items.front().serverItemId == quote.serverItemId);
    CHECK(normal->items.front().quantity == quote.quantity);
    CHECK(normal->items.front().quality == quote.quality);
    REQUIRE(normal->items.front().modifiers);
    CHECK(normal->items.front().modifiers->durability == catalog.durability);
    CHECK(FindCharacterItemPackage(*savedCore.character, kCharacterItemPackageCurrencyCrystals)->items.empty());
    auto raw = bahamut::db::PreparedStmt("SELECT main_quality,sub_quality1,sub_quality2,sub_quality3,param1,param2,param3,spiritbind,materia1,materia2,materia3,materia4,materia5 FROM item_instance_modifiers WHERE item_instance_id=?", quote.serverItemId);
    REQUIRE((raw && raw->Next()));
    CHECK(raw->Get<std::uint8_t>("main_quality") == 2);
    CHECK(raw->Get<std::uint8_t>("sub_quality1") == 3);
    CHECK(raw->Get<std::uint8_t>("sub_quality2") == 4);
    CHECK(raw->Get<std::uint8_t>("sub_quality3") == 5);
    CHECK(raw->Get<std::uint32_t>("param1") == 123);
    CHECK(raw->Get<std::uint32_t>("param2") == 456);
    CHECK(raw->Get<std::uint32_t>("param3") == 789);
    CHECK(raw->Get<std::uint16_t>("spiritbind") == 17);
    for (const char* field : { "materia1", "materia2", "materia3", "materia4", "materia5" })
    {
        CHECK(raw->Get<std::uint16_t>(field) == 0);
    }
    const auto duplicate = SaveNpcRepairForGil(fixture.CharacterId(), fixture.CharacterId(), std::array{ quote }, std::array{ catalog });
    CHECK(duplicate.resultCode == InventorySaveResult::NotSaved);
    CHECK(duplicate.error == InventoryOperationError::StaleRepairTarget);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("NPC repair repository prices every item level", "[map][inventory][npc][database][character-persistence]")
{
    using namespace bahamut::map;
    constexpr std::array<std::pair<std::int32_t, std::uint32_t>, 8> kPrices{
        { { 0, 1U }, { 1, 1U }, { 10, 10U }, { 15, 23U }, { 20, 40U }, { 30, 90U }, { 40, 160U }, { 50, 250U } }
    };
    for (const auto& [level, price] : kPrices)
    {
        INFO("level " << level);
        CHECK(NpcRepairPrice(level) == price);
        auto catalog           = NpcRepositoryCatalog();
        catalog.equipmentLevel = level;
        auto       fixture     = bahamut::test::TestChar::Create(NpcRepositorySeed(price + 1U));
        const auto loaded      = LoadCharacterCore(fixture.CharacterId());
        REQUIRE(loaded.Succeeded());
        const auto quote = NpcRepositoryQuote(*loaded.character, catalog);
        fixture.TrackServerItemIdForCleanup(quote.serverItemId);
        const auto saved = SaveNpcRepairForGil(fixture.CharacterId(), fixture.CharacterId(), std::array{ quote }, std::array{ catalog });
        REQUIRE(saved.resultCode == InventorySaveResult::Saved);
        REQUIRE(saved.character);
        const auto* currency = FindCharacterItemPackage(*saved.character, kCharacterItemPackageCurrencyCrystals);
        REQUIRE((currency && currency->items.size() == 1));
        CHECK(currency->items.front().quantity == 1U);
        fixture.TrackServerItemIdForCleanup(currency->items.front().serverItemId);
        REQUIRE(fixture.Cleanup());
    }
}

TEST_CASE("NPC repair repository settles several items and their summed price together", "[map][inventory][npc][database][character-persistence]")
{
    using namespace bahamut::map;
    const auto          catalog = NpcRepositoryCatalog();
    const std::uint32_t price   = NpcRepairPrice(catalog.equipmentLevel);
    // "short" holds enough for either item alone, "debit" fails after both condition writes.
    for (const std::string mode : { "saved", "short", "stale", "debit" })
    {
        INFO(mode);
        const std::uint32_t gil       = mode == "short" ? price * 2U - 1U : price * 2U + 1U;
        auto                seed      = NpcRepositorySeed(gil);
        auto*               inventory = FindCharacterItemPackage(seed, kCharacterItemPackageNormal);
        REQUIRE((inventory && inventory->items.size() == 1));
        const auto second = inventory->items.front();
        inventory->items.push_back(second);
        seed.activeEquipment.entries.push_back({ 9, 0, second.itemId, std::size_t{ 1 } });
        auto       fixture = bahamut::test::TestChar::Create(std::move(seed));
        const auto loaded  = LoadCharacterCore(fixture.CharacterId());
        REQUIRE(loaded.Succeeded());
        std::array quotes{ NpcRepositoryQuote(*loaded.character, catalog), NpcRepositoryQuote(*loaded.character, catalog, 1, 9) };
        for (const auto& quote : quotes)
        {
            fixture.TrackServerItemIdForCleanup(quote.serverItemId);
        }
        fixture.TrackServerItemIdForCleanup(FindCharacterItemPackage(*loaded.character, kCharacterItemPackageCurrencyCrystals)->items.front().serverItemId);
        if (mode == "stale")
        {
            --quotes[1].expectedDurability;
        }
        const std::array          catalogs{ catalog, catalog };
        NpcRepairRepositoryResult result;
        NpcRepositoryFault        backend(bahamut::db::GetDatabase(), NpcRepositoryFault::Fault::Debit);
        if (mode == "debit")
        {
            bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
            result = SaveNpcRepairForGil(fixture.CharacterId(), fixture.CharacterId(), quotes, catalogs);
        }
        else
        {
            result = SaveNpcRepairForGil(fixture.CharacterId(), fixture.CharacterId(), quotes, catalogs);
        }
        const bool saved = mode == "saved";
        CHECK(result.resultCode == (saved ? InventorySaveResult::Saved : InventorySaveResult::NotSaved));
        const auto after = LoadCharacterCore(fixture.CharacterId());
        REQUIRE(after.Succeeded());
        const auto* items = FindCharacterItemPackage(*after.character, kCharacterItemPackageNormal);
        REQUIRE((items && items->items.size() == 2));
        for (const auto& item : items->items)
        {
            REQUIRE(item.modifiers);
            CHECK(item.modifiers->durability == (saved ? catalog.durability : 500U));
        }
        CHECK(FindCharacterItemPackage(*after.character, kCharacterItemPackageCurrencyCrystals)->items.front().quantity == (saved ? 1U : gil));
        REQUIRE(fixture.Cleanup());
    }
}

TEST_CASE("NPC repair repository distinguishes rollback acknowledgement and uncertain save", "[map][inventory][npc][database][character-persistence]")
{
    using namespace bahamut::map;
    const auto catalog = NpcRepositoryCatalog();
    for (const auto fault : { NpcRepositoryFault::Fault::Debit, NpcRepositoryFault::Fault::LostAck, NpcRepositoryFault::Fault::RollbackLost })
    {
        auto       fixture = bahamut::test::TestChar::Create(NpcRepositorySeed(100));
        const auto before  = LoadCharacterCore(fixture.CharacterId());
        REQUIRE(before.Succeeded());
        const auto                quote = NpcRepositoryQuote(*before.character, catalog);
        NpcRepairRepositoryResult result;
        NpcRepositoryFault        backend(bahamut::db::GetDatabase(), fault);
        {
            bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
            result = SaveNpcRepairForGil(fixture.CharacterId(), fixture.CharacterId(), std::array{ quote }, std::array{ catalog });
        }
        CHECK(result.resultCode == (fault == NpcRepositoryFault::Fault::Debit ? InventorySaveResult::NotSaved : InventorySaveResult::Unknown));
        CHECK(result.repositoryError == CharacterRepositoryError::TransactionFailed);
        CHECK(result.clientSends.empty());
        CHECK_FALSE(result.character);
        const auto saved = LoadCharacterCore(fixture.CharacterId());
        REQUIRE(saved.Succeeded());
        const auto* normal = FindCharacterItemPackage(*saved.character, kCharacterItemPackageNormal);
        REQUIRE((normal && normal->items.size() == 1));
        CHECK(normal->items.front().modifiers->durability == (fault == NpcRepositoryFault::Fault::LostAck ? catalog.durability : 500));
        const auto* currency = FindCharacterItemPackage(*saved.character, kCharacterItemPackageCurrencyCrystals);
        REQUIRE((currency && currency->items.size() == 1));
        CHECK(currency->items.front().quantity == (fault == NpcRepositoryFault::Fault::LostAck ? 10U : 100U));
        REQUIRE(fixture.Cleanup());
    }
    auto       insufficient = bahamut::test::TestChar::Create(NpcRepositorySeed(0));
    const auto loaded       = LoadCharacterCore(insufficient.CharacterId());
    REQUIRE(loaded.Succeeded());
    const auto refused = SaveNpcRepairForGil(insufficient.CharacterId(), insufficient.CharacterId(), std::array{ NpcRepositoryQuote(*loaded.character, catalog) }, std::array{ catalog });
    CHECK(refused.resultCode == InventorySaveResult::NotSaved);
    CHECK(refused.error == InventoryOperationError::InsufficientResource);
    CHECK(refused.clientSends.empty());
    REQUIRE(insufficient.Cleanup());
}

namespace
{

bahamut::test::TestChar MakePartyLootRepositoryCharacter()
{
    using namespace bahamut::map;
    CharacterCore seed;
    seed.name                      = "Loot Receipt";
    seed.currentZoneId             = 23001U;
    seed.tribe                     = 1;
    seed.parameters.mainSkill      = bahamut::ClassId::Thm;
    seed.parameters.mainSkillLevel = seed.classLevels.thm = 25;
    seed.itemPackages.push_back({ kCharacterItemPackageNormal, { { 0U, 10007005U, 5U, 1U } } });
    return bahamut::test::TestChar::Create(std::move(seed));
}

class PartyLootRepositoryObservation final : public bahamut::db::Database
{
public:
    PartyLootRepositoryObservation()
    : real_(&bahamut::db::GetDatabase())
    {
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& query, const std::vector<bahamut::db::BoundValue>& params) override
    {
        queries.push_back(query);
        if (beforeQuery)
        {
            beforeQuery(query);
        }
        if (query == failedQuery)
        {
            failedQuery.clear();
            bahamut::db::detail::SetLastErrorNumber(1U);
            return nullptr;
        }
        auto result = real_->Execute(query, params);
        if (query == "COMMIT" && loseCommit && result)
        {
            loseCommit = false;
            bahamut::db::detail::SetLastErrorNumber(2013U);
            return nullptr; // the real connector saved; only its ACK is lost
        }
        return result;
    }

    std::string GetVersion() override
    {
        return real_->GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return real_->GetDriverVersion();
    }

    std::vector<std::string>                queries;
    std::string                             failedQuery;
    bool                                    loseCommit = false;
    std::function<void(const std::string&)> beforeQuery;

private:
    bahamut::db::Database* real_;
};

bahamut::map::NormalLootTransaction MakePartyLootRepositoryTransaction(std::uint32_t characterId)
{
    using namespace bahamut::map;
    auto loaded = LoadCharacterCore(characterId);
    REQUIRE(loaded.Succeeded());
    NormalLootTransaction transaction;
    transaction.characterId = characterId;
    transaction.markerName  = "ol:00000000000000000000000000000001:40000001:0000000000000001";
    transaction.before      = *loaded.character;
    auto               copy = transaction.before;
    InventoryOperation add;
    add.itemId      = 10007005U;
    add.quantity    = 1U;
    add.quality     = 1U;
    add.maxStack    = 99U;
    const auto plan = ApplyInventoryOperations(copy, characterId, std::span(&add, 1U));
    REQUIRE(plan.Succeeded());
    REQUIRE(plan.Changed());
    transaction.changes             = plan.stateChanges;
    transaction.reservedItemIdFloor = copy.nextGeneratedServerItemIdFloor;
    for (const auto& change : transaction.changes)
    {
        if (change.kind == ItemChangeKind::AddItem)
        {
            transaction.allocatedItemIds.push_back(change.item.serverItemId);
        }
    }
    return transaction;
}

std::uint32_t PartyLootSkinQuantity(std::uint32_t characterId)
{
    auto loaded = bahamut::map::LoadCharacterCore(characterId);
    REQUIRE(loaded.Succeeded());
    std::uint32_t total = 0U;
    for (const auto& package : loaded.character->itemPackages)
    {
        for (const auto& item : package.items)
        {
            if (item.itemId == 10007005U)
            {
                total += item.quantity;
            }
        }
    }
    return total;
}

} // namespace

TEST_CASE("Party loot variable fence protects canonical mixed and collated stored receipt targets", "[map][party-loot][database][character-persistence]")
{
    using namespace bahamut::map;
    auto fixture = MakePartyLootRepositoryCharacter();
    REQUIRE(fixture.Error().empty());
    const auto        id     = fixture.CharacterId();
    const std::string marker = "ol:00000000000000000000000000000002:40000001:0000000000000001";
    REQUIRE(SetCharacterVar(id, marker, 1, 0).Succeeded());
    const std::vector<std::string> targets{ marker, "OL:" + marker.substr(3), "oL:" + marker.substr(3), "\xc3\xb2l:" + marker.substr(3) };
    for (const auto& name : targets)
    {
        INFO(name);
        for (const auto operation : { GenericVarOperation::Set, GenericVarOperation::Increment, GenericVarOperation::Validate })
        {
            const auto result = ApplyGenericCharacterVar(id, name, operation, 7, 9);
            CHECK(result.resultCode == GenericVarResultCode::Reserved);
            CHECK_FALSE(result.Succeeded());
        }
        CHECK(ApplyGenericCharacterVar(id, name, GenericVarOperation::Set, 0).resultCode == GenericVarResultCode::Reserved);
    }
    for (const auto prefix : { "o", "%", "_", "" })
    {
        REQUIRE(SetCharacterVar(id, "normal", 10, 0).Succeeded());
        CHECK(ApplyGenericCharacterVar(id, prefix, GenericVarOperation::ClearPrefix).Succeeded());
        auto row = bahamut::db::PreparedStmt("SELECT CAST(name AS BINARY) AS stored_name,value FROM chara_vars WHERE character_id=? AND name=?", id, marker);
        REQUIRE(row);
        REQUIRE(row->Next());
        CHECK(row->GetBlobBytes("stored_name") == marker);
        CHECK(row->Get<std::int32_t>("value") == 1);
    }
    const std::string conversion = "mc:00000000000000000000000000000002:0000000000000001";
    REQUIRE(SetCharacterVar(id, conversion, 1, 0).Succeeded());
    for (const auto& alias : { conversion, "MC:" + conversion.substr(3), "m\xc4\x87:" + conversion.substr(3) })
    {
        CHECK(ApplyGenericCharacterVar(id, alias, GenericVarOperation::Set, 0).resultCode == GenericVarResultCode::Reserved);
    }
    REQUIRE(ApplyGenericCharacterVar(id, "", GenericVarOperation::ClearPrefix).Succeeded());
    auto conversionRow = bahamut::db::PreparedStmt("SELECT CAST(name AS BINARY) AS stored_name,value FROM chara_vars WHERE character_id=? AND name=?", id, conversion);
    REQUIRE(conversionRow);
    REQUIRE(conversionRow->Next());
    CHECK(conversionRow->GetBlobBytes("stored_name") == conversion);
    CHECK(conversionRow->Get<std::int32_t>("value") == 1);
    const std::string normal = "\xc3\xa9tude";
    REQUIRE(ApplyGenericCharacterVar(id, normal, GenericVarOperation::Set, 4).Succeeded());
    CHECK(ApplyGenericCharacterVar(id, normal, GenericVarOperation::Set, 4).Succeeded()); // unchanged affected-row zero is accepted
    CHECK(ApplyGenericCharacterVar(id, "absent", GenericVarOperation::Set, 0).Succeeded());
    const std::array<std::string, 1> names{ normal };
    const auto                       read = ReadNormalCharacterVarsFenced(id, names);
    REQUIRE(read.result.Succeeded());
    REQUIRE(read.vars.size() == 1U);
    CHECK(read.vars.front().name == normal);
    CHECK(read.vars.front().value == 4);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Party loot generic variables distinguish joined preparation query failure and uncertain save", "[map][party-loot][database][character-persistence]")
{
    using namespace bahamut::map;
    auto fixture = MakePartyLootRepositoryCharacter();
    REQUIRE(fixture.Error().empty());
    const auto                     id = fixture.CharacterId();
    PartyLootRepositoryObservation observer;
    {
        bahamut::db::testing::ScopedDatabaseInstall install(&observer);
        REQUIRE(bahamut::db::TransactionStart());
        GenericVarTransactionContext outer{ true, false };
        const auto                   pending = ApplyGenericCharacterVar(id, "joined", GenericVarOperation::Set, 42, 0, &outer);
        CHECK(pending.Pending());
        CHECK_FALSE(pending.Succeeded());
        CHECK(std::count(observer.queries.begin(), observer.queries.end(), "START TRANSACTION") == 1);
        CHECK(std::count(observer.queries.begin(), observer.queries.end(), "COMMIT") == 0);
        REQUIRE(bahamut::db::TransactionRollback());
        observer.failedQuery = std::string(kLockGenericCharacterVarSql);
        CHECK(ApplyGenericCharacterVar(id, "queryfailure", GenericVarOperation::Set, 1).resultCode == GenericVarResultCode::Unavailable);
        observer.loseCommit  = true;
        const auto uncertain = ApplyGenericCharacterVar(id, "normal", GenericVarOperation::Increment, 3);
        CHECK(uncertain.resultCode == GenericVarResultCode::Unknown);
        CHECK_FALSE(uncertain.Succeeded());
    }
    const std::array<std::string, 2> names{ "joined", "normal" };
    const auto                       read = ReadNormalCharacterVarsFenced(id, names);
    REQUIRE(read.result.Succeeded());
    REQUIRE(read.vars.size() == 1U);
    CHECK(read.vars.front().name == "normal");
    CHECK(read.vars.front().value == 3); // readback does not replay the increment
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Party loot unissued collision and Saving refuse inventory issuance before side effects", "[map][party-loot][database][character-persistence]")
{
    using namespace bahamut::map;
    auto fixture = MakePartyLootRepositoryCharacter();
    REQUIRE(fixture.Error().empty());
    auto                             transaction = MakePartyLootRepositoryTransaction(fixture.CharacterId());
    PartyLootRepositoryObservation   observer;
    const std::array<std::string, 3> collisions{ transaction.markerName,
                                                 "oL:" + transaction.markerName.substr(3),
                                                 "\xc3\xb2l:" + transaction.markerName.substr(3) };
    for (const auto& stored : collisions)
    {
        INFO(stored);
        transaction = MakePartyLootRepositoryTransaction(fixture.CharacterId());
        REQUIRE(SetCharacterVar(transaction.characterId, stored, 1, 0).Succeeded());
        {
            bahamut::db::testing::ScopedDatabaseInstall install(&observer);
            const auto                                  collision = SaveNormalLootInventory(transaction);
            CHECK(collision.resultCode == NormalLootResultCode::Conflict);
            CHECK_FALSE(collision.Succeeded());
            CHECK_FALSE(transaction.sharedStatus->mayHaveIssued);
            CHECK(std::count(observer.queries.begin(), observer.queries.end(), std::string(kUpdateServerItemQuantitySql)) == 0);
            CHECK_FALSE(CleanupNormalLootReceipt(transaction));
            CHECK(ReadNormalLootOutcomeFenced(transaction).resultCode == NormalLootResultCode::Held);
        }
        CHECK(PartyLootSkinQuantity(transaction.characterId) == 5U);
        REQUIRE(DeleteCharacterVar(transaction.characterId, stored).Succeeded());
    }
    transaction          = MakePartyLootRepositoryTransaction(fixture.CharacterId());
    unsigned nested      = 0U;
    observer.beforeQuery = [&](const std::string& query)
    {
        if (query == "START TRANSACTION")
        {
            ++nested;
            CHECK(SaveNormalLootInventory(transaction).resultCode == NormalLootResultCode::Held);
            CHECK(ReadNormalLootOutcomeFenced(transaction).resultCode == NormalLootResultCode::Held);
        }
    };
    {
        bahamut::db::testing::ScopedDatabaseInstall install(&observer);
        REQUIRE(SaveNormalLootInventory(transaction).Succeeded());
    }
    CHECK(nested == 1U);
    CHECK(PartyLootSkinQuantity(transaction.characterId) == 6U);
    transaction.sharedStatus->status = NormalLootStatus::Terminal;
    REQUIRE(CleanupNormalLootReceipt(transaction));
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Party loot lost save reply then consume alias clears and delayed retry never grant twice", "[map][party-loot][database][character-persistence]")
{
    using namespace bahamut::map;
    auto fixture = MakePartyLootRepositoryCharacter();
    REQUIRE(fixture.Error().empty());
    auto                           transaction = MakePartyLootRepositoryTransaction(fixture.CharacterId());
    auto                           delayed     = transaction; // shared native terminal authority, not a recreated transaction
    PartyLootRepositoryObservation observer;
    observer.loseCommit = true;
    {
        bahamut::db::testing::ScopedDatabaseInstall install(&observer);
        const auto                                  responseLost = SaveNormalLootInventory(transaction);
        CHECK(responseLost.resultCode == NormalLootResultCode::Unknown);
        CHECK(transaction.sharedStatus->mayHaveIssued);
    }
    REQUIRE(PartyLootSkinQuantity(transaction.characterId) == 6U);
    auto saved = LoadCharacterCore(transaction.characterId);
    REQUIRE(saved.Succeeded());
    auto       item = saved.character->itemPackages.front().items.front();
    ItemChange consume;
    consume.kind             = ItemChangeKind::UpdateItemQuantity;
    consume.packageId        = kCharacterItemPackageNormal;
    consume.item             = item;
    consume.item.quantity    = 5U;
    consume.expectedQuantity = 6U;
    REQUIRE(bahamut::test::SaveItemChange(transaction.characterId, consume).Succeeded());
    const std::string alias = "\xc3\xb2l:" + transaction.markerName.substr(3);
    CHECK(ApplyGenericCharacterVar(transaction.characterId, alias, GenericVarOperation::Set, 0).resultCode == GenericVarResultCode::Reserved);
    for (const auto prefix : { "o", "%", "_", "" })
    {
        REQUIRE(ApplyGenericCharacterVar(transaction.characterId, prefix, GenericVarOperation::ClearPrefix).Succeeded());
    }
    const auto recovered = ReadNormalLootOutcomeFenced(transaction);
    REQUIRE(recovered.Succeeded());
    CHECK(PartyLootSkinQuantity(transaction.characterId) == 5U);
    CHECK(SaveNormalLootInventory(transaction).resultCode == NormalLootResultCode::Held);
    transaction.sharedStatus->status = NormalLootStatus::Terminal;
    REQUIRE(CleanupNormalLootReceipt(transaction));
    CHECK(delayed.sharedStatus->status == NormalLootStatus::Terminal);
    CHECK(ReadNormalLootOutcomeFenced(delayed).resultCode == NormalLootResultCode::Held);
    CHECK(SaveNormalLootInventory(delayed).resultCode == NormalLootResultCode::Held);
    CHECK(PartyLootSkinQuantity(transaction.characterId) == 5U);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Database automatic character fixture preserves a colliding retained identity", "[map][database][fixture][character-persistence]")
{
    using namespace bahamut::map;
    CharacterCore seed;
    seed.name                      = "Fixture Collision";
    seed.currentZoneId             = 23001U;
    seed.tribe                     = 1U;
    seed.parameters.mainSkill      = bahamut::ClassId::Thm;
    seed.parameters.mainSkillLevel = seed.classLevels.thm = 25U;
    auto first                                            = bahamut::test::TestChar::Create(seed);
    // First allocation uses character/account/server; this explicit fixture
    // uses two more account/server identities before the next automatic one.
    seed.id       = first.CharacterId() + 5U;
    auto retained = bahamut::test::TestChar::Create(seed);
    seed.id       = 0U;
    auto fresh    = bahamut::test::TestChar::Create(seed);
    CHECK(fresh.CharacterId() != retained.CharacterId());
    auto rows = bahamut::db::PreparedStmt("SELECT id FROM chara WHERE id = ?", retained.CharacterId());
    REQUIRE((rows && rows->Next()));
    CHECK(rows->Get<std::uint32_t>("id") == retained.CharacterId());
    CHECK_FALSE(rows->Next());
    seed.id = retained.CharacterId();
    CHECK_THROWS_WITH(bahamut::test::TestChar::Create(seed),
                      "database character fixture id or name already exists");
    auto stillPresent = LoadCharacterCore(retained.CharacterId());
    REQUIRE(stillPresent.Succeeded());
    CHECK(stillPresent.character->name == retained.Character().name);
    REQUIRE(fresh.Cleanup());
    REQUIRE(retained.Cleanup());
    REQUIRE(first.Cleanup());
}

TEST_CASE("Party loot actual connector fences generic variables behind another connection character owner", "[map][party-loot][database][character-persistence]")
{
    using namespace bahamut::map;
    // GetDatabase() caches the default connector in the active backend pointer.
    REQUIRE(dynamic_cast<bahamut::db::LibMariaDbDatabase*>(&bahamut::db::GetDatabase()) != nullptr);
    auto fixture = MakePartyLootRepositoryCharacter();
    REQUIRE(fixture.Error().empty());
    auto mainId = bahamut::db::PreparedStmt("SELECT CONNECTION_ID() AS id");
    REQUIRE((mainId && mainId->Next()));
    const auto connection = mainId->Get<std::uint64_t>("id");
    REQUIRE(bahamut::db::TransactionStart());
    GenericVarTransactionContext outer{ true, false };
    REQUIRE(LockGenericCharacterVarOwner(fixture.CharacterId(), outer).Pending());
    std::promise<void> entering;
    auto               ready  = entering.get_future();
    auto               worker = std::async(std::launch::async, [&]
                                           {
                                 auto       own = bahamut::db::PreparedStmt("SELECT CONNECTION_ID() AS id");
                                 const auto id  = own && own->Next() ? own->Get<std::uint64_t>("id") : 0U;
                                 entering.set_value();
                                 const auto result = ApplyGenericCharacterVar(fixture.CharacterId(), "serialized", GenericVarOperation::Set, 7);
                                 return std::make_pair(id, result.Succeeded());
                                           });
    ready.wait();
    const auto waiting  = worker.wait_for(std::chrono::milliseconds(200));
    const bool released = bahamut::db::TransactionCommit(); // release before any failing CHECK
    const auto result   = worker.get();
    CHECK(released);
    CHECK(result.first != 0U);
    CHECK(result.first != connection);
    CHECK(waiting == std::future_status::timeout);
    CHECK(result.second);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Party loot fenced before retains absent and stored zero modifier rows behind effective catalog defaults", "[map][party-loot][database][character-persistence]")
{
    using namespace bahamut::map;
    for (const bool storedZero : { false, true })
    {
        INFO(storedZero);
        CharacterCore seed;
        seed.name                      = "Loot Raw Before";
        seed.currentZoneId             = 23001U;
        seed.tribe                     = 1U;
        seed.parameters.mainSkill      = bahamut::ClassId::Arc;
        seed.parameters.mainSkillLevel = seed.classLevels.arc = 25U;
        seed.itemPackages.push_back({ kCharacterItemPackageNormal,
                                      { { 0U, 4070001U, 1U, 1U }, { 0U, 10007005U, 5U, 1U } } });
        if (storedZero)
        {
            seed.itemPackages.front().items.front().modifiers = CharacterItemModifiers{};
        }
        seed.activeEquipment.classId = bahamut::ClassId::Arc;
        seed.activeEquipment.entries = { { 0U, 0U, 4070001U, 0U } };
        auto fixture                 = bahamut::test::TestChar::Create(std::move(seed));
        REQUIRE(fixture.Error().empty());
        auto       transaction = MakePartyLootRepositoryTransaction(fixture.CharacterId());
        const auto bow         = std::find_if(transaction.before.itemPackages.front().items.begin(),
                                              transaction.before.itemPackages.front().items.end(),
                                              [](const auto& item)
                                              {
                                          return item.itemId == 4070001U;
                                              });
        REQUIRE(bow != transaction.before.itemPackages.front().items.end());
        REQUIRE(bow->modifiers.has_value());
        CHECK((bow->modifiers->durability == 0U) == storedZero);
        REQUIRE(transaction.before.activeEquipment.entries.size() == 1U);
        CHECK(transaction.before.activeEquipment.entries.front().serverItemId == bow->serverItemId);
        PartyLootRepositoryObservation database;
        database.failedQuery = std::string(kUpdateServerItemQuantitySql);
        {
            bahamut::db::testing::ScopedDatabaseInstall scope(&database);
            CHECK(SaveNormalLootInventory(transaction).resultCode == NormalLootResultCode::NotSaved);
        }
        REQUIRE(transaction.rawBeforePrepared);
        const auto raw = std::find_if(transaction.rawBefore.begin(), transaction.rawBefore.end(), [](const auto& item)
                                      {
                                          return item.item.itemId == 4070001U;
                                      });
        REQUIRE(raw != transaction.rawBefore.end());
        CHECK(raw->item.modifiers.has_value() == storedZero);
        if (storedZero)
        {
            CHECK(raw->item.modifiers->durability == 0U);
            CHECK(raw->item.modifiers->mainQuality == 0U);
            CHECK((raw->item.modifiers->subQuality == std::array<std::uint8_t, 3>{}));
            CHECK(raw->item.modifiers->param1 == 0U);
            CHECK(raw->item.modifiers->param2 == 0U);
            CHECK(raw->item.modifiers->param3 == 0U);
            CHECK(raw->item.modifiers->spiritbind == 0U);
            CHECK((raw->item.modifiers->materia == std::array<std::uint16_t, 5>{}));
        }
        CHECK_FALSE(raw->item.dealing.has_value());
        // This retry compares the retained raw snapshot, not a synthesized Core.
        REQUIRE(SaveNormalLootInventory(transaction).Succeeded());
        CHECK(PartyLootSkinQuantity(fixture.CharacterId()) == 6U);
        transaction.sharedStatus->status = NormalLootStatus::Terminal;
        REQUIRE(CleanupNormalLootReceipt(transaction));
        auto after           = MakePartyLootRepositoryTransaction(fixture.CharacterId());
        database.failedQuery = std::string(kUpdateServerItemQuantitySql);
        {
            bahamut::db::testing::ScopedDatabaseInstall scope(&database);
            CHECK(SaveNormalLootInventory(after).resultCode == NormalLootResultCode::NotSaved);
        }
        const auto afterBow = std::find_if(after.rawBefore.begin(), after.rawBefore.end(), [](const auto& item)
                                           {
                                               return item.item.itemId == 4070001U;
                                           });
        REQUIRE(afterBow != after.rawBefore.end());
        CHECK(afterBow->item.modifiers.has_value() == storedZero);
        if (storedZero)
        {
            CHECK(afterBow->item.modifiers->durability == 0U);
            CHECK(afterBow->item.modifiers->mainQuality == 0U);
            CHECK((afterBow->item.modifiers->subQuality == std::array<std::uint8_t, 3>{}));
            CHECK(afterBow->item.modifiers->param1 == 0U);
            CHECK(afterBow->item.modifiers->param2 == 0U);
            CHECK(afterBow->item.modifiers->param3 == 0U);
            CHECK(afterBow->item.modifiers->spiritbind == 0U);
            CHECK((afterBow->item.modifiers->materia == std::array<std::uint16_t, 5>{}));
        }
        CHECK_FALSE(afterBow->item.dealing.has_value());
        CHECK(afterBow->item.serverItemId == raw->item.serverItemId);
        CHECK(afterBow->item.quantity == raw->item.quantity);
        CHECK(PartyLootSkinQuantity(fixture.CharacterId()) == 6U);
    }
}

TEST_CASE("Save-retry conversion refuses changed state and freezes admitted results across save retries", "[map][conversion][lua][database][character-persistence]")
{
    using namespace bahamut::map;
    namespace fixture  = bahamut::test::map_lua_runtime;
    bool loseResponse  = false;
    bool lostUnapplied = false;
    bool rowsDiverge   = false;
    bool lowBond       = false;
    bool staleInstance = false;
    bool fullInventory = false;
    SECTION("definite rollback retries the same selected result")
    {
    }
    SECTION("lost response reads the saved result")
    {
        loseResponse = true;
    }
    SECTION("lost response that did not apply reads the before and retries the same result")
    {
        lostUnapplied = true;
    }
    SECTION("rows matching neither image are a conflict and publish nothing")
    {
        loseResponse = true;
        rowsDiverge  = true;
    }
    SECTION("incomplete spiritbond refuses without drawing")
    {
        lowBond = true;
    }
    SECTION("fenced reload refuses a replacement in the same slot")
    {
        staleInstance = true;
    }
    SECTION("removing the source frees a result slot in full inventory")
    {
        fullInventory = true;
    }
    const auto catalog = QueryItems{}.GetItems();
    REQUIRE(catalog.Succeeded());
    CharacterCore seed;
    seed.name          = "Frozen Conversion";
    seed.currentZoneId = 23001U;
    seed.tribe         = 1;
    seed.parameters.hp = seed.parameters.hpMax = 1000U;
    seed.parameters.mainSkill                  = bahamut::ClassId::Gla;
    seed.parameters.mainSkillLevel = seed.classLevels.gla = 20;
    CharacterInventoryItem source{ 0U, 4030001U, 1U, 1U };
    source.modifiers             = CharacterItemModifiers{};
    source.modifiers->durability = 100U;
    source.modifiers->spiritbind = lowBond ? 9999U : 10000U;
    seed.itemPackages.push_back({ kCharacterItemPackageNormal, { source } });
    const auto capacity = GetCharacterItemPackageCapacity(kCharacterItemPackageNormal);
    REQUIRE(capacity);
    if (fullInventory)
    {
        while (seed.itemPackages.front().items.size() < *capacity)
        {
            seed.itemPackages.front().items.push_back({ 0U, 10007005U, 1U, 1U });
        }
    }
    seed.itemPackages.push_back({ kCharacterItemPackageKeyItems, { { 0U, kMateriaAssimilatorItemId, 1U, 1U } } });
    auto row = bahamut::test::TestChar::Create(std::move(seed));
    REQUIRE(row.Error().empty());
    const auto            characterId = row.CharacterId();
    auto                  zones       = fixture::MakeZoneRegistry();
    bahamut::lua::LuaHost host(fixture::ProjectScriptsRoot());
    REQUIRE(host.StartupSucceeded());
    const std::array<StaticActorEntry, 1> actors{ { { kStaticActorIdBase | 24240U, "ItemMaterializeCommand", StaticActorKind::Command } } };
    const auto                            staticActors = BuildStaticActors(actors);
    REQUIRE(staticActors.Succeeded());
    LuaHostMapRuntime lua(host, BuildMapLuaStaticActorEntries(staticActors.actors), {}, catalog.entries);
    SeededMapRuntime  runtime(zones, lua);
    REQUIRE(runtime.ProcessSessionBegin({ characterId, true }).Succeeded());
    REQUIRE(host.LoadScriptCached("commands/client/ItemMaterializeCommand").Succeeded());
    sol::state_view state(host.RawState());
    // The production route is enabled. This admitted-event fixture exercises
    // the real ItemRef decoder, sol2 binding and native transaction.
    REQUIRE(state.safe_script(R"lua(
        local command = bahamut.scriptCache._byScriptPath['commands/client/itemmaterializecommand']
        command.onEventStarted = function(player, actor, triggerName, reference)
            assert(player:isMateriaConversionReady())
            local wrongOwner = { actorId = reference.actorId + 1, itemPackage = reference.itemPackage, slot = reference.slot }
            assert(player:convertItemToMateria(wrongOwner) == nil)
            local changedReference = { actorId = reference.actorId, itemPackage = reference.itemPackage, slot = reference.slot + 1 }
            local refused = player:convertItemToMateria(changedReference)
            assert(not refused.applied and refused.error == 'invalid_input')
            local first = player:convertItemToMateria(reference)
            local second = player:convertItemToMateria(reference)
            local repeated = player:convertItemToMateria(reference)
            bahamut.materiaFixtureResults = { first, second, repeated }
        end
    )lua",
                              sol::script_pass_on_error)
                .valid());
    std::size_t draws = 0U;
    runtime.Inventory().SetMateriaConversionDraw([&](std::uint32_t count)
                                                 {
                                                     ++draws;
                                                     return count == 4U ? 2U : 0U;
                                                 });
    PartyLootRepositoryObservation observer;
    bool                           armed      = true;
    bool                           commitLost = false;
    observer.beforeQuery                      = [&](const std::string& query)
    {
        // The first item insert is inside the conversion transaction, ahead of its COMMIT.
        if (armed && query == std::string(kInsertServerItemSql))
        {
            armed = false;
            if (loseResponse)
            {
                observer.loseCommit = true;
            }
            else if (lostUnapplied)
            {
                observer.failedQuery = "COMMIT";
            }
            else
            {
                observer.failedQuery = query;
            }
        }
        else if (rowsDiverge && !armed && query == "COMMIT")
        {
            commitLost = true;
        }
        else if (rowsDiverge && commitLost && query == "START TRANSACTION")
        {
            // The fenced read starts after the lost save reply: leave the output row with a different quantity.
            commitLost = false;
            CHECK(bahamut::db::PreparedStmt("UPDATE item_instances AS item INNER JOIN chara_inventory AS inventory ON inventory.item_instance_id = item.id "
                                            "SET item.quantity = 2 WHERE inventory.character_id = ? AND inventory.item_package = ?",
                                            characterId,
                                            kCharacterItemPackageNormal));
        }
    };
    const auto before = LoadCharacterCore(characterId);
    REQUIRE(before.Succeeded());
    const auto sourceId = before.character->itemPackages.front().items.front().serverItemId;
    if (staleInstance)
    {
        auto                              replacement = *before.character;
        std::array<InventoryOperation, 2> operations;
        operations[0].kind         = InventoryOperationKind::RemoveItemAtSlot;
        operations[0].packageId    = kCharacterItemPackageNormal;
        operations[0].slot         = 0U;
        operations[0].serverItemId = sourceId;
        operations[0].itemId       = source.itemId;
        operations[0].quality      = 1U;
        operations[0].quantity     = 1U;
        operations[1].kind         = InventoryOperationKind::AddItem;
        operations[1].packageId    = kCharacterItemPackageNormal;
        operations[1].itemId       = source.itemId;
        operations[1].quality      = 1U;
        operations[1].quantity     = 1U;
        operations[1].maxStack     = 1U;
        const auto replaced        = ApplyCraftInventoryOperations(replacement, characterId, operations);
        REQUIRE(replaced.Succeeded());
        REQUIRE(bahamut::test::SaveItemChanges(characterId, replaced.stateChanges).Succeeded());
    }
    auto       params = std::vector<std::uint8_t>{ 0x07U,
                                                   static_cast<std::uint8_t>(characterId >> 24U),
                                                   static_cast<std::uint8_t>(characterId >> 16U),
                                                   static_cast<std::uint8_t>(characterId >> 8U),
                                                   static_cast<std::uint8_t>(characterId),
                                                   0U,
                                                   0U,
                                                   static_cast<std::uint8_t>(kCharacterItemPackageNormal),
                                                   0x0FU };
    const auto event  = bahamut::tests::harness::BuildEventStartPacket(characterId, characterId, kStaticActorIdBase | 24240U, 0U, 0U, 2U, "commandForced", params);
    REQUIRE(event);
    {
        bahamut::db::testing::ScopedDatabaseInstall install(&observer);
        const auto                                  result = fixture::ProcessClientSubPacket(runtime, *event);
        REQUIRE(result.Succeeded());
    }
    sol::table results = state["bahamut"]["materiaFixtureResults"];
    REQUIRE(results.valid());
    if (lowBond || staleInstance)
    {
        CHECK(armed);
        CHECK(draws == 0U);
        for (int i = 1; i <= 3; ++i)
        {
            CHECK_FALSE(results[i]["applied"].get<bool>());
            CHECK(results[i]["error"].get<std::string>() == "ineligible");
        }
        const auto after = LoadCharacterCore(characterId);
        REQUIRE(after.Succeeded());
        REQUIRE(after.character->itemPackages.front().items.size() == 1U);
        const auto& retained = after.character->itemPackages.front().items.front();
        CHECK(retained.itemId == source.itemId);
        CHECK((retained.serverItemId != sourceId) == staleInstance);
        REQUIRE(row.Cleanup());
        return;
    }
    REQUIRE_FALSE(armed);
    CHECK(draws == 3U);
    if (rowsDiverge)
    {
        for (int i = 1; i <= 3; ++i)
        {
            CHECK_FALSE(results[i]["applied"].get<bool>());
        }
        const auto* held = runtime.Sessions().GetSession(characterId);
        REQUIRE(held);
        CHECK(held->materiaConversionInventoryUnknown);
        REQUIRE(held->character->itemPackages.front().items.size() == 1U);
        CHECK(held->character->itemPackages.front().items.front().serverItemId == sourceId);
        REQUIRE(row.Cleanup());
        return;
    }
    CHECK_FALSE(results[1]["applied"].get<bool>());
    CHECK(results[2]["applied"].get<bool>() == !lostUnapplied);
    CHECK(results[3]["applied"].get<bool>());
    CHECK(results[3]["replayed"].get<bool>() == !lostUnapplied);
    if (!lostUnapplied)
    {
        CHECK(results[2]["itemId"].get<std::uint32_t>() == results[3]["itemId"].get<std::uint32_t>());
    }
    CHECK(results[3]["quality"].get<std::uint8_t>() == 3U);
    const auto outputId = results[3]["itemId"].get<std::uint32_t>();
    const auto after    = LoadCharacterCore(characterId);
    REQUIRE(after.Succeeded());
    std::uint32_t quantity = 0U;
    for (const auto& package : after.character->itemPackages)
    {
        for (const auto& item : package.items)
        {
            CHECK(item.serverItemId != sourceId);
            if (item.itemId == outputId)
            {
                quantity += item.quantity;
                CHECK(item.quality == 3U);
            }
        }
    }
    CHECK(quantity == 1U);
    if (fullInventory)
    {
        CHECK(after.character->itemPackages.front().items.size() == *capacity);
    }
    CHECK(std::count(observer.queries.begin(), observer.queries.end(), std::string(kInsertServerItemSql)) == (loseResponse ? 1 : 2));
    CHECK(std::count(observer.queries.begin(), observer.queries.end(), std::string(kSaveCharacterVarSql)) == 0);
    const auto* live = runtime.Sessions().GetSession(characterId);
    REQUIRE(live);
    CHECK_FALSE(live->materiaConversionInventoryUnknown);
    CHECK_FALSE(live->normalLootInventoryUnknown);
    REQUIRE(row.Cleanup());
}

TEST_CASE("Materia melding fills only an empty first slot", "[map][conversion][lua][database][character-persistence]")
{
    using namespace bahamut::map;
    namespace fixture = bahamut::test::map_lua_runtime;
    bool decline      = false;
    bool occupied     = false;
    bool missing      = false;
    bool noCatalyst   = false;
    bool wrongClass   = false;
    SECTION("an accepted meld attaches the materia and debits it with one catalyst")
    {
    }
    SECTION("a declined meld changes nothing")
    {
        decline = true;
    }
    SECTION("a second slot is refused with a message")
    {
        occupied = true;
    }
    SECTION("a missing materia is refused without a prompt")
    {
        missing = true;
    }
    SECTION("a missing catalyst is refused without a prompt")
    {
        noCatalyst = true;
    }
    SECTION("the wrong crafting class is refused without a prompt")
    {
        wrongClass = true;
    }
    constexpr std::uint32_t kEquipmentId = 8030420U;
    constexpr std::uint32_t kMateriaId   = 10100001U;
    constexpr std::uint32_t kCatalystId  = 10013010U;
    const auto              catalog      = QueryItems{}.GetItems();
    REQUIRE(catalog.Succeeded());
    CharacterCore seed;
    seed.name          = "Meld Fixture";
    seed.currentZoneId = 23001U;
    seed.tribe         = 1;
    seed.parameters.hp = seed.parameters.hpMax = 1000U;
    seed.parameters.mainSkill                  = wrongClass ? bahamut::ClassId::Crp : bahamut::ClassId::Wvr;
    seed.parameters.mainSkillLevel = seed.classLevels.wvr = seed.classLevels.crp = 10;
    CharacterInventoryItem equipment{ 0U, kEquipmentId, 1U, 1U };
    equipment.modifiers             = CharacterItemModifiers{};
    equipment.modifiers->durability = 100U;
    if (occupied)
    {
        equipment.modifiers->materia[0] = 4U;
    }
    seed.itemPackages.push_back({ kCharacterItemPackageNormal, { equipment, { 0U, kMateriaId, 2U, 3U } } });
    if (!noCatalyst)
    {
        seed.itemPackages.back().items.push_back({ 0U, kCatalystId, 2U, 1U });
    }
    auto row = bahamut::test::TestChar::Create(std::move(seed));
    REQUIRE(row.Error().empty());
    const auto            characterId = row.CharacterId();
    auto                  zones       = fixture::MakeZoneRegistry();
    bahamut::lua::LuaHost host(fixture::ProjectScriptsRoot());
    REQUIRE(host.StartupSucceeded());
    LuaHostMapRuntime lua(host, fixture::ProjectStaticActors(), {}, catalog.entries);
    SeededMapRuntime  runtime(zones, lua);
    REQUIRE(runtime.ProcessSessionBegin({ characterId, true }).Succeeded());

    constexpr std::uint32_t   command = kStaticActorIdBase | 22014U;
    std::vector<std::uint8_t> params;
    bahamut::protocol::game::support::AppendLuaItemRef(params, characterId, 0U, 0U, static_cast<std::uint8_t>(kCharacterItemPackageNormal));
    bahamut::protocol::game::support::AppendLuaItemRef(params, characterId, 0U, static_cast<std::uint8_t>(missing ? 9U : 1U), static_cast<std::uint8_t>(kCharacterItemPackageNormal));
    params.push_back(0x0FU);
    const auto start = bahamut::tests::harness::BuildEventStartPacket(characterId, characterId, command, 0x410U, 0x510U, 2U, "commandForced", params);
    REQUIRE(start);
    const auto started = fixture::ProcessClientSubPacket(runtime, *start);
    REQUIRE(started.Succeeded());
    const bool prompted = !occupied && !missing && !noCatalyst && !wrongClass;
    CHECK(fixture::ContainsRunEventFunction(started, "delegateCommand") == prompted);
    const bool messaged = std::ranges::any_of(started.clientSends, [](const auto& packet)
                                              {
                                                  const auto message = bahamut::test::ReadGameMessage(packet);
                                                  return message && message->textId == 40238U;
                                              });
    CHECK(messaged == occupied);
    if (prompted)
    {
        const auto answer = bahamut::tests::harness::BuildEventUpdatePacket(
            characterId, command, 0x411U, 0x511U, 0x611U, 2U, { static_cast<std::uint8_t>(decline ? 0x04U : 0x03U), 0x0FU });
        REQUIRE(answer);
        const auto answered = fixture::ProcessClientSubPacket(runtime, *answer);
        REQUIRE(answered.Succeeded());
        CHECK(fixture::ContainsRunEventFunction(answered, "delegateCommand") == !decline);
        if (!decline)
        {
            const auto finished = bahamut::tests::harness::BuildEventUpdatePacket(characterId, command, 0x412U, 0x512U, 0x612U, 2U, { 0x0FU });
            REQUIRE(finished);
            REQUIRE(fixture::ProcessClientSubPacket(runtime, *finished).Succeeded());
        }
    }
    const auto* session = runtime.Sessions().GetSession(characterId);
    REQUIRE(session);
    CHECK(session->currentEventOwner == 0U);

    const bool melded = prompted && !decline;
    const auto after  = LoadCharacterCore(characterId);
    REQUIRE(after.Succeeded());
    std::uint32_t                materia  = 0U;
    std::uint32_t                catalyst = 0U;
    std::array<std::uint16_t, 5> attached{};
    for (const auto& package : after.character->itemPackages)
    {
        for (const auto& item : package.items)
        {
            materia += item.itemId == kMateriaId ? item.quantity : 0U;
            catalyst += item.itemId == kCatalystId ? item.quantity : 0U;
            if (item.itemId == kEquipmentId)
            {
                REQUIRE(item.modifiers);
                attached = item.modifiers->materia;
            }
        }
    }
    CHECK(materia == (melded ? 1U : 2U));
    CHECK(catalyst == (noCatalyst ? 0U : (melded ? 1U : 2U)));
    // Materia sheet row 1, grade 2 of the first item tier.
    const auto expected = static_cast<std::uint16_t>(melded ? 0x0201U : (occupied ? 4U : 0U));
    CHECK(attached == std::array<std::uint16_t, 5>{ expected, 0U, 0U, 0U, 0U });
    REQUIRE(row.Cleanup());
}

TEST_CASE("Guildleve progress preserves attempt identity and monotonic aims and the frozen acceptance quote", "[map][character-persistence]")
{
    using namespace bahamut::map;
    auto active = MakeSavedRegionalGuildleve();
    active.SetAttemptState(CharacterRegionalGuildleve::AttemptState::Active);
    active.startTime     = 500;
    active.aimCurrent[0] = 1;
    auto next            = active;
    SECTION("the current objective producer can advance within its frozen target")
    {
        next.aimCurrent[0] = 2;
        ScopedFakeDatabase fake;
        fake.db.enqueueUpdate(0);
        EnqueueRegionalLock(fake.db, active);
        fake.db.enqueueUpdate(1);
        fake.db.enqueueUpdate(0);
        REQUIRE(SaveRegionalGuildleve(0x100, next).Succeeded());
        CHECK(ParamAs<std::uint8_t>(fake.db.calls[2].params[10]) == 2);
    }
    SECTION("regressive progress is refused")
    {
        next.aimCurrent[0] = 0;
    }
    SECTION("stale director attempt is refused")
    {
        next.attemptCount = 2;
    }
    SECTION("runtime cannot replace the acceptance quote")
    {
        next.rewardGil = 999;
    }
    if (next.aimCurrent[0] != 2)
    {
        ScopedFakeDatabase fake;
        fake.db.enqueueUpdate(0);
        EnqueueRegionalLock(fake.db, active);
        fake.db.enqueueUpdate(0);
        const auto rejected = SaveRegionalGuildleve(0x100, next);
        CHECK(rejected.error == CharacterRepositoryError::InvalidRow);
        CHECK(fake.db.calls.size() == 3);
        CHECK(fake.db.calls.back().query == "ROLLBACK");
    }
}

TEST_CASE("Local Guildleve owned attempt hydration retains uint32 identity and uint64 generation", "[map][guildleve][character-persistence]")
{
    Row owned               = MakeLocalGuildleveRow(3, 120005, false, false);
    owned[4]                = std::int64_t{ 4 };
    owned[5]                = std::uint64_t{ 0x100000001ULL };
    owned[6]                = std::int64_t{ 0 };
    owned[7]                = std::int64_t{ 7 };
    const auto         held = MakeLocalGuildleveRow(23, 91001, true, false);
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, WithEmptyInventoryRows({ Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel(kLocalGuildleveColumns, { owned, held }), Sel({}, {}), Sel({}, {}) }));
    const auto result = bahamut::map::LoadCharacterCore(100);
    REQUIRE(result.Succeeded());
    REQUIRE(result.character->localGuildleves.size() == 2);
    const auto& row = result.character->localGuildleves.front();
    CHECK(row.questId == 120005);
    REQUIRE(row.attempt);
    CHECK(row.attempt->variant == 4);
    CHECK(row.attempt->generation == 0x100000001ULL);
    CHECK(row.attempt->state == bahamut::map::CharacterLocalGuildleveAttempt::State::Accepted);
    CHECK(row.attempt->attemptsRemaining == 7);
    CHECK(result.character->localGuildleves.back().slot == 23);
    CHECK_FALSE(result.character->localGuildleves.back().attempt);
}

TEST_CASE("Local Guildleve partial ownership fails hydration without inferring an attempt", "[map][guildleve][character-persistence]")
{
    Row partial = MakeLocalGuildleveRow(0, 120005, false, false);
    partial[4]  = std::int64_t{ 1 };
    ScopedFakeDatabase fake;
    EnqueueCharacterLoadSteps(fake.db, { Sel(kCoreColumns, { MakeCharacterRow() }), Sel(kClassLevelsColumns, { MakeClassLevelsRow() }), Sel(kClassExperienceColumns, { MakeClassExperienceRow() }), Sel(kAppearanceColumns, { MakeAppearanceRow() }), Sel({}, {}), Sel(kChocoboColumns, { MakeChocoboRow() }), Sel(kTimersColumns, { MakeTimersRow() }), Sel(kHotbarColumns, { MakeHotbarRow() }), Sel(kScenarioQuestColumns, { MakeScenarioQuestRow() }), Sel({}, {}), Sel({}, {}), Sel({}, {}), Sel(kLocalGuildleveColumns, { partial }) });
    const auto result = bahamut::map::LoadCharacterCore(100);
    CHECK_FALSE(result.Succeeded());
    CHECK(result.error == bahamut::map::CharacterRepositoryError::InvalidRow);
}

TEST_CASE("Bazaar same-event owner fences two characters and resyncs a lost save reply", "[map][bazaar][database][character-persistence]")
{
    using namespace bahamut::map;
    using namespace bahamut::protocol::game::support;
    const auto mode        = GENERATE(11U, 12U);
    const auto fault       = GENERATE(0U, 1U, 2U, 3U);
    auto       buyerSeed   = MakeCharacter();
    buyerSeed.id           = 0U;
    buyerSeed.name         = "Bazaar Buyer";
    buyerSeed.itemPackages = {
        { kCharacterItemPackageNormal, {} },
        { kCharacterItemPackageBazaar, {} },
        { kCharacterItemPackageCurrencyCrystals, { { 0, 1000001, 1000, 1, std::nullopt, std::nullopt } } }
    };
    auto sellerSeed = buyerSeed;
    sellerSeed.name = "Bazaar Seller";
    CharacterInventoryItem stock{ 0, 10001006, mode == 11U ? 1U : 5U, 1, std::nullopt, CharacterItemDealing{} };
    stock.dealing->dealingMode      = 2;
    stock.dealing->dealingTag       = 0xc9;
    stock.dealing->bazaarMode       = static_cast<std::uint8_t>(mode);
    stock.dealing->dealingAttached2 = 20;
    if (mode == 11U)
    {
        stock.modifiers             = CharacterItemModifiers{};
        stock.modifiers->durability = 12345;
        stock.modifiers->param1     = 101;
    }
    sellerSeed.itemPackages[1].items.push_back(stock);
    sellerSeed.itemPackages[2].items.front().quantity = 200;
    auto buyer                                        = bahamut::test::TestChar::Create(std::move(buyerSeed));
    auto seller                                       = bahamut::test::TestChar::Create(std::move(sellerSeed));
    REQUIRE(buyer.Error().empty());
    REQUIRE(seller.Error().empty());
    const auto        buyerId  = buyer.CharacterId();
    const auto        sellerId = seller.CharacterId();
    FakeMapLuaRuntime lua;
    MapLuaItemEntry   catalog;
    catalog.itemId   = stock.itemId;
    catalog.category = "Normal/Material";
    catalog.maxStack = 99;
    MapLuaItemEntry gil;
    gil.itemId             = 1000001;
    lua.itemDataEntries    = { catalog, gil };
    auto             zones = MakeZoneRegistry();
    SeededMapRuntime runtime(zones, lua);
    REQUIRE(LoginHarnessPlayer(runtime, buyerId));
    REQUIRE(LoginHarnessPlayer(runtime, sellerId));
    static_cast<void>(runtime.DrainPendingSessionSends(buyerId));
    static_cast<void>(runtime.DrainPendingSessionSends(sellerId));
    const auto package = [](const CharacterCore& core, std::uint16_t id) -> const CharacterItemPackage&
    {
        const auto found = std::find_if(core.itemPackages.begin(), core.itemPackages.end(), [&](const auto& row)
                                        {
                                            return row.packageId == id;
                                        });
        REQUIRE(found != core.itemPackages.end());
        return *found;
    };
    const auto                  quantity  = mode == 11U ? 1U : 2U;
    const auto                  listingId = package(*runtime.Sessions().GetSession(sellerId)->character, kCharacterItemPackageBazaar).items.front().serverItemId;
    MapLuaBazaarPurchaseRequest request{ sellerId, 0x71, kCharacterItemPackageBazaar, 0, quantity, quantity * 20U, stock.itemId };
    std::vector<std::uint8_t>   params;
    AppendLuaItemRef(params, sellerId, request.itemRefUnknown, 0, kCharacterItemPackageBazaar);
    AppendLuaInt32(params, static_cast<std::int32_t>(request.quotedTotal));
    AppendLuaNil(params);
    AppendLuaNil(params);
    AppendLuaInt32(params, static_cast<std::int32_t>(sellerId));
    AppendLuaInt32(params, static_cast<std::int32_t>(quantity));
    AppendLuaInt32(params, static_cast<std::int32_t>(stock.itemId));
    AppendLuaEnd(params);
    MapLuaBazaarPurchaseHandler     retained;
    MapLuaBazaarPurchasePreparation issued;
    lua.eventHookScriptPath  = "commands/client/BazaarTradeCommand";
    lua.onBazaarEventStarted = [&](MapSession&)
    {
        REQUIRE(lua.bazaarPurchaseHandler);
        retained         = lua.bazaarPurchaseHandler;
        const auto quote = retained(request);
        REQUIRE(quote.pending);
        CHECK_FALSE(quote.applied);
        if (fault == 3U)
        {
            REQUIRE(bahamut::db::PreparedStmt("UPDATE item_instance_dealing SET dealing_attached2=21 WHERE item_instance_id=?", listingId));
        }
        request.settle = true;
        issued         = retained(request);
    };
    PartyLootRepositoryObservation observer;
    if (fault == 1U)
    {
        observer.failedQuery = std::string(kUpdateServerItemQuantitySql);
    }
    bool reentered       = false;
    observer.beforeQuery = [&](const std::string& query)
    {
        if (fault == 2U && query == kUpdateServerItemQuantitySql)
        {
            observer.loseCommit = true;
        }
        if (query != "COMMIT" || reentered || !runtime.Sessions().GetSession(buyerId)->bazaarPurchaseSaving)
        {
            return;
        }
        reentered = true;
        CHECK_FALSE(runtime.ProcessSessionBegin({ buyerId, true }).Succeeded());
        bahamut::ipc::SessionEnd end;
        end.sessionId                   = sellerId;
        end.worldRegistrationGeneration = runtime.Sessions().GetSession(sellerId)->worldRegistrationGeneration;
        end.destination                 = MakeDestination(0);
        CHECK_FALSE(runtime.ProcessSessionEnd(end).Succeeded());
        CHECK(package(*runtime.Sessions().GetSession(buyerId)->character, kCharacterItemPackageCurrencyCrystals).items.front().quantity == 1000U);
        CHECK(package(*runtime.Sessions().GetSession(sellerId)->character, kCharacterItemPackageCurrencyCrystals).items.front().quantity == 200U);
    };
    {
        bahamut::db::testing::ScopedDatabaseInstall install(&observer);
        const auto                                  packet = BuildEventStartPacket(buyerId, sellerId, kStaticActorIdBase | 24227U, 0, 0, 2, "commandForced", params);
        REQUIRE(packet);
        REQUIRE(ProcessClientPacket(runtime, *packet).Succeeded());
        REQUIRE(retained);
        if (fault == 2U)
        {
            // The live inventories stay unchanged until the saved rows are applied.
            CHECK_FALSE(issued.applied);
            CHECK(issued.error == "purchase_unknown");
            for (const auto id : { buyerId, sellerId })
            {
                CHECK(runtime.Sessions().GetSession(id)->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired);
                CHECK(runtime.DrainPendingSessionSends(id).empty());
            }
            CHECK(package(*runtime.Sessions().GetSession(buyerId)->character, kCharacterItemPackageCurrencyCrystals).items.front().quantity == 1000U);
            CHECK(package(*runtime.Sessions().GetSession(sellerId)->character, kCharacterItemPackageCurrencyCrystals).items.front().quantity == 200U);
            const auto writes = std::count(observer.queries.begin(), observer.queries.end(), std::string(kUpdateServerItemQuantitySql));
            issued            = retained(request);
            CHECK(std::count(observer.queries.begin(), observer.queries.end(), std::string(kUpdateServerItemQuantitySql)) == writes);
            CHECK_FALSE(issued.applied);
        }
        CHECK(issued.applied == (fault == 0U));
        const auto beforeReplay = observer.queries.size();
        CHECK(retained(request).applied == issued.applied);
        CHECK(observer.queries.size() == beforeReplay);
    }
    CHECK_FALSE(runtime.Sessions().GetSession(buyerId)->bazaarPurchaseSaving);
    CHECK_FALSE(runtime.Sessions().GetSession(sellerId)->bazaarPurchaseSaving);
    const bool sold = fault == 0U || fault == 2U;
    CHECK(reentered == sold);
    if (fault == 2U)
    {
        runtime.TickInventoryReload();
        for (const auto id : { buyerId, sellerId })
        {
            CHECK(runtime.Sessions().GetSession(id)->airshipInventoryStatus == AirshipInventoryStatus::Current);
            CHECK_FALSE(runtime.Sessions().GetSession(id)->bazaarListingResync);
        }
    }
    const auto buyerLoaded  = LoadCharacterCore(buyerId);
    const auto sellerLoaded = LoadCharacterCore(sellerId);
    REQUIRE(buyerLoaded.Succeeded());
    REQUIRE(sellerLoaded.Succeeded());
    const auto paid     = sold ? quantity * 20U : 0U;
    const auto currency = [](const CharacterCore& core)
    {
        const auto pack = std::find_if(core.itemPackages.begin(), core.itemPackages.end(), [](const auto& row)
                                       {
                                           return row.packageId == kCharacterItemPackageCurrencyCrystals;
                                       });
        REQUIRE(pack != core.itemPackages.end());
        return pack->items.front().quantity;
    };
    CHECK(currency(*buyerLoaded.character) == 1000U - paid);
    // A field zone takes a tenth from the seller.
    CHECK(currency(*sellerLoaded.character) == 200U + paid - paid / 10U);
    CHECK(currency(*runtime.Sessions().GetSession(buyerId)->character) == 1000U - paid);
    CHECK(currency(*runtime.Sessions().GetSession(sellerId)->character) == 200U + paid - paid / 10U);
    const auto normal = std::find_if(buyerLoaded.character->itemPackages.begin(), buyerLoaded.character->itemPackages.end(), [](const auto& row)
                                     {
                                         return row.packageId == kCharacterItemPackageNormal;
                                     });
    REQUIRE(normal != buyerLoaded.character->itemPackages.end());
    CHECK(normal->items.empty() == !sold);
    if (sold)
    {
        REQUIRE(normal->items.size() == 1);
        CHECK(normal->items.front().quantity == quantity);
        CHECK_FALSE(normal->items.front().dealing);
        buyer.TrackServerItemIdForCleanup(normal->items.front().serverItemId);
        if (mode == 11U)
        {
            CHECK(normal->items.front().serverItemId == listingId);
            REQUIRE(normal->items.front().modifiers);
            CHECK(normal->items.front().modifiers->durability == 12345U);
            CHECK(normal->items.front().modifiers->param1 == 101U);
        }
        CHECK(CountOpcode(runtime.DrainPendingSessionSends(buyerId), bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1);
        CHECK(CountOpcode(runtime.DrainPendingSessionSends(sellerId), bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1);
        CHECK(runtime.DrainPendingSessionSends(buyerId).empty());
        CHECK(runtime.DrainPendingSessionSends(sellerId).empty());
    }
    REQUIRE(buyer.Cleanup());
    REQUIRE(seller.Cleanup());
}

TEST_CASE("Levequest claims advance their own achievement family", "[map][character-persistence]")
{
    using namespace bahamut::map;
    const auto ids = [](const std::vector<AchievementProgressChange>& changes)
    {
        std::vector<std::uint32_t> result;
        for (const auto& change : changes)
        {
            result.push_back(change.achievementId);
        }
        return result;
    };
    CHECK(ids(LevequestAchievementChanges(LevequestKind::Faction, 0)) == std::vector<std::uint32_t>{ 1028, 1029, 1030, 1031 });
    CHECK(ids(LevequestAchievementChanges(LevequestKind::None, 7)) == std::vector<std::uint32_t>{ 401, 402, 403, 404, 405, 406 });
    const auto regional = LevequestAchievementChanges(LevequestKind::Regional, 0);
    REQUIRE(regional.size() == 7);
    CHECK(regional.front().achievementId == 1014);
    CHECK(regional.front().requiredProgress == 10);
    CHECK(regional.back().requiredProgress == 10000);
}

TEST_CASE("Character core loads and saves gear visibility", "[map][character-persistence]")
{
    // The last three core columns are head_hidden, main_hand_hidden and action_queue_enabled.
    for (const bool headHidden : { true, false })
    {
        ScopedFakeDatabase fake;
        auto               steps = MakeCharacterLoadSteps();
        Row&               core  = steps.front().rows.front();
        core[core.size() - 3]    = static_cast<std::int64_t>(headHidden ? 1 : 0);
        core[core.size() - 2]    = static_cast<std::int64_t>(headHidden ? 0 : 1);
        EnqueueCharacterLoadSteps(fake.db, std::move(steps));

        const bahamut::map::CharacterLoadResult loaded = bahamut::map::LoadCharacterCore(100);
        REQUIRE(loaded.Succeeded());
        CHECK(loaded.character->headHidden == headHidden);
        CHECK(loaded.character->mainHandHidden != headHidden);
    }

    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);
    REQUIRE(bahamut::map::SaveGearVisibility(100, true, false).Succeeded());
    REQUIRE(fake.db.calls.size() == 1);
    CHECK(ParamAs<std::int32_t>(fake.db.calls[0].params.at(0)) == 1);
    CHECK(ParamAs<std::int32_t>(fake.db.calls[0].params.at(1)) == 0);
    CHECK(ParamAs<std::uint32_t>(fake.db.calls[0].params.at(2)) == 100);
}

TEST_CASE("Character core loads and saves the action queue setting", "[map][character-persistence]")
{
    CHECK(bahamut::map::CharacterCore{}.actionQueueEnabled);
    for (const bool enabled : { true, false })
    {
        ScopedFakeDatabase fake;
        auto               steps = MakeCharacterLoadSteps();
        Row&               core  = steps.front().rows.front();
        core[core.size() - 1]    = static_cast<std::int64_t>(enabled ? 1 : 0);
        EnqueueCharacterLoadSteps(fake.db, std::move(steps));

        const bahamut::map::CharacterLoadResult loaded = bahamut::map::LoadCharacterCore(100);
        REQUIRE(loaded.Succeeded());
        CHECK(loaded.character->actionQueueEnabled == enabled);
    }

    for (const bool enabled : { true, false })
    {
        ScopedFakeDatabase fake;
        fake.db.enqueueUpdate(1);
        REQUIRE(bahamut::map::SaveActionQueueEnabled(100, enabled).Succeeded());
        REQUIRE(fake.db.calls.size() == 1);
        CHECK(ParamAs<std::int32_t>(fake.db.calls[0].params.at(0)) == (enabled ? 1 : 0));
        CHECK(ParamAs<std::uint32_t>(fake.db.calls[0].params.at(1)) == 100);
    }
}
