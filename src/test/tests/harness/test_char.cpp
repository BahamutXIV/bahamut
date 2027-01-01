#include "harness/test_char.h"

#include "db/database.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <exception>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace bahamut::test
{
namespace
{

constexpr std::uint32_t kFixtureIdentityBase = 0x70000000U;

std::atomic<std::uint32_t> gNextFixtureIdentity{ kFixtureIdentityBase };

std::uint32_t NextFixtureIdentity()
{
    const auto identity = gNextFixtureIdentity.fetch_add(1, std::memory_order_relaxed);
    if (identity < kFixtureIdentityBase)
    {
        throw std::runtime_error("database character fixture identity namespace exhausted");
    }
    return identity;
}

template <typename... Args>
bool ExecuteQuery(std::string_view query, Args&&... args)
{
    return bahamut::db::PreparedStmt(std::string(query), std::forward<Args>(args)...) != nullptr;
}

std::uint32_t AppearanceSize(const bahamut::map::CharacterCore& character)
{
    return character.appearance.GetId(bahamut::map::CharacterAppearanceSlot::Size);
}

std::uint32_t AppearanceColor(const bahamut::map::CharacterCore& character, std::uint8_t shift)
{
    return (character.appearance.GetId(bahamut::map::CharacterAppearanceSlot::ColorInfo) >> shift) & 0x3FFU;
}

std::uint32_t AppearanceFace(const bahamut::map::CharacterCore& character, std::uint8_t shift, std::uint32_t mask)
{
    return (character.appearance.GetId(bahamut::map::CharacterAppearanceSlot::FaceInfo) >> shift) & mask;
}

std::uint32_t AppearanceHair(const bahamut::map::CharacterCore& character, std::uint8_t shift, std::uint32_t mask)
{
    return (character.appearance.GetId(bahamut::map::CharacterAppearanceSlot::HighlightHair) >> shift) & mask;
}

template <typename T>
bool FitsSignedSmall(T value)
{
    return static_cast<std::uint64_t>(value) <=
           static_cast<std::uint64_t>(std::numeric_limits<std::int16_t>::max());
}

} // namespace

TestChar TestChar::Create(bahamut::map::CharacterCore character)
{
    const bool automatic = character.id == 0U;
    for (;;)
    {
        if (automatic)
        {
            character.id = NextFixtureIdentity();
        }
        TestChar fixture(std::move(character));
        if (fixture.Seed())
        {
            return fixture;
        }
        if (!automatic || !fixture.existingIdentity_)
        {
            throw std::runtime_error(std::string(fixture.Error()));
        }
        // A failed process can retain an older fixture. Never reuse or delete it.
        character = std::move(fixture.character_);
    }
}

TestChar::TestChar(bahamut::map::CharacterCore character)
: character_(std::move(character))
, characterId_(character_.id)
, userId_(NextFixtureIdentity())
, serverId_(NextFixtureIdentity())
{
}

TestChar::TestChar(TestChar&& other) noexcept
: character_(std::move(other.character_))
, characterId_(other.characterId_)
, userId_(other.userId_)
, serverId_(other.serverId_)
, seeded_(other.seeded_)
, error_(std::move(other.error_))
, insertedServerItemIds_(std::move(other.insertedServerItemIds_))
{
    other.characterId_ = 0;
    other.userId_      = 0;
    other.serverId_    = 0;
    other.seeded_      = false;
}

TestChar& TestChar::operator=(TestChar&& other) noexcept
{
    if (this != &other)
    {
        static_cast<void>(Cleanup());
        character_             = std::move(other.character_);
        characterId_           = other.characterId_;
        userId_                = other.userId_;
        serverId_              = other.serverId_;
        seeded_                = other.seeded_;
        error_                 = std::move(other.error_);
        insertedServerItemIds_ = std::move(other.insertedServerItemIds_);
        other.characterId_     = 0;
        other.userId_          = 0;
        other.serverId_        = 0;
        other.seeded_          = false;
    }
    return *this;
}

TestChar::~TestChar()
{
    static_cast<void>(Cleanup());
}

std::string_view TestChar::Error() const noexcept
{
    return error_;
}

std::uint32_t TestChar::CharacterId() const noexcept
{
    return characterId_;
}

const bahamut::map::CharacterCore& TestChar::Character() const noexcept
{
    return character_;
}

bool TestChar::SetError(std::string message) noexcept
{
    error_ = std::move(message);
    return false;
}

bool TestChar::Validate() noexcept
{
    if (characterId_ == 0)
    {
        return SetError("database character fixture requires a non-zero character id");
    }
    if (character_.name.empty() || character_.name.size() > 32)
    {
        return SetError("database character fixture requires a character name of 1-32 bytes");
    }
    if (character_.currentZoneId > std::numeric_limits<std::uint16_t>::max() ||
        character_.destinationZoneId > std::numeric_limits<std::uint16_t>::max())
    {
        return SetError("database character fixture zone ids exceed the schema range");
    }
    if (bahamut::ClassIdValue(character_.currentJob) > std::numeric_limits<std::uint8_t>::max())
    {
        return SetError("database character fixture current job exceeds the schema range");
    }
    if (character_.parameters.mainSkill == bahamut::kNoClassId ||
        !character_.classLevels.GetLevelForClassId(character_.parameters.mainSkill).has_value())
    {
        return SetError("database character fixture requires a known active class");
    }
    if (character_.tribe == 0 || character_.tribe > 15)
    {
        return SetError("database character fixture requires a known tribe");
    }
    if (!FitsSignedSmall(character_.parameters.hp) || !FitsSignedSmall(character_.parameters.mp))
    {
        return SetError("database character fixture hp and mp must fit signed smallint");
    }
    if (character_.restBonus > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max()))
    {
        return SetError("database character fixture rest bonus exceeds the schema range");
    }
    return true;
}

