#include "battle_action_reader.h"

#include <stdexcept>
#include <string>

namespace bahamut::map
{
namespace
{

std::uint32_t readUInt32OrZero(const db::ResultSet& rset, const std::string& key)
{
    return rset.IsNull(key) ? 0U : rset.Get<std::uint32_t>(key);
}

float readFloatOrZero(const db::ResultSet& rset, const std::string& key)
{
    return rset.IsNull(key) ? 0.0F : rset.Get<float>(key);
}

} // namespace

std::vector<BattleActionRow> ReadBattleActionRows(
    std::string_view family, ActionOwner owner, BattleCommandType type)
{
    const std::string query =
        "SELECT id, class_job, level, tp_cost, recast_time, cast_time, cast_type, "
        "battle_animation, animation_duration, num_hits, position_bonus, "
        "aoe_type, aoe_range, aoe_min_range, aoe_cone_angle, aoe_rotate_angle, aoe_target, "
        "command_type, action_type, action_property, base_potency, mp_cost, `range`, min_range, best_range, range_height, range_width, is_ranged, "
        "status_id, status_duration, main_target, valid_target, status_chance, accuracy_mod, "
        "combo_id1, combo_id2, combo_step, proc_requirement "
        "FROM actions WHERE family = ? ORDER BY id";
    auto rset = db::PreparedStmt(query, std::string(family));
    if (!rset || rset->ColumnCount() < 38)
    {
        throw std::runtime_error(std::string(family) + " definition query failed");
    }
    std::vector<BattleActionRow> rows;
    while (rset->Next())
    {
        if (rset->IsNull("id") || rset->IsNull("class_job") || rset->IsNull("level"))
        {
            throw std::runtime_error(std::string(family) + " has an incomplete identity");
        }
        BattleActionRow row;
        row.id                  = rset->Get<std::uint32_t>("id");
        const auto classId      = rset->Get<std::uint32_t>("class_job");
        const auto level        = rset->Get<std::uint32_t>("level");
        const auto rawType      = readUInt32OrZero(*rset, "command_type");
        const auto expectedType = type == BattleCommandType::Ability ? 3U : type == BattleCommandType::Magic ? 4U
                                                                                                             : 2U;
        if (FindActionOwner(row.id) != owner || classId > 255 || level > 255 || rawType != expectedType)
        {
            throw std::runtime_error(std::string(family) + " has an invalid definition " + std::to_string(row.id));
        }
        row.classId              = static_cast<std::uint8_t>(classId);
        row.level                = static_cast<std::uint16_t>(level);
        auto& spec               = row.battle;
        spec.commandType         = type;
        spec.tpCost              = static_cast<std::uint16_t>(readUInt32OrZero(*rset, "tp_cost"));
        spec.recastSeconds       = readUInt32OrZero(*rset, "recast_time");
        spec.castTimeMs          = readUInt32OrZero(*rset, "cast_time");
        spec.castType            = static_cast<std::uint8_t>(readUInt32OrZero(*rset, "cast_type"));
        spec.animationDurationMs = readUInt32OrZero(*rset, "animation_duration") * 1000U;
        spec.animationId         = readUInt32OrZero(*rset, "battle_animation");
        spec.numHits             = static_cast<std::uint16_t>(readUInt32OrZero(*rset, "num_hits"));
        spec.positionBonus       = static_cast<std::uint8_t>(readUInt32OrZero(*rset, "position_bonus"));
        spec.aoeType             = static_cast<std::uint8_t>(readUInt32OrZero(*rset, "aoe_type"));
        spec.aoeRange            = readUInt32OrZero(*rset, "aoe_range");
        spec.aoeMinRange         = readFloatOrZero(*rset, "aoe_min_range");
        spec.aoeConeAngle        = readFloatOrZero(*rset, "aoe_cone_angle");
        spec.aoeRotateAngle      = readFloatOrZero(*rset, "aoe_rotate_angle");
        spec.aoeTarget           = static_cast<std::uint8_t>(readUInt32OrZero(*rset, "aoe_target"));
        spec.basePotency         = static_cast<std::uint16_t>(readUInt32OrZero(*rset, "base_potency"));
        spec.mpCost              = static_cast<std::uint16_t>(readUInt32OrZero(*rset, "mp_cost"));
        spec.range               = readUInt32OrZero(*rset, "range");
        spec.minRange            = readUInt32OrZero(*rset, "min_range");
        spec.bestRange           = readUInt32OrZero(*rset, "best_range");
        spec.rangeHeight         = readUInt32OrZero(*rset, "range_height");
        spec.rangeWidth          = readUInt32OrZero(*rset, "range_width");
        spec.isRanged            = readUInt32OrZero(*rset, "is_ranged") != 0U;
        spec.statusId            = readUInt32OrZero(*rset, "status_id");
        spec.statusDuration      = readUInt32OrZero(*rset, "status_duration");
        spec.mainTarget          = static_cast<std::uint16_t>(readUInt32OrZero(*rset, "main_target"));
        spec.validTarget         = static_cast<std::uint16_t>(readUInt32OrZero(*rset, "valid_target"));
        spec.statusChance        = readFloatOrZero(*rset, "status_chance");
        spec.accuracyModifier    = readFloatOrZero(*rset, "accuracy_mod");
        spec.comboId1            = readUInt32OrZero(*rset, "combo_id1");
        spec.comboId2            = readUInt32OrZero(*rset, "combo_id2");
        spec.comboStep           = static_cast<std::uint8_t>(readUInt32OrZero(*rset, "combo_step"));
        spec.actionType          = static_cast<std::uint8_t>(readUInt32OrZero(*rset, "action_type"));
        spec.actionProperty      = static_cast<std::uint8_t>(readUInt32OrZero(*rset, "action_property"));
        spec.procRequirement     = static_cast<std::uint8_t>(readUInt32OrZero(*rset, "proc_requirement"));
        rows.push_back(std::move(row));
    }
    return rows;
}

} // namespace bahamut::map