bool TestChar::HasExistingRows() noexcept
{
    try
    {
        std::unique_ptr<bahamut::db::ResultSet> rows = bahamut::db::PreparedStmt(
            "SELECT id FROM chara WHERE id = ? OR (server_id = ? AND name = ?)",
            characterId_,
            serverId_,
            character_.name);
        if (rows == nullptr)
        {
            return SetError("database character fixture could not check for an existing character");
        }
        if (rows->Next())
        {
            existingIdentity_ = true;
            std::cerr << "database character fixture conflict: requested_id=" << characterId_
                      << ", server_id=" << serverId_ << ", name=" << character_.name
                      << ", existing_id=" << rows->Get<std::uint32_t>("id") << '\n';
            return SetError("database character fixture id or name already exists");
        }

        static constexpr std::array<std::string_view, 35> kCharacterTables = { { "world_admission_credentials",
                                                                                 "chara_parametersave",
                                                                                 "chara_class_levels",
                                                                                 "chara_class_exp",
                                                                                 "chara_custom_attributes",
                                                                                 "chara_appearance",
                                                                                 "chara_status_effects",
                                                                                 "chara_chocobo",
                                                                                 "chara_companion",
                                                                                 "chara_timers",
                                                                                 "chara_hotbar",
                                                                                 "chara_quest_scenario",
                                                                                 "chara_quest_completed",
                                                                                 "chara_aetherytes",
                                                                                 "chara_commands",
                                                                                 "chara_quest_guildleve_local",
                                                                                 "chara_quest_guildleve_local_crafts",
                                                                                 "chara_quest_guildleve_local_appraisals",
                                                                                 "chara_quest_guildleve_local_terminals",
                                                                                 "chara_quest_guildleve_regional",
                                                                                 "chara_npc_linkshells",
                                                                                 "chara_vars",
                                                                                 "chara_jail",
                                                                                 "chara_inventory",
                                                                                 "chara_inventory_equipment",
                                                                                 "chara_achievements",
                                                                                 "chara_linkshells",
                                                                                 "chara_friend_list",
                                                                                 "chara_blacklist",
                                                                                 "chara_quest_guildleve_history",
                                                                                 "chara_guildleve_allowance",
                                                                                 "chara_guildleve_offer",
                                                                                 "chara_guildleve_offer_cycle",
                                                                                 "chara_faction_credits",
                                                                                 "chara_retainers" } };
        for (std::string_view table : kCharacterTables)
        {
            const std::string query =
                "SELECT 1 FROM " + std::string(table) + " WHERE character_id = ? LIMIT 1";
            std::unique_ptr<bahamut::db::ResultSet> childRows =
                bahamut::db::PreparedStmt(query, characterId_);
            if (childRows == nullptr)
            {
                return SetError("database character fixture could not check child rows");
            }
            if (childRows->Next())
            {
                existingIdentity_ = true;
                return SetError("database character fixture character id has existing child rows");
            }
        }
        return true;
    }
    catch (const std::exception& exception)
    {
        return SetError(std::string("database character fixture existence check failed: ") + exception.what());
    }
    catch (...)
    {
        return SetError("database character fixture existence check failed");
    }
}

bool TestChar::InsertCore() noexcept
{
    static constexpr std::string_view kInsertCoreSql =
        "INSERT INTO chara ("
        "id, account_id, slot, server_id, name, state, play_time, anima, anima_recovery_time, "
        "position_x, position_y, position_z, rotation, actor_state, current_zone_id, "
        "current_private_area, current_private_area_type, destination_zone_id, destination_spawn_type, "
        "guardian, birth_day, birth_month, initial_town, tribe, gc_current, gc_limsa_rank, "
        "gc_gridania_rank, gc_uldah_rank, current_title, current_job, rest_bonus, rest_bonus_checkpoint, "
        "achievement_points, homepoint, homepoint_inn, gm_level, content_return_zone_id, content_return_x, "
        "content_return_y, content_return_z, content_return_rotation) VALUES ("
        "?, ?, 0, ?, ?, 2, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, "
        "NULLIF(?, 0), IF(? = 0, NULL, ?), IF(? = 0, NULL, ?), IF(? = 0, NULL, ?), IF(? = 0, NULL, ?))";

    const bahamut::map::CharacterContentReturn returnPoint =
        character_.contentReturn.value_or(bahamut::map::CharacterContentReturn{});
    if (!ExecuteQuery(
            kInsertCoreSql,
            characterId_,
            userId_,
            serverId_,
            character_.name,
            character_.playTime,
            character_.anima,
            character_.animaRecoveryTime,
            character_.position.x,
            character_.position.y,
            character_.position.z,
            character_.position.rotation,
            character_.actorState,
            character_.currentZoneId,
            character_.currentPrivateArea.value_or(std::string{}),
            character_.currentPrivateAreaType,
            character_.destinationZoneId,
            character_.destinationSpawnType,
            character_.guardian,
            character_.birthDay,
            character_.birthMonth,
            character_.initialTown,
            character_.tribe,
            character_.gcCurrent,
            character_.gcRankLimsa,
            character_.gcRankGridania,
            character_.gcRankUldah,
            character_.currentTitle,
            bahamut::ClassIdValue<std::uint8_t>(character_.currentJob),
            static_cast<std::int32_t>(character_.restBonus),
            character_.restBonusCheckpoint,
            character_.achievementPoints,
            character_.homepoint,
            character_.homepointInn,
            character_.gmLevel,
            returnPoint.zoneId,
            returnPoint.zoneId,
            returnPoint.position.x,
            returnPoint.zoneId,
            returnPoint.position.y,
            returnPoint.zoneId,
            returnPoint.position.z,
            returnPoint.zoneId,
            returnPoint.position.rotation))
    {
        return SetError("database character fixture could not insert chara row");
    }
    seeded_ = true;
    return true;
}

bool TestChar::InsertClassRows() noexcept
{
    static constexpr std::string_view kInsertLevelsSql =
        "INSERT INTO chara_class_levels (character_id, pug, gla, mrd, arc, lnc, thm, cnj, crp, bsm, arm, gsm, ltw, wvr, alc, cul, min, btn, fsh) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";
    static constexpr std::string_view kInsertExperienceSql =
        "INSERT INTO chara_class_exp (character_id, pug, gla, mrd, arc, lnc, thm, cnj, crp, bsm, arm, gsm, ltw, wvr, alc, cul, min, btn, fsh) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";

    if (!ExecuteQuery(
            kInsertLevelsSql,
            characterId_,
            character_.classLevels.pug,
            character_.classLevels.gla,
            character_.classLevels.mrd,
            character_.classLevels.arc,
            character_.classLevels.lnc,
            character_.classLevels.thm,
            character_.classLevels.cnj,
            character_.classLevels.crp,
            character_.classLevels.bsm,
            character_.classLevels.arm,
            character_.classLevels.gsm,
            character_.classLevels.ltw,
            character_.classLevels.wvr,
            character_.classLevels.alc,
            character_.classLevels.cul,
            character_.classLevels.min,
            character_.classLevels.btn,
            character_.classLevels.fsh))
    {
        return SetError("database character fixture could not insert class levels");
    }
    if (!ExecuteQuery(
            kInsertExperienceSql,
            characterId_,
            character_.classExperience.pug,
            character_.classExperience.gla,
            character_.classExperience.mrd,
            character_.classExperience.arc,
            character_.classExperience.lnc,
            character_.classExperience.thm,
            character_.classExperience.cnj,
            character_.classExperience.crp,
            character_.classExperience.bsm,
            character_.classExperience.arm,
            character_.classExperience.gsm,
            character_.classExperience.ltw,
            character_.classExperience.wvr,
            character_.classExperience.alc,
            character_.classExperience.cul,
            character_.classExperience.min,
            character_.classExperience.btn,
            character_.classExperience.fsh))
    {
        return SetError("database character fixture could not insert class experience");
    }
    return true;
}

bool TestChar::InsertAttributeAllocation() noexcept
{
    if (!ExecuteQuery(
            "INSERT INTO chara_custom_attributes (character_id, class_id, strength_spent, vitality_spent, dexterity_spent, intelligence_spent, mind_spent, piety_spent) VALUES (?, ?, ?, ?, ?, ?, ?, ?)",
            characterId_,
            bahamut::ClassIdValue<std::uint8_t>(character_.parameters.mainSkill),
            character_.attributeAllocation.strength,
            character_.attributeAllocation.vitality,
            character_.attributeAllocation.dexterity,
            character_.attributeAllocation.intelligence,
            character_.attributeAllocation.mind,
            character_.attributeAllocation.piety))
    {
        return SetError("database character fixture could not insert attribute allocation");
    }
    if (!ExecuteQuery(
            "INSERT INTO chara_parametersave (character_id, hp, mp, main_skill) VALUES (?, ?, ?, ?)",
            characterId_,
            static_cast<std::int16_t>(character_.parameters.hp),
            static_cast<std::int16_t>(character_.parameters.mp),
            bahamut::ClassIdValue<std::uint8_t>(character_.parameters.mainSkill)))
    {
        return SetError("database character fixture could not insert parameter row");
    }
    return true;
}

bool TestChar::InsertAppearance() noexcept
{
    if (!ExecuteQuery(
            "INSERT INTO chara_appearance (character_id, base_id, size, voice, skin_color, hair_style, hair_color, hair_highlight_color, hair_variation, eye_color, face_type, face_eyebrows, face_eye_shape, face_iris_size, face_nose, face_mouth, face_features, ears, characteristics, characteristics_color, main_hand, off_hand, head, body, hands, legs, feet, waist, neck, left_index, right_index, left_finger, right_finger, left_ear, right_ear) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
            characterId_,
            character_.appearance.baseId,
            AppearanceSize(character_),
            (character_.appearance.GetId(bahamut::map::CharacterAppearanceSlot::Voice)),
            AppearanceColor(character_, 0),
            AppearanceHair(character_, 10, 0x3FFFFFU),
            AppearanceColor(character_, 10),
            AppearanceHair(character_, 0, 0x1FU),
            AppearanceHair(character_, 5, 0x1FU),
            AppearanceColor(character_, 20),
            AppearanceFace(character_, 8, 0x3FU),
            AppearanceFace(character_, 27, 0x7U),
            AppearanceFace(character_, 23, 0x7U),
            AppearanceFace(character_, 26, 0x1U),
            AppearanceFace(character_, 20, 0x7U),
            AppearanceFace(character_, 16, 0x3U),
            AppearanceFace(character_, 18, 0x3U),
            AppearanceFace(character_, 14, 0x3U),
            AppearanceFace(character_, 0, 0x1FU),
            AppearanceFace(character_, 5, 0x7U),
            character_.appearance.GetId(bahamut::map::CharacterAppearanceSlot::MainHand),
            character_.appearance.GetId(bahamut::map::CharacterAppearanceSlot::OffHand),
            character_.appearance.GetId(bahamut::map::CharacterAppearanceSlot::HeadGear),
            character_.appearance.GetId(bahamut::map::CharacterAppearanceSlot::BodyGear),
            character_.appearance.GetId(bahamut::map::CharacterAppearanceSlot::HandsGear),
            character_.appearance.GetId(bahamut::map::CharacterAppearanceSlot::LegsGear),
            character_.appearance.GetId(bahamut::map::CharacterAppearanceSlot::FeetGear),
            character_.appearance.GetId(bahamut::map::CharacterAppearanceSlot::WaistGear),
            character_.appearance.GetId(bahamut::map::CharacterAppearanceSlot::NeckGear),
            character_.appearance.GetId(bahamut::map::CharacterAppearanceSlot::LeftWrist),
            character_.appearance.GetId(bahamut::map::CharacterAppearanceSlot::RightWrist),
            character_.appearance.GetId(bahamut::map::CharacterAppearanceSlot::LeftRingFinger),
            character_.appearance.GetId(bahamut::map::CharacterAppearanceSlot::RightRingFinger),
            character_.appearance.GetId(bahamut::map::CharacterAppearanceSlot::LeftEar),
            character_.appearance.GetId(bahamut::map::CharacterAppearanceSlot::RightEar)))
    {
        return SetError("database character fixture could not insert appearance row");
    }
    return true;
}

bool TestChar::InsertStateRows() noexcept
{
    for (const bahamut::map::CharacterStatusEffect& effect : character_.statusEffects)
    {
        if (!ExecuteQuery(
                "INSERT INTO chara_status_effects (character_id, status_id, magnitude, duration, tick, tier, extra) VALUES (?, ?, ?, ?, ?, ?, ?)",
                characterId_,
                effect.statusId,
                effect.magnitude,
                effect.duration,
                effect.tick,
                effect.tier,
                effect.extra))
        {
            return SetError("database character fixture could not insert status effect");
        }
    }

    const bahamut::map::CharacterChocobo& chocobo = character_.chocobo;
    const bool                            hasChocoboState =
        chocobo.hasChocobo || chocobo.hasGoobbue || chocobo.chocoboAppearance.has_value() ||
        !chocobo.chocoboName.empty();
    if (hasChocoboState)
    {
        if (chocobo.chocoboAppearance.has_value())
        {
            if (!ExecuteQuery(
                    "INSERT INTO chara_chocobo (character_id, has_chocobo, has_goobbue, chocobo_appearance, chocobo_name) VALUES (?, ?, ?, ?, ?)",
                    characterId_,
                    chocobo.hasChocobo,
                    chocobo.hasGoobbue,
                    *chocobo.chocoboAppearance,
                    chocobo.chocoboName))
            {
                return SetError("database character fixture could not insert chocobo state");
            }
        }
        else if (!ExecuteQuery(
                     "INSERT INTO chara_chocobo (character_id, has_chocobo, has_goobbue, chocobo_name) VALUES (?, ?, ?, ?)",
                     characterId_,
                     chocobo.hasChocobo,
                     chocobo.hasGoobbue,
                     chocobo.chocoboName))
        {
            return SetError("database character fixture could not insert chocobo state");
        }
    }

    if (std::any_of(
            character_.timers.values.begin(),
            character_.timers.values.end(),
            [](std::uint32_t value)
            {
                return value != 0;
            }))
    {
        if (!ExecuteQuery(
                "INSERT INTO chara_timers (character_id, thousand_maws, dzemael_darkhold, bowl_of_embers_hard, bowl_of_embers, thornmarch, aurum_vale, cutters_cry, battle_aleport, battle_hyrstmill, battle_golden_bazaar, howling_eye_hard, howling_eye, castrum_novum, bowl_of_embers_extreme, rivenroad, rivenroad_hard, behests, company_behests, return_timer, skirmish) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
                characterId_,
                character_.timers.values[0],
                character_.timers.values[1],
                character_.timers.values[2],
                character_.timers.values[3],
                character_.timers.values[4],
                character_.timers.values[5],
                character_.timers.values[6],
                character_.timers.values[7],
                character_.timers.values[8],
                character_.timers.values[9],
                character_.timers.values[10],
                character_.timers.values[11],
                character_.timers.values[12],
                character_.timers.values[13],
                character_.timers.values[14],
                character_.timers.values[15],
                character_.timers.values[16],
                character_.timers.values[17],
                character_.timers.values[18],
                character_.timers.values[19]))
        {
            return SetError("database character fixture could not insert timers");
        }
    }

    const bahamut::map::CharacterHotbar& hotbar = character_.hotbar;
    if (!hotbar.entries.empty())
    {
        const bahamut::ClassId classId =
            hotbar.classId == bahamut::kNoClassId ? character_.parameters.mainSkill : hotbar.classId;
        for (const bahamut::map::CharacterHotbarEntry& entry : hotbar.entries)
        {
            if (!ExecuteQuery(
                    "INSERT INTO chara_hotbar (character_id, class_id, hotbar_slot, command_id, recast_time) VALUES (?, ?, ?, ?, ?)",
                    characterId_,
                    bahamut::ClassIdValue<std::uint8_t>(classId),
                    entry.hotbarSlot,
                    entry.commandId,
                    entry.recastTime))
            {
                return SetError("database character fixture could not insert hotbar row");
            }
        }
    }

    for (const bahamut::map::CharacterScenarioQuest& quest : character_.scenarioQuests)
    {
        if (!ExecuteQuery(
                "INSERT INTO chara_quest_scenario (character_id, slot, quest_id, current_phase, quest_data, quest_flags, current_counter_0, current_counter_1, current_counter_2, current_counter_3, npc_ls_from, npc_ls_msg_step) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
                characterId_,
                quest.slot,
                quest.questId,
                quest.currentPhase,
                quest.questData,
                quest.questFlags,
                quest.counters[0],
                quest.counters[1],
                quest.counters[2],
                quest.counters[3],
                quest.npcLsFrom,
                quest.npcLsMsgStep))
        {
            return SetError("database character fixture could not insert scenario quest");
        }
    }

    for (const std::uint32_t questId : character_.completedQuests)
    {
        if (!ExecuteQuery(
                "INSERT INTO chara_quest_completed (character_id, quest_id) VALUES (?, ?)",
                characterId_,
                questId))
        {
            return SetError("database character fixture could not insert completed quest");
        }
    }

    for (const std::uint32_t aetheryteId : character_.unlockedAetherytes)
    {
        if (!ExecuteQuery(
                "INSERT INTO chara_aetherytes (character_id, aetheryte_id) VALUES (?, ?)",
                characterId_,
                aetheryteId))
        {
            return SetError("database character fixture could not insert aetheryte");
        }
    }

    for (const std::uint32_t commandId : character_.acquiredCommands)
    {
        if (!ExecuteQuery(
                "INSERT INTO chara_commands (character_id, command_id) VALUES (?, ?)",
                characterId_,
                commandId))
        {
            return SetError("database character fixture could not insert acquired command");
        }
    }

    for (const bahamut::map::CharacterLocalGuildleve& guildleve : character_.localGuildleves)
    {
        if (!ExecuteQuery(
                "INSERT INTO chara_quest_guildleve_local (character_id, slot, quest_id, quest_data, abandoned, completed) VALUES (?, ?, ?, ?, ?, ?)",
                characterId_,
                guildleve.slot,
                guildleve.questId,
                std::string("{}"),
                guildleve.abandoned,
                guildleve.completed))
        {
            return SetError("database character fixture could not insert local guildleve");
        }
    }

    for (const bahamut::map::CharacterRegionalGuildleve& guildleve : character_.regionalGuildleves)
    {
        if (!ExecuteQuery(
                "INSERT INTO chara_quest_guildleve_regional (character_id, slot, guildleve_id, abandoned, completed, attempt_state, attempt_count, difficulty, start_time, completion_time, aim_num1, aim_num2, aim_num3, aim_num4, aim_num_now1, aim_num_now2, aim_num_now3, aim_num_now4, reward_claimed, reward_gil, reward_exp, history_bonus, clear_seconds, exp_paid) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
                characterId_,
                guildleve.slot,
                guildleve.guildleveId,
                guildleve.state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Completed || guildleve.state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Failed,
                guildleve.state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Active || guildleve.state == bahamut::map::CharacterRegionalGuildleve::AttemptState::Completed,
                static_cast<std::uint8_t>(guildleve.state),
                guildleve.attemptCount,
                guildleve.difficulty,
                guildleve.startTime,
                guildleve.completionTime,
                guildleve.aimTargets[0],
                guildleve.aimTargets[1],
                guildleve.aimTargets[2],
                guildleve.aimTargets[3],
                guildleve.aimCurrent[0],
                guildleve.aimCurrent[1],
                guildleve.aimCurrent[2],
                guildleve.aimCurrent[3],
                guildleve.rewardClaimed,
                guildleve.rewardGil,
                guildleve.rewardExp,
                guildleve.historyBonus,
                guildleve.clearSeconds,
                guildleve.expPaid))
        {
            return SetError("database character fixture could not insert regional guildleve");
        }
    }

    for (const bahamut::map::CharacterNpcLinkshell& linkshell : character_.npcLinkshells)
    {
        if (!ExecuteQuery(
                "INSERT INTO chara_npc_linkshells (character_id, npc_linkshell_id, is_calling, is_extra) VALUES (?, ?, ?, ?)",
                characterId_,
                linkshell.npcLinkshellId,
                linkshell.isCalling,
                linkshell.isExtra))
        {
            return SetError("database character fixture could not insert npc linkshell");
        }
    }

    for (const bahamut::map::CharacterVar& var : character_.vars)
    {
        if (!ExecuteQuery(
                "INSERT INTO chara_vars (character_id, name, value, expiry) VALUES (?, ?, ?, ?)",
                characterId_,
                var.name,
                var.value,
                var.expiry))
        {
            return SetError("database character fixture could not insert character variable");
        }
    }

    if (character_.jailOrigin.has_value())
    {
        const bahamut::map::CharacterJailOrigin& jail = *character_.jailOrigin;
        if (!ExecuteQuery(
                "INSERT INTO chara_jail (character_id, zone_id, position_x, position_y, position_z, rotation, spawn_type, private_area, private_area_type) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)",
                characterId_,
                jail.zoneId,
                jail.position.x,
                jail.position.y,
                jail.position.z,
                jail.position.rotation,
                jail.spawnType,
                jail.privateArea.value_or(std::string{}),
                jail.privateAreaType))
        {
            return SetError("database character fixture could not insert jail origin");
        }
    }

    const bahamut::map::CharacterCompanion& companion = character_.companion;
    if (!ExecuteQuery(
            "INSERT INTO chara_companion (character_id, skin, personality, coordinate, nickname) VALUES (?, ?, ?, ?, ?)",
            characterId_,
            companion.skin,
            companion.personality,
            companion.coordinate,
            companion.nickname))
    {
        return SetError("database character fixture could not insert companion state");
    }

    return true;
}

bool TestChar::InsertInventoryRows() noexcept
{
    std::unordered_map<std::uint64_t, std::uint64_t> itemIdMap;
    std::unordered_set<std::uint64_t>                fixtureItemIds;
    const std::uint64_t                              itemIdBase =
        static_cast<std::uint64_t>(characterId_) << 32;
    std::uint64_t nextItemId = itemIdBase + 1;

    auto itemIdExists = [this](std::uint64_t itemId, bool& exists) -> bool
    {
        std::unique_ptr<bahamut::db::ResultSet> rows = bahamut::db::PreparedStmt(
            "SELECT id FROM item_instances WHERE id = ?", itemId);
        if (rows == nullptr)
        {
            return SetError("database character fixture could not check server item id");
        }
        exists = rows->Next();
        return true;
    };

    for (const bahamut::map::CharacterItemPackage& package : character_.itemPackages)
    {
        for (const bahamut::map::CharacterInventoryItem& item : package.items)
        {
            if (item.serverItemId != 0 && !fixtureItemIds.insert(item.serverItemId).second)
            {
                return SetError("database character fixture found duplicate server item id");
            }
        }
    }

    for (bahamut::map::CharacterItemPackage& package : character_.itemPackages)
    {
        for (bahamut::map::CharacterInventoryItem& item : package.items)
        {
            const std::uint64_t suppliedItemId = item.serverItemId;
            bool                idExists       = false;
            if (suppliedItemId != 0 && !itemIdExists(suppliedItemId, idExists))
            {
                return false;
            }
            if (suppliedItemId == 0 || idExists)
            {
                do
                {
                    item.serverItemId = nextItemId++;
                    if (!itemIdExists(item.serverItemId, idExists))
                    {
                        return false;
                    }
                } while (idExists || fixtureItemIds.contains(item.serverItemId));
                fixtureItemIds.insert(item.serverItemId);
            }
            if (suppliedItemId != 0)
            {
                itemIdMap.emplace(suppliedItemId, item.serverItemId);
            }
        }
    }
    for (bahamut::map::CharacterEquipmentEntry& entry : character_.activeEquipment.entries)
    {
        if (entry.serverItemId == 0)
        {
            continue;
        }
        const auto remapped = itemIdMap.find(entry.serverItemId);
        if (remapped != itemIdMap.end())
        {
            entry.serverItemId = remapped->second;
        }
    }

    auto insertServerItem = [this](bahamut::map::CharacterInventoryItem& item) -> bool
    {
        if (item.serverItemId == 0)
        {
            return SetError("database character fixture requires non-zero server item ids");
        }
        if (!ExecuteQuery(
                "INSERT INTO item_instances (id, item_id, quantity, quality) VALUES (?, ?, ?, ?)",
                item.serverItemId,
                item.itemId,
                item.quantity,
                item.quality))
        {
            return SetError("database character fixture could not insert server item");
        }
        insertedServerItemIds_.push_back(item.serverItemId);

        if (item.modifiers.has_value())
        {
            const bahamut::map::CharacterItemModifiers& modifiers = *item.modifiers;
            if (!ExecuteQuery(
                    "INSERT INTO item_instance_modifiers (item_instance_id, durability, main_quality, sub_quality1, sub_quality2, sub_quality3, param1, param2, param3, spiritbind, materia1, materia2, materia3, materia4, materia5) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
                    item.serverItemId,
                    modifiers.durability,
                    modifiers.mainQuality,
                    modifiers.subQuality[0],
                    modifiers.subQuality[1],
                    modifiers.subQuality[2],
                    modifiers.param1,
                    modifiers.param2,
                    modifiers.param3,
                    modifiers.spiritbind,
                    modifiers.materia[0],
                    modifiers.materia[1],
                    modifiers.materia[2],
                    modifiers.materia[3],
                    modifiers.materia[4]))
            {
                return SetError("database character fixture could not insert item modifiers");
            }
        }
        if (item.dealing.has_value())
        {
            const bahamut::map::CharacterItemDealing& dealing = *item.dealing;
            if (!ExecuteQuery(
                    "INSERT INTO item_instance_dealing (item_instance_id, dealing_value, dealing_mode, dealing_attached1, dealing_attached2, dealing_attached3, dealing_tag, bazaar_mode) VALUES (?, ?, ?, ?, ?, ?, ?, ?)",
                    item.serverItemId,
                    dealing.dealingValue,
                    dealing.dealingMode,
                    dealing.dealingAttached1,
                    dealing.dealingAttached2,
                    dealing.dealingAttached3,
                    dealing.dealingTag,
                    dealing.bazaarMode))
            {
                return SetError("database character fixture could not insert item dealing state");
            }
        }
        return true;
    };

    for (bahamut::map::CharacterItemPackage& package : character_.itemPackages)
    {
        for (std::size_t slot = 0; slot < package.items.size(); ++slot)
        {
            bahamut::map::CharacterInventoryItem& item = package.items[slot];
            if (!insertServerItem(item) ||
                !ExecuteQuery(
                    "INSERT INTO chara_inventory (character_id, item_instance_id, item_package, slot) VALUES (?, ?, ?, ?)",
                    characterId_,
                    item.serverItemId,
                    package.packageId,
                    static_cast<std::uint16_t>(slot)))
            {
                if (error_.empty())
                {
                    SetError("database character fixture could not insert inventory row");
                }
                return false;
            }
        }
    }

    const bahamut::map::CharacterItemPackage* normalPackage = nullptr;
    for (const bahamut::map::CharacterItemPackage& package : character_.itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            normalPackage = &package;
            break;
        }
    }
    for (bahamut::map::CharacterEquipmentEntry& entry : character_.activeEquipment.entries)
    {
        if (entry.serverItemId == 0 && entry.normalItemIndex.has_value() && normalPackage != nullptr &&
            *entry.normalItemIndex < normalPackage->items.size())
        {
            entry.serverItemId = normalPackage->items[*entry.normalItemIndex].serverItemId;
        }
        if (!ExecuteQuery(
                "INSERT INTO chara_inventory_equipment (character_id, class_id, equip_slot, item_instance_id) VALUES (?, ?, ?, ?)",
                characterId_,
                bahamut::ClassIdValue<std::uint16_t>(character_.activeEquipment.classId),
                entry.equipSlot,
                entry.serverItemId))
        {
            return SetError("database character fixture could not insert equipment row");
        }
    }
    return true;
}

bool TestChar::Seed() noexcept
{
    try
    {
        if (!Validate() || !HasExistingRows() || !InsertCore() || !InsertClassRows() ||
            !InsertAttributeAllocation() || !InsertAppearance() || !InsertStateRows() ||
            !InsertInventoryRows())
        {
            std::string failure = error_;
            if (seeded_)
            {
                static_cast<void>(Cleanup());
            }
            error_ = std::move(failure);
            return false;
        }
        return true;
    }
    catch (const std::exception& exception)
    {
        SetError(std::string("database character fixture seed failed: ") + exception.what());
    }
    catch (...)
    {
        SetError("database character fixture seed failed");
    }

    std::string failure = error_;
    if (seeded_)
    {
        static_cast<void>(Cleanup());
    }
    error_ = std::move(failure);
    return false;
}

void TestChar::TrackServerItemIdForCleanup(const std::uint64_t serverItemId)
{
    if (serverItemId != 0)
    {
        insertedServerItemIds_.push_back(serverItemId);
    }
}

bool TestChar::Cleanup() noexcept
{
    if (!seeded_)
    {
        return true;
    }

    try
    {
        std::vector<std::uint64_t>              serverItemIds;
        std::unique_ptr<bahamut::db::ResultSet> inventory = bahamut::db::PreparedStmt(
            "SELECT item_instance_id FROM chara_inventory WHERE character_id = ?", characterId_);
        if (inventory == nullptr)
        {
            SetError("database character fixture could not enumerate inventory for cleanup");
            return false;
        }
        while (inventory->Next())
        {
            serverItemIds.push_back(inventory->Get<std::uint64_t>("item_instance_id"));
        }
        auto receipts = bahamut::db::PreparedStmt(
            "SELECT item_instance_id FROM chara_quest_guildleve_item_acquisition WHERE character_id=? AND item_instance_id IS NOT NULL", characterId_);
        if (!receipts)
        {
            SetError("database character fixture could not enumerate Guildleve outputs for cleanup");
            return false;
        }
        while (receipts->Next())
        {
            serverItemIds.push_back(receipts->Get<std::uint64_t>("item_instance_id"));
        }
        auto gathers = bahamut::db::PreparedStmt(
            "SELECT item_instance_id FROM chara_quest_guildleve_gather_action WHERE character_id=? AND item_instance_id IS NOT NULL", characterId_);
        if (!gathers)
        {
            SetError("database character fixture could not enumerate Fieldcraft outputs for cleanup");
            return false;
        }
        while (gathers->Next())
        {
            serverItemIds.push_back(gathers->Get<std::uint64_t>("item_instance_id"));
        }
        serverItemIds.insert(
            serverItemIds.end(),
            insertedServerItemIds_.begin(),
            insertedServerItemIds_.end());
        std::sort(serverItemIds.begin(), serverItemIds.end());
        serverItemIds.erase(
            std::unique(serverItemIds.begin(), serverItemIds.end()),
            serverItemIds.end());

        static constexpr std::array<std::string_view, 37> kChildDeletes = { { "DELETE FROM world_admission_credentials WHERE character_id = ?",
                                                                              "DELETE FROM chara_retainers WHERE character_id = ?",
                                                                              "DELETE FROM chara_linkshells WHERE character_id = ?",
                                                                              "DELETE FROM chara_friend_list WHERE character_id = ?",
                                                                              "DELETE FROM chara_blacklist WHERE character_id = ?",
                                                                              "DELETE FROM chara_achievements WHERE character_id = ?",
                                                                              "DELETE FROM chara_quest_guildleve_history WHERE character_id = ?",
                                                                              "DELETE FROM chara_quest_guildleve_item_acquisition WHERE character_id = ?",
                                                                              "DELETE FROM chara_quest_guildleve_gather_action WHERE character_id = ?",
                                                                              "DELETE FROM chara_guildleve_offer WHERE character_id = ?",
                                                                              "DELETE FROM chara_guildleve_offer_cycle WHERE character_id = ?",
                                                                              "DELETE FROM chara_guildleve_allowance WHERE character_id = ?",
                                                                              "DELETE FROM chara_faction_credits WHERE character_id = ?",
                                                                              "DELETE FROM chara_jail WHERE character_id = ?",
                                                                              "DELETE FROM chara_inventory_equipment WHERE character_id = ?",
                                                                              "DELETE FROM chara_inventory WHERE character_id = ?",
                                                                              "DELETE FROM chara_npc_linkshells WHERE character_id = ?",
                                                                              "DELETE FROM chara_quest_guildleve_regional WHERE character_id = ?",
                                                                              "DELETE FROM chara_quest_guildleve_evidence WHERE character_id = ?",
                                                                              "DELETE FROM chara_quest_guildleve_local_crafts WHERE character_id = ?",
                                                                              "DELETE FROM chara_quest_guildleve_local_appraisals WHERE character_id = ?",
                                                                              "DELETE FROM chara_quest_guildleve_local_terminals WHERE character_id = ?",
                                                                              "DELETE FROM chara_quest_guildleve_local WHERE character_id = ?",
                                                                              "DELETE FROM chara_quest_scenario WHERE character_id = ?",
                                                                              "DELETE FROM chara_quest_completed WHERE character_id = ?",
                                                                              "DELETE FROM chara_aetherytes WHERE character_id = ?",
                                                                              "DELETE FROM chara_commands WHERE character_id = ?",
                                                                              "DELETE FROM chara_vars WHERE character_id = ?",
                                                                              "DELETE FROM chara_hotbar WHERE character_id = ?",
                                                                              "DELETE FROM chara_timers WHERE character_id = ?",
                                                                              "DELETE FROM chara_chocobo WHERE character_id = ?",
                                                                              "DELETE FROM chara_companion WHERE character_id = ?",
                                                                              "DELETE FROM chara_status_effects WHERE character_id = ?",
                                                                              "DELETE FROM chara_appearance WHERE character_id = ?",
                                                                              "DELETE FROM chara_armoire WHERE character_id = ?",
                                                                              "DELETE FROM chara_custom_attributes WHERE character_id = ?",
                                                                              "DELETE FROM chara_class_exp WHERE character_id = ?" } };
        for (std::string_view query : kChildDeletes)
        {
            if (!ExecuteQuery(query, characterId_))
            {
                SetError("database character fixture cleanup failed");
                return false;
            }
        }

        for (std::uint64_t serverItemId : serverItemIds)
        {
            if (!ExecuteQuery("DELETE FROM item_instance_dealing WHERE item_instance_id = ?", serverItemId) ||
                !ExecuteQuery("DELETE FROM item_instance_modifiers WHERE item_instance_id = ?", serverItemId) ||
                !ExecuteQuery("DELETE FROM item_instances WHERE id = ?", serverItemId))
            {
                SetError("database character fixture server item cleanup failed");
                return false;
            }
        }

        if (!ExecuteQuery("DELETE FROM chara_class_levels WHERE character_id = ?", characterId_) ||
            !ExecuteQuery("DELETE FROM chara_parametersave WHERE character_id = ?", characterId_) ||
            !ExecuteQuery("DELETE FROM chara WHERE id = ?", characterId_))
        {
            SetError("database character fixture core cleanup failed");
            return false;
        }

        seeded_ = false;
        error_.clear();
        insertedServerItemIds_.clear();
        return true;
    }
    catch (const std::exception& exception)
    {
        SetError(std::string("database character fixture cleanup failed: ") + exception.what());
    }
    catch (...)
    {
        SetError("database character fixture cleanup failed");
    }
    return false;
}

} // namespace bahamut::test
