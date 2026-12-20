#include "item_use.h"

#include "actor/attribute_medicine.h"
#include "actor/status_effect_container.h"
#include "item_persistence.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"

#include "data/enums/consumable_rules.h"
#include "data/enums/status_effect.h"
#include "db/database.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{

namespace
{

inline constexpr std::uint32_t kProtectStatusId       = static_cast<std::uint32_t>(bahamut::StatusEffect::Protect);
inline constexpr std::uint32_t kProtect2StatusId      = 223239U;
inline constexpr std::uint32_t kShellStatusId         = static_cast<std::uint32_t>(bahamut::StatusEffect::Shell);
inline constexpr std::uint32_t kMedicatedStatusId     = static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated);
inline constexpr std::uint32_t kWarmongerStatusId     = static_cast<std::uint32_t>(bahamut::StatusEffect::Warmonger);
inline constexpr std::uint32_t kSonorousBlastStatusId = static_cast<std::uint32_t>(bahamut::StatusEffect::SonorousBlast);

bool validMedicineDebit(const ResourceMedicineTransaction& transaction)
{
    std::size_t debits = 0;
    for (const auto& change : transaction.changes)
    {
        if (change.packageId != kCharacterItemPackageNormal || change.item.serverItemId == 0U)
        {
            return false;
        }
        if (change.kind == ItemChangeKind::RemoveItem && change.item.quantity == 1U)
        {
            ++debits;
        }
        else if (change.kind == ItemChangeKind::UpdateItemQuantity &&
                 change.expectedQuantity != 0U && change.expectedQuantity == change.item.quantity + 1U)
        {
            ++debits;
        }
        else if (change.kind != ItemChangeKind::UpdateItemSlot)
        {
            return false;
        }
    }
    return debits == 1U;
}

bool sameMedicineStatus(const std::optional<CharacterStatusEffect>& left, const std::optional<CharacterStatusEffect>& right)
{
    if (left.has_value() != right.has_value())
    {
        return false;
    }
    return !left || (left->statusId == right->statusId && left->duration == right->duration &&
                     left->magnitude == right->magnitude && left->tick == right->tick &&
                     left->tier == right->tier && left->extra == right->extra);
}

void medicineAbort(ResourceMedicineRepositoryResult& result, CharacterRepositoryError error)
{
    result.error = error;
    throw TransactionAbort{};
}

bool validSelectedMedicineStatus(const CharacterStatusEffect& row)
{
    if (DecodeAttributeMedicineRow(row).has_value())
    {
        return true;
    }
    for (const auto& rule : kMedicineItemRules)
    {
        if (rule.family == MedicineUseFamily::Enmity && rule.statusId == row.statusId)
        {
            const bool nq = row.duration == rule.durationSeconds && row.magnitude == rule.magnitude;
            const bool hq = row.duration == HqConsumableDuration(rule.durationSeconds) &&
                            row.magnitude == HqConsumableAmount(rule.magnitude, HqConsumableEffectPercent(rule.itemId));
            return (nq || hq) && row.tick == 0U && row.tier == 1U && row.extra == 0U;
        }
    }
    return false;
}

// Reads one chara_status_effects row (status_id,duration,magnitude,tick,tier,extra)
// as unsigned values; callers check the status id and ranges.
std::array<std::uint64_t, 6> readMedicineStatusColumns(db::ResultSet& rows, ResourceMedicineRepositoryResult& result)
{
    constexpr std::array<const char*, 6> names{ "status_id", "duration", "magnitude", "tick", "tier", "extra" };
    std::array<std::uint64_t, 6>         values{};
    for (std::size_t index = 0; index < names.size(); ++index)
    {
        if (rows.IsNull(names[index]))
        {
            medicineAbort(result, CharacterRepositoryError::InvalidRow);
        }
        const auto text   = rows.Get<std::string>(names[index]);
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), values[index]);
        if (text.empty() || parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size())
        {
            medicineAbort(result, CharacterRepositoryError::InvalidRow);
        }
    }
    return values;
}

CharacterStatusEffect medicineStatusFromColumns(const std::array<std::uint64_t, 6>& values)
{
    return CharacterStatusEffect{ static_cast<std::uint32_t>(values[0]), static_cast<std::uint32_t>(values[1]), values[2], static_cast<std::uint32_t>(values[3]), static_cast<std::uint8_t>(values[4]), values[5] };
}

std::optional<CharacterStatusEffect> loadSingleMedicineStatusFenced(std::uint32_t characterId, std::uint32_t statusId, ResourceMedicineRepositoryResult& result);

MedicineStatusRows loadMedicineStatusRowsFenced(std::uint32_t id, ResourceMedicineRepositoryResult& result, const std::optional<std::uint32_t> attributeId = std::nullopt)
{
    if (attributeId && FindAttributeMedicineFamily(*attributeId) == nullptr &&
        *attributeId != kWarmongerStatusId && *attributeId != kSonorousBlastStatusId)
    {
        medicineAbort(result, CharacterRepositoryError::InvalidRow);
    }
    auto rows = attributeId
                    ? db::PreparedStmt("SELECT status_id,duration,magnitude,tick,tier,extra FROM chara_status_effects "
                                       "WHERE character_id=? AND status_id IN (?,?,?) ORDER BY status_id FOR UPDATE",
                                       id,
                                       kProtectStatusId,
                                       kMedicatedStatusId,
                                       *attributeId)
                    : db::PreparedStmt("SELECT status_id,duration,magnitude,tick,tier,extra FROM chara_status_effects "
                                       "WHERE character_id=? AND status_id IN (?,?) ORDER BY status_id FOR UPDATE",
                                       id,
                                       kProtectStatusId,
                                       kMedicatedStatusId);
    if (!rows)
    {
        medicineAbort(result, CharacterRepositoryError::QueryFailed);
    }
    const std::size_t maximumRows = attributeId ? 3U : 2U;
    if (rows->Type() != db::ResultSetType::Select || rows->ColumnCount() != 6U || rows->RowsCount() > maximumRows)
    {
        medicineAbort(result, CharacterRepositoryError::InvalidRow);
    }
    MedicineStatusRows observed;
    std::size_t        count = 0;
    while (rows->Next())
    {
        if (++count > maximumRows)
        {
            medicineAbort(result, CharacterRepositoryError::InvalidRow);
        }
        const auto values = readMedicineStatusColumns(*rows, result);
        if ((values[0] != kProtectStatusId && values[0] != kMedicatedStatusId && (!attributeId || values[0] != *attributeId)) ||
            values[1] > UINT32_MAX || values[3] > UINT32_MAX || values[4] > UINT8_MAX)
        {
            medicineAbort(result, CharacterRepositoryError::InvalidRow);
        }
        auto& selected = values[0] == kProtectStatusId ? observed.protect : values[0] == kMedicatedStatusId ? observed.medicated
                                                                                                            : observed.attribute;
        if (selected)
        {
            medicineAbort(result, CharacterRepositoryError::InvalidRow);
        }
        selected = medicineStatusFromColumns(values);
        if (attributeId && values[0] == *attributeId && !validSelectedMedicineStatus(*selected))
        {
            medicineAbort(result, CharacterRepositoryError::InvalidRow);
        }
    }
    return observed;
}

bool sameMedicineStatusRows(const MedicineStatusRows& left, const MedicineStatusRows& right)
{
    return sameMedicineStatus(left.medicated, right.medicated) && sameMedicineStatus(left.protect, right.protect) &&
           sameMedicineStatus(left.protect2, right.protect2) &&
           sameMedicineStatus(left.attribute, right.attribute);
}

void saveMedicineStatusRow(std::uint32_t id, const CharacterStatusEffect& row, ResourceMedicineRepositoryResult& result)
{
    const auto saved = SaveStatusRowInCurrentTransaction(id, row);
    if (!saved.Succeeded())
    {
        medicineAbort(result, saved.error);
    }
}

bool medicineRawMatches(ResourceMedicineTransaction& transaction, bool post, CharacterRepositoryError& error)
{
    return InventoryRawBeforeMatches(transaction.before.id, post ? transaction.after : transaction.before, post ? transaction.rawAfter : transaction.rawBefore, post ? transaction.rawAfterPrepared : transaction.rawBeforePrepared, {}, error);
}

void prepareMedicineRawAfter(ResourceMedicineTransaction& transaction)
{
    transaction.rawAfter = transaction.rawBefore;
    for (const auto& change : transaction.changes)
    {
        const auto row = std::find_if(transaction.rawAfter.begin(), transaction.rawAfter.end(), [&](const auto& value)
                                      {
                                          return value.item.serverItemId == change.item.serverItemId;
                                      });
        if (row == transaction.rawAfter.end())
        {
            throw TransactionAbort{};
        }
        if (change.kind == ItemChangeKind::RemoveItem)
        {
            transaction.rawAfter.erase(row);
        }
        else if (change.kind == ItemChangeKind::UpdateItemQuantity)
        {
            row->item.quantity = change.item.quantity;
        }
        else if (change.kind == ItemChangeKind::UpdateItemSlot)
        {
            row->slot = change.slot;
        }
        else
        {
            throw TransactionAbort{};
        }
    }
    transaction.rawAfterPrepared = true;
}

constexpr auto kTonicWeaknessId = static_cast<std::uint32_t>(bahamut::StatusEffect::Weakness);
constexpr auto kTonicBrinkId    = static_cast<std::uint32_t>(bahamut::StatusEffect::BrinkOfDeath);

bool sameTonicRecipientRows(const TonicRecipientRows& left, const TonicRecipientRows& right)
{
    return left.characterId == right.characterId && left.hp == right.hp && left.mp == right.mp &&
           left.mainSkill == right.mainSkill && left.actorState == right.actorState &&
           sameMedicineStatus(left.weakness, right.weakness) && sameMedicineStatus(left.brinkOfDeath, right.brinkOfDeath);
}

void lockMedicineParticipants(const ResourceMedicineTransaction& transaction, ResourceMedicineRepositoryResult& result)
{
    std::array<std::uint32_t, 2> ids{ transaction.before.id,
                                      transaction.tonic ? transaction.tonic->after.characterId : transaction.friendlyStatusEffect ? transaction.friendlyStatusEffect->characterId
                                                                                             : transaction.cleanse                ? transaction.cleanse->characterId
                                                                                                                                  : transaction.before.id };
    std::sort(ids.begin(), ids.end());
    for (std::size_t index = 0; index < ids.size(); ++index)
    {
        if (index != 0U && ids[index] == ids[index - 1U])
        {
            continue;
        }
        const auto locked = LockCharacterRow(ids[index]);
        if (locked != CharacterRepositoryError::None)
        {
            medicineAbort(result, locked);
        }
    }
}

TonicRecipientRows loadTonicRecipientFenced(std::uint32_t id, ResourceMedicineRepositoryResult& result)
{
    auto parameters = db::PreparedStmt(
        "SELECT p.hp,p.mp,p.main_skill,c.actor_state FROM chara_parametersave p "
        "INNER JOIN chara c ON c.id=p.character_id WHERE p.character_id=? FOR UPDATE",
        id);
    if (!parameters)
    {
        medicineAbort(result, CharacterRepositoryError::QueryFailed);
    }
    if (parameters->Type() != db::ResultSetType::Select || parameters->ColumnCount() != 4U ||
        parameters->RowsCount() != 1U || !parameters->Next())
    {
        medicineAbort(result, CharacterRepositoryError::InvalidRow);
    }
    constexpr std::array<const char*, 4> names{ "hp", "mp", "main_skill", "actor_state" };
    std::array<std::int64_t, 4>          values{};
    for (std::size_t index = 0; index < names.size(); ++index)
    {
        if (parameters->IsNull(names[index]))
        {
            medicineAbort(result, CharacterRepositoryError::InvalidRow);
        }
        const auto text   = parameters->Get<std::string>(names[index]);
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), values[index]);
        if (text.empty() || parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size())
        {
            medicineAbort(result, CharacterRepositoryError::InvalidRow);
        }
    }
    if (values[0] < INT16_MIN || values[0] > INT16_MAX || values[1] < INT16_MIN || values[1] > INT16_MAX ||
        values[2] < 0 || values[2] > UINT8_MAX || values[3] < 0 || values[3] > UINT16_MAX || parameters->Next())
    {
        medicineAbort(result, CharacterRepositoryError::InvalidRow);
    }
    TonicRecipientRows observed;
    observed.characterId = id;
    observed.hp          = static_cast<std::int16_t>(values[0]);
    observed.mp          = static_cast<std::int16_t>(values[1]);
    observed.mainSkill   = ClassIdFromValue(static_cast<std::uint8_t>(values[2]));
    observed.actorState  = static_cast<std::uint16_t>(values[3]);
    auto statuses        = db::PreparedStmt(
        "SELECT status_id,duration,magnitude,tick,tier,extra FROM chara_status_effects "
        "WHERE character_id=? AND status_id IN (?,?) ORDER BY status_id FOR UPDATE",
        id,
        kTonicWeaknessId,
        kTonicBrinkId);
    if (!statuses)
    {
        medicineAbort(result, CharacterRepositoryError::QueryFailed);
    }
    if (statuses->Type() != db::ResultSetType::Select || statuses->ColumnCount() != 6U || statuses->RowsCount() > 2U)
    {
        medicineAbort(result, CharacterRepositoryError::InvalidRow);
    }
    std::size_t count = 0;
    while (statuses->Next())
    {
        if (++count > 2U)
        {
            medicineAbort(result, CharacterRepositoryError::InvalidRow);
        }
        const auto fields = readMedicineStatusColumns(*statuses, result);
        if ((fields[0] != kTonicWeaknessId && fields[0] != kTonicBrinkId) ||
            fields[1] > UINT32_MAX || fields[3] > UINT32_MAX || fields[4] > UINT8_MAX)
        {
            medicineAbort(result, CharacterRepositoryError::InvalidRow);
        }
        auto& selected = fields[0] == kTonicWeaknessId ? observed.weakness : observed.brinkOfDeath;
        if (selected)
        {
            medicineAbort(result, CharacterRepositoryError::InvalidRow);
        }
        selected = medicineStatusFromColumns(fields);
    }
    return observed;
}

bool validTonicRecipientPost(const ResourceMedicineTransaction& transaction)
{
    if (!transaction.tonic)
    {
        return true;
    }
    const auto& post         = transaction.tonic->after;
    const auto  validPenalty = [](const std::optional<CharacterStatusEffect>& row, std::uint32_t id)
    {
        return !row || (row->statusId == id && row->duration != 0U && row->magnitude == 100U &&
                        row->tick == 0U && row->tier == 0U && row->extra == 0U);
    };
    return !transaction.protect && !transaction.attribute && !transaction.friendlyStatusEffect && post.characterId != 0U &&
           post.characterId != transaction.before.id && post.hp > 0 && post.mp >= 0 &&
           post.actorState == protocol::map::kSetActorStatePassive &&
           validPenalty(post.weakness, kTonicWeaknessId) && validPenalty(post.brinkOfDeath, kTonicBrinkId);
}

// True when the row is the status a Protect-family medicine applies, with the
// NQ or HQ duration and the magnitude its rule carries.
bool isProtectMedicineRow(const CharacterStatusEffect& row, const std::uint32_t statusId)
{
    for (const auto& rule : kMedicineItemRules)
    {
        if (rule.family == MedicineUseFamily::Protect && rule.statusId == statusId)
        {
            return row.statusId == statusId && row.magnitude == rule.magnitude &&
                   (row.duration == rule.durationSeconds || row.duration == HqConsumableDuration(rule.durationSeconds)) &&
                   row.tick == 0U && row.tier == 1U && row.extra == 0U;
        }
    }
    return false;
}

bool validFriendlyProtectPost(const ResourceMedicineTransaction& transaction)
{
    if (!transaction.friendlyStatusEffect)
    {
        return true;
    }
    const auto& recipient = *transaction.friendlyStatusEffect;
    const auto& row       = recipient.after;
    return !transaction.tonic && !transaction.protect && !transaction.attribute && recipient.characterId != 0U &&
           recipient.characterId != transaction.before.id && isProtectMedicineRow(row, kProtectStatusId);
}

// Locks and reads the one row of a status id the caller already checked.
std::optional<CharacterStatusEffect> loadSingleMedicineStatusFenced(
    std::uint32_t characterId, std::uint32_t statusId, ResourceMedicineRepositoryResult& result)
{
    auto rows = db::PreparedStmt(
        "SELECT status_id,duration,magnitude,tick,tier,extra FROM chara_status_effects "
        "WHERE character_id=? AND status_id=? FOR UPDATE",
        characterId,
        statusId);
    if (!rows)
    {
        medicineAbort(result, CharacterRepositoryError::QueryFailed);
    }
    if (rows->Type() != db::ResultSetType::Select || rows->ColumnCount() != 6U || rows->RowsCount() > 1U)
    {
        medicineAbort(result, CharacterRepositoryError::InvalidRow);
    }
    std::optional<CharacterStatusEffect> observed;
    while (rows->Next())
    {
        if (observed)
        {
            medicineAbort(result, CharacterRepositoryError::InvalidRow);
        }
        const auto fields = readMedicineStatusColumns(*rows, result);
        if (fields[0] != statusId || fields[1] > UINT32_MAX || fields[3] > UINT32_MAX || fields[4] > UINT8_MAX)
        {
            medicineAbort(result, CharacterRepositoryError::InvalidRow);
        }
        observed = medicineStatusFromColumns(fields);
    }
    return observed;
}

std::optional<CharacterStatusEffect> loadFriendlyStatusEffectFenced(
    std::uint32_t id, ResourceMedicineRepositoryResult& result, const std::uint32_t statusId = kProtectStatusId)
{
    if (statusId != kProtectStatusId && statusId != kShellStatusId)
    {
        medicineAbort(result, CharacterRepositoryError::InvalidRow);
    }
    return loadSingleMedicineStatusFenced(id, statusId, result);
}

void saveTonicRecipient(const TonicRecipientRows& post, ResourceMedicineRepositoryResult& result)
{
    const auto parameters = MakeSaveResult(db::PreparedStmt(
                                               "UPDATE chara_parametersave SET hp=?,mp=? WHERE character_id=? AND main_skill=?",
                                               post.hp,
                                               post.mp,
                                               post.characterId,
                                               ClassIdValue<std::uint8_t>(post.mainSkill)),
                                           "Tonic recipient parameters failed");
    const auto state      = MakeSaveResult(db::PreparedStmt(
                                               "UPDATE chara SET actor_state=? WHERE id=?", post.actorState, post.characterId),
                                           "Tonic recipient state failed");
    if (!parameters.Succeeded() || !state.Succeeded())
    {
        medicineAbort(result, !parameters.Succeeded() ? parameters.error : state.error);
    }
    const std::array<std::pair<std::uint32_t, const std::optional<CharacterStatusEffect>*>, 2> penalties{
        std::pair{ kTonicWeaknessId, &post.weakness }, std::pair{ kTonicBrinkId, &post.brinkOfDeath }
    };
    for (const auto& [id, row] : penalties)
    {
        if (*row)
        {
            saveMedicineStatusRow(post.characterId, **row, result);
        }
        else
        {
            const auto removed = MakeSaveResult(db::PreparedStmt(
                                                    "DELETE FROM chara_status_effects WHERE character_id=? AND status_id=?", post.characterId, id),
                                                "Tonic absent penalty deletion failed");
            if (!removed.Succeeded())
            {
                medicineAbort(result, removed.error);
            }
        }
    }
    // Existing row presence and all unchanged columns are proved by the complete fenced readback.
    if (!sameTonicRecipientRows(post, loadTonicRecipientFenced(post.characterId, result)))
    {
        medicineAbort(result, CharacterRepositoryError::InvalidRow);
    }
}

bool validHarmfulDebit(const ResourceMedicineTransaction& transaction)
{
    if (transaction.before.id == 0U || transaction.after.id != transaction.before.id ||
        !validMedicineDebit(transaction) || transaction.protect || transaction.attribute || transaction.tonic || transaction.friendlyStatusEffect)
    {
        return false;
    }
    for (const auto& change : transaction.changes)
    {
        const auto* rule = FindMedicineItemRule(change.item.itemId);
        if (change.kind != ItemChangeKind::UpdateItemSlot &&
            (rule == nullptr || rule->family != MedicineUseFamily::Harmful || change.item.quality == 0U))
        {
            return false;
        }
    }
    return true;
}

void writeMedicineDebits(const ResourceMedicineTransaction& transaction, ResourceMedicineRepositoryResult& result)
{
    for (const auto& change : transaction.changes)
    {
        const auto saved = ExecuteItemChangeStatements(transaction.before.id, change);
        if (!saved.Succeeded() || saved.rowsAffected == 0U)
        {
            medicineAbort(result, saved.Succeeded() ? CharacterRepositoryError::InvalidRow : saved.error);
        }
    }
}

// Runs a medicine save in one transaction and maps its outcome onto the
// transaction state. `work` sets `conflict` when the stored before state no longer matches.
ResourceMedicineRepositoryResult runMedicineSave(
    ResourceMedicineTransaction&                                         transaction,
    const std::function<void(ResourceMedicineRepositoryResult&, bool&)>& work)
{
    ResourceMedicineRepositoryResult result;
    transaction.state                   = ResourceMedicineState::Saving;
    bool                       conflict = false;
    InventoryTransactionDetail detail;
    const bool                 committed = RunTransaction([&]
                                                          {
                                              work(result, conflict);
                                                          },
                                                          &detail);
    result.resultCode                    = InventoryResultCode(detail);
    if (!committed && result.error == CharacterRepositoryError::None)
    {
        result.error = CharacterRepositoryError::TransactionFailed;
    }
    transaction.state = conflict                                             ? ResourceMedicineState::Conflict
                        : result.resultCode == InventorySaveResult::Saved    ? ResourceMedicineState::Saved
                        : result.resultCode == InventorySaveResult::NotSaved ? ResourceMedicineState::Refused
                                                                             : ResourceMedicineState::Unknown;
    if (transaction.state == ResourceMedicineState::Saved)
    {
        result.character = transaction.after;
    }
    return result;
}

// Reads the stored outcome of an unknown save. `classify` sets the
// result from the rows or aborts with InvalidRow.
ResourceMedicineRepositoryResult runMedicineRead(
    ResourceMedicineTransaction&                                  transaction,
    const std::function<void(ResourceMedicineRepositoryResult&)>& classify)
{
    ResourceMedicineRepositoryResult result;
    transaction.state = ResourceMedicineState::Saving;
    InventoryTransactionDetail detail;
    const bool                 read = RunTransaction([&]
                                                     {
                                         classify(result);
                                                     },
                                                     &detail);
    // A failed read-only COMMIT ACK proves neither retained outcome.
    if (!read)
    {
        result.resultCode = InventorySaveResult::Unknown;
    }
    transaction.state = result.error == CharacterRepositoryError::InvalidRow ? ResourceMedicineState::Conflict
                        : result.resultCode == InventorySaveResult::Saved    ? ResourceMedicineState::Saved
                        : result.resultCode == InventorySaveResult::NotSaved ? ResourceMedicineState::Refused
                                                                             : ResourceMedicineState::Unknown;
    if (transaction.state == ResourceMedicineState::Saved)
    {
        result.character = transaction.after;
    }
    return result;
}

ResourceMedicineRepositoryResult saveHarmfulInventory(ResourceMedicineTransaction& transaction)
{
    if (transaction.state != ResourceMedicineState::Pending || !validHarmfulDebit(transaction) ||
        transaction.rawBeforePrepared || transaction.rawAfterPrepared)
    {
        return ResourceMedicineRepositoryResult{};
    }
    return runMedicineSave(
        transaction,
        [&](ResourceMedicineRepositoryResult& result, bool& conflict)
        {
            lockMedicineParticipants(transaction, result);
            if (!medicineRawMatches(transaction, false, result.error))
            {
                conflict = true;
                medicineAbort(result, CharacterRepositoryError::InvalidRow);
            }
            prepareMedicineRawAfter(transaction);
            writeMedicineDebits(transaction, result);
            if (!medicineRawMatches(transaction, true, result.error))
            {
                medicineAbort(result, CharacterRepositoryError::InvalidRow);
            }
        });
}

ResourceMedicineRepositoryResult readHarmfulInventoryFenced(ResourceMedicineTransaction& transaction)
{
    if (transaction.state != ResourceMedicineState::Unknown || !validHarmfulDebit(transaction) ||
        !transaction.rawBeforePrepared || !transaction.rawAfterPrepared)
    {
        return ResourceMedicineRepositoryResult{};
    }
    return runMedicineRead(
        transaction,
        [&](ResourceMedicineRepositoryResult& result)
        {
            lockMedicineParticipants(transaction, result);
            const bool post = medicineRawMatches(transaction, true, result.error);
            const bool pre  = post ? false : medicineRawMatches(transaction, false, result.error);
            if (post)
            {
                result.resultCode = InventorySaveResult::Saved;
            }
            else if (pre)
            {
                result.resultCode = InventorySaveResult::NotSaved;
            }
            else
            {
                medicineAbort(result, CharacterRepositoryError::InvalidRow);
            }
        });
}

bool validFriendlyShellDebit(const ResourceMedicineTransaction& transaction)
{
    if (transaction.purpose != ResourceMedicinePurpose::FriendlyShell || transaction.before.id == 0U ||
        transaction.after.id != transaction.before.id || !validMedicineDebit(transaction) ||
        transaction.protect || transaction.attribute || transaction.tonic || !transaction.friendlyStatusEffect)
    {
        return false;
    }
    const auto& recipient = *transaction.friendlyStatusEffect;
    const auto& row       = recipient.after;
    if (recipient.characterId == 0U || !isProtectMedicineRow(row, kShellStatusId))
    {
        return false;
    }
    for (const auto& change : transaction.changes)
    {
        const auto* rule = FindMedicineItemRule(change.item.itemId);
        if (change.kind != ItemChangeKind::UpdateItemSlot &&
            (rule == nullptr || rule->family != MedicineUseFamily::Protect || rule->statusId != kShellStatusId || change.item.quality == 0U))
        {
            return false;
        }
    }
    return true;
}

ResourceMedicineRepositoryResult saveFriendlyShellInventory(ResourceMedicineTransaction& transaction)
{
    if (transaction.state != ResourceMedicineState::Pending || !validFriendlyShellDebit(transaction) ||
        transaction.rawBeforePrepared || transaction.rawAfterPrepared ||
        transaction.friendlyStatusEffect->savedBeforePrepared)
    {
        return ResourceMedicineRepositoryResult{};
    }
    return runMedicineSave(
        transaction,
        [&](ResourceMedicineRepositoryResult& result, bool& conflict)
        {
            lockMedicineParticipants(transaction, result);
            if (!medicineRawMatches(transaction, false, result.error))
            {
                conflict = true;
                medicineAbort(result, CharacterRepositoryError::InvalidRow);
            }
            auto& recipient               = *transaction.friendlyStatusEffect;
            recipient.savedBefore         = loadFriendlyStatusEffectFenced(recipient.characterId, result, kShellStatusId);
            recipient.savedBeforePrepared = true;
            prepareMedicineRawAfter(transaction);
            writeMedicineDebits(transaction, result);
            saveMedicineStatusRow(recipient.characterId, recipient.after, result);
            if (!medicineRawMatches(transaction, true, result.error) ||
                !sameMedicineStatus(recipient.after, loadFriendlyStatusEffectFenced(recipient.characterId, result, kShellStatusId)))
            {
                medicineAbort(result, CharacterRepositoryError::InvalidRow);
            }
        });
}

ResourceMedicineRepositoryResult readFriendlyShellOutcomeFenced(ResourceMedicineTransaction& transaction)
{
    if (transaction.state != ResourceMedicineState::Unknown || !validFriendlyShellDebit(transaction) ||
        !transaction.rawBeforePrepared || !transaction.rawAfterPrepared ||
        !transaction.friendlyStatusEffect->savedBeforePrepared)
    {
        return ResourceMedicineRepositoryResult{};
    }
    return runMedicineRead(
        transaction,
        [&](ResourceMedicineRepositoryResult& result)
        {
            lockMedicineParticipants(transaction, result);
            const bool  post      = medicineRawMatches(transaction, true, result.error);
            const bool  pre       = post ? false : medicineRawMatches(transaction, false, result.error);
            const auto& recipient = *transaction.friendlyStatusEffect;
            const auto  observed  = loadFriendlyStatusEffectFenced(recipient.characterId, result, kShellStatusId);
            if (post && sameMedicineStatus(recipient.after, observed))
            {
                result.resultCode = InventorySaveResult::Saved;
            }
            else if (pre && sameMedicineStatus(recipient.savedBefore, observed))
            {
                result.resultCode = InventorySaveResult::NotSaved;
            }
            else
            {
                medicineAbort(result, CharacterRepositoryError::InvalidRow);
            }
        });
}

bool validCleanseDebit(const ResourceMedicineTransaction& transaction)
{
    if (transaction.purpose != ResourceMedicinePurpose::Cleanse || transaction.before.id == 0U ||
        transaction.after.id != transaction.before.id || !validMedicineDebit(transaction) ||
        transaction.protect || transaction.attribute || transaction.tonic || transaction.friendlyStatusEffect || !transaction.cleanse ||
        transaction.savedStatusBeforePrepared)
    {
        return false;
    }
    const auto& recipient = *transaction.cleanse;
    if (recipient.characterId == 0U || recipient.selected.empty() || recipient.selected.size() > 2U)
    {
        return false;
    }
    const auto debit = std::find_if(transaction.changes.begin(), transaction.changes.end(), [](const auto& change)
                                    {
                                        return change.kind != ItemChangeKind::UpdateItemSlot;
                                    });
    if (debit == transaction.changes.end() || debit->item.quality == 0U)
    {
        return false;
    }
    const auto* rule = FindMedicineItemRule(debit->item.itemId);
    if (rule == nullptr || rule->family != MedicineUseFamily::Cleanse)
    {
        return false;
    }
    const std::array<std::uint32_t, 2> allowed{ rule->statusId, rule->secondaryStatusId };
    for (std::size_t index = 0; index < recipient.selected.size(); ++index)
    {
        const auto& selected = recipient.selected[index];
        if (selected.statusId == 0U ||
            (selected.statusId != allowed[0] && selected.statusId != allowed[1]) ||
            (index != 0U && selected.statusId == recipient.selected[0].statusId) ||
            (selected.savedBefore &&
             (!recipient.savedBeforePrepared || selected.savedBefore->statusId != selected.statusId)))
        {
            return false;
        }
    }
    return true;
}

std::optional<CharacterStatusEffect> loadCleanseStatusFenced(
    std::uint32_t characterId, std::uint32_t statusId, ResourceMedicineRepositoryResult& result)
{
    if (!IsCleanseMedicineStatus(statusId))
    {
        medicineAbort(result, CharacterRepositoryError::InvalidRow);
    }
    return loadSingleMedicineStatusFenced(characterId, statusId, result);
}

ResourceMedicineRepositoryResult saveCleanseInventory(ResourceMedicineTransaction& transaction)
{
    if (transaction.state != ResourceMedicineState::Pending || !validCleanseDebit(transaction) ||
        transaction.rawBeforePrepared || transaction.rawAfterPrepared || transaction.cleanse->savedBeforePrepared)
    {
        return ResourceMedicineRepositoryResult{};
    }
    return runMedicineSave(
        transaction,
        [&](ResourceMedicineRepositoryResult& result, bool& conflict)
        {
            lockMedicineParticipants(transaction, result);
            if (!medicineRawMatches(transaction, false, result.error))
            {
                conflict = true;
                medicineAbort(result, CharacterRepositoryError::InvalidRow);
            }
            auto& recipient = *transaction.cleanse;
            for (auto& selected : recipient.selected)
            {
                selected.savedBefore = loadCleanseStatusFenced(recipient.characterId, selected.statusId, result);
            }
            recipient.savedBeforePrepared = true;
            prepareMedicineRawAfter(transaction);
            writeMedicineDebits(transaction, result);
            for (const auto& selected : recipient.selected)
            {
                const auto removed = MakeSaveResult(db::PreparedStmt(
                                                        "DELETE FROM chara_status_effects WHERE character_id=? AND status_id=?",
                                                        recipient.characterId,
                                                        selected.statusId),
                                                    "Cleanse selected status deletion failed");
                // A selected physical PRE may be absent; zero deleted rows is valid.
                if (!removed.Succeeded())
                {
                    medicineAbort(result, removed.error);
                }
            }
            if (!medicineRawMatches(transaction, true, result.error))
            {
                medicineAbort(result, CharacterRepositoryError::InvalidRow);
            }
            for (const auto& selected : recipient.selected)
            {
                if (loadCleanseStatusFenced(recipient.characterId, selected.statusId, result))
                {
                    medicineAbort(result, CharacterRepositoryError::InvalidRow);
                }
            }
        });
}

ResourceMedicineRepositoryResult readCleanseOutcomeFenced(ResourceMedicineTransaction& transaction)
{
    if (transaction.state != ResourceMedicineState::Unknown || !validCleanseDebit(transaction) ||
        !transaction.rawBeforePrepared || !transaction.rawAfterPrepared || !transaction.cleanse->savedBeforePrepared)
    {
        return ResourceMedicineRepositoryResult{};
    }
    return runMedicineRead(
        transaction,
        [&](ResourceMedicineRepositoryResult& result)
        {
            lockMedicineParticipants(transaction, result);
            const bool  inventoryPost = medicineRawMatches(transaction, true, result.error);
            const bool  inventoryPre  = inventoryPost ? false : medicineRawMatches(transaction, false, result.error);
            const auto& recipient     = *transaction.cleanse;
            bool        rowsPre       = true;
            bool        rowsPost      = true;
            for (const auto& selected : recipient.selected)
            {
                const auto observed = loadCleanseStatusFenced(recipient.characterId, selected.statusId, result);
                rowsPre             = rowsPre && sameMedicineStatus(selected.savedBefore, observed);
                rowsPost            = rowsPost && !observed;
            }
            if (inventoryPost && rowsPost)
            {
                result.resultCode = InventorySaveResult::Saved;
            }
            else if (inventoryPre && rowsPre)
            {
                result.resultCode = InventorySaveResult::NotSaved;
            }
            else
            {
                medicineAbort(result, CharacterRepositoryError::InvalidRow);
            }
        });
}

} // namespace

ResourceMedicineRepositoryResult SaveResourceMedicineInventory(ResourceMedicineTransaction& transaction)
{
    if (transaction.purpose == ResourceMedicinePurpose::Cleanse)
    {
        return saveCleanseInventory(transaction);
    }
    if (transaction.cleanse)
    {
        return ResourceMedicineRepositoryResult{};
    }
    if (transaction.purpose == ResourceMedicinePurpose::FriendlyShell)
    {
        return saveFriendlyShellInventory(transaction);
    }
    if (transaction.purpose != ResourceMedicinePurpose::Medicated)
    {
        return transaction.purpose == ResourceMedicinePurpose::Harmful ? saveHarmfulInventory(transaction) : ResourceMedicineRepositoryResult{};
    }
    if (transaction.state != ResourceMedicineState::Pending || transaction.before.id == 0U ||
        transaction.after.id != transaction.before.id || !validMedicineDebit(transaction) || !validTonicRecipientPost(transaction) ||
        !validFriendlyProtectPost(transaction) || (transaction.friendlyStatusEffect && transaction.friendlyStatusEffect->savedBeforePrepared) ||
        (transaction.tonic && transaction.tonic->savedBefore) ||
        transaction.medicated.statusId != kMedicatedStatusId || transaction.medicated.duration != kMedicatedMarkerSeconds ||
        transaction.medicated.magnitude != 0U || transaction.medicated.tick != 0U ||
        transaction.medicated.tier != 1U || transaction.medicated.extra != 0U ||
        (transaction.protect && !isProtectMedicineRow(*transaction.protect, kProtectStatusId)) ||
        (transaction.attribute && (transaction.protect || !validSelectedMedicineStatus(*transaction.attribute))))
    {
        return ResourceMedicineRepositoryResult{};
    }
    return runMedicineSave(
        transaction,
        [&](ResourceMedicineRepositoryResult& result, bool& conflict)
        {
            lockMedicineParticipants(transaction, result);
            if (!medicineRawMatches(transaction, false, result.error))
            {
                conflict = true;
                medicineAbort(result, CharacterRepositoryError::InvalidRow);
            }
            // Physical rows can outlive live expiry; freeze the selected tuples once under their parent lock.
            transaction.savedStatusBefore = loadMedicineStatusRowsFenced(transaction.before.id, result, transaction.attribute ? std::optional(transaction.attribute->statusId) : std::nullopt);
            if (transaction.protect)
            {
                transaction.savedStatusBefore.protect2 = loadSingleMedicineStatusFenced(transaction.before.id, kProtect2StatusId, result);
            }
            transaction.savedStatusAfter           = transaction.savedStatusBefore;
            transaction.savedStatusAfter.medicated = transaction.medicated;
            if (transaction.protect)
            {
                transaction.savedStatusAfter.protect  = transaction.protect;
                transaction.savedStatusAfter.protect2 = std::nullopt;
            }
            if (transaction.attribute)
            {
                transaction.savedStatusAfter.attribute = transaction.attribute;
            }
            transaction.savedStatusBeforePrepared = true;
            prepareMedicineRawAfter(transaction);
            if (transaction.tonic)
            {
                const auto observed = loadTonicRecipientFenced(transaction.tonic->after.characterId, result);
                if (observed.mainSkill != transaction.tonic->after.mainSkill)
                {
                    conflict = true;
                    medicineAbort(result, CharacterRepositoryError::InvalidRow);
                }
                transaction.tonic->savedBefore = observed;
            }
            if (transaction.friendlyStatusEffect)
            {
                auto& recipient               = *transaction.friendlyStatusEffect;
                recipient.savedBefore         = loadFriendlyStatusEffectFenced(recipient.characterId, result);
                recipient.savedBeforeFamily   = loadSingleMedicineStatusFenced(recipient.characterId, kProtect2StatusId, result);
                recipient.savedBeforePrepared = true;
            }
            writeMedicineDebits(transaction, result);
            saveMedicineStatusRow(transaction.before.id, transaction.medicated, result);
            if (transaction.protect)
            {
                saveMedicineStatusRow(transaction.before.id, *transaction.protect, result);
                const auto family = MakeSaveResult(db::PreparedStmt(
                                                       "DELETE FROM chara_status_effects WHERE character_id=? AND status_id=?", transaction.before.id, kProtect2StatusId),
                                                   "Protect family row deletion failed");
                if (!family.Succeeded())
                {
                    medicineAbort(result, family.error);
                }
            }
            if (transaction.attribute)
            {
                saveMedicineStatusRow(transaction.before.id, *transaction.attribute, result);
            }
            if (transaction.tonic)
            {
                saveTonicRecipient(transaction.tonic->after, result);
            }
            if (transaction.friendlyStatusEffect)
            {
                const auto& recipient = *transaction.friendlyStatusEffect;
                saveMedicineStatusRow(recipient.characterId, recipient.after, result);
                const auto family = MakeSaveResult(db::PreparedStmt(
                                                       "DELETE FROM chara_status_effects WHERE character_id=? AND status_id=?", recipient.characterId, kProtect2StatusId),
                                                   "Protect family row deletion failed");
                if (!family.Succeeded())
                {
                    medicineAbort(result, family.error);
                }
                if (!sameMedicineStatus(recipient.after, loadFriendlyStatusEffectFenced(recipient.characterId, result)) ||
                    loadSingleMedicineStatusFenced(recipient.characterId, kProtect2StatusId, result))
                {
                    medicineAbort(result, CharacterRepositoryError::InvalidRow);
                }
            }
            auto observed = loadMedicineStatusRowsFenced(transaction.before.id, result, transaction.attribute ? std::optional(transaction.attribute->statusId) : std::nullopt);
            if (transaction.protect)
            {
                observed.protect2 = loadSingleMedicineStatusFenced(transaction.before.id, kProtect2StatusId, result);
            }
            if (!medicineRawMatches(transaction, true, result.error) || !sameMedicineStatusRows(transaction.savedStatusAfter, observed))
            {
                medicineAbort(result, CharacterRepositoryError::InvalidRow);
            }
        });
}

ResourceMedicineRepositoryResult ReadResourceMedicineOutcomeFenced(ResourceMedicineTransaction& transaction)
{
    if (transaction.purpose == ResourceMedicinePurpose::Cleanse)
    {
        return readCleanseOutcomeFenced(transaction);
    }
    if (transaction.cleanse)
    {
        return ResourceMedicineRepositoryResult{};
    }
    if (transaction.purpose == ResourceMedicinePurpose::FriendlyShell)
    {
        return readFriendlyShellOutcomeFenced(transaction);
    }
    if (transaction.purpose != ResourceMedicinePurpose::Medicated)
    {
        return transaction.purpose == ResourceMedicinePurpose::Harmful ? readHarmfulInventoryFenced(transaction) : ResourceMedicineRepositoryResult{};
    }
    if (transaction.state != ResourceMedicineState::Unknown || !transaction.rawBeforePrepared ||
        !transaction.rawAfterPrepared || !transaction.savedStatusBeforePrepared || !validTonicRecipientPost(transaction) ||
        !validFriendlyProtectPost(transaction) || (transaction.friendlyStatusEffect && !transaction.friendlyStatusEffect->savedBeforePrepared) ||
        (transaction.tonic && !transaction.tonic->savedBefore) ||
        (transaction.attribute && (transaction.protect || !validSelectedMedicineStatus(*transaction.attribute) ||
                                   !sameMedicineStatus(transaction.attribute, transaction.savedStatusAfter.attribute) ||
                                   (transaction.savedStatusBefore.attribute &&
                                    transaction.savedStatusBefore.attribute->statusId != transaction.attribute->statusId))))
    {
        return ResourceMedicineRepositoryResult{};
    }
    return runMedicineRead(
        transaction,
        [&](ResourceMedicineRepositoryResult& result)
        {
            lockMedicineParticipants(transaction, result);
            const bool inventoryPost = medicineRawMatches(transaction, true, result.error);
            const bool inventoryPre  = inventoryPost ? false : medicineRawMatches(transaction, false, result.error);
            auto       observed      = loadMedicineStatusRowsFenced(transaction.before.id, result, transaction.attribute ? std::optional(transaction.attribute->statusId) : std::nullopt);
            if (transaction.protect)
            {
                observed.protect2 = loadSingleMedicineStatusFenced(transaction.before.id, kProtect2StatusId, result);
            }
            bool recipientPost = true;
            bool recipientPre  = true;
            if (transaction.tonic)
            {
                const auto recipient = loadTonicRecipientFenced(transaction.tonic->after.characterId, result);
                recipientPost        = sameTonicRecipientRows(transaction.tonic->after, recipient);
                recipientPre         = sameTonicRecipientRows(*transaction.tonic->savedBefore, recipient);
            }
            if (transaction.friendlyStatusEffect)
            {
                const auto& retained  = *transaction.friendlyStatusEffect;
                const auto  recipient = loadFriendlyStatusEffectFenced(retained.characterId, result);
                const auto  family    = loadSingleMedicineStatusFenced(retained.characterId, kProtect2StatusId, result);
                recipientPost         = sameMedicineStatus(retained.after, recipient) && !family;
                recipientPre          = sameMedicineStatus(retained.savedBefore, recipient) && sameMedicineStatus(retained.savedBeforeFamily, family);
            }
            if (inventoryPost && recipientPost && sameMedicineStatusRows(transaction.savedStatusAfter, observed))
            {
                result.resultCode = InventorySaveResult::Saved;
            }
            else if (inventoryPre && recipientPre && sameMedicineStatusRows(transaction.savedStatusBefore, observed))
            {
                result.resultCode = InventorySaveResult::NotSaved;
            }
            else
            {
                medicineAbort(result, CharacterRepositoryError::InvalidRow);
            }
        });
}

AttributeMedicineExpiryResult SaveAttributeMedicineExpiry(
    AttributeMedicineExpiryTransaction& transaction, const std::uint64_t nowMillis)
{
    AttributeMedicineExpiryResult result;
    if (transaction.state != AttributeMedicineExpiryState::Pending || transaction.characterId == 0U ||
        !DecodeAttributeMedicineRow(transaction.before) || nowMillis < transaction.before.extra)
    {
        return result;
    }
    transaction.state = AttributeMedicineExpiryState::Saving;
    ResourceMedicineRepositoryResult work;
    InventoryTransactionDetail       detail;
    const bool                       committed = RunTransaction([&]
                                                                {
                                              const auto locked = LockCharacterRow(transaction.characterId);
                                              if (locked != CharacterRepositoryError::None)
                                              {
                                                  medicineAbort(work, locked);
                                              }
                                              const auto observed = loadMedicineStatusRowsFenced(transaction.characterId, work, transaction.before.statusId).attribute;
                                              if (!observed)
                                              {
                                                  return;
                                              }
                                              if (!sameMedicineStatus(observed, transaction.before))
                                              {
                                                  medicineAbort(work, CharacterRepositoryError::InvalidRow);
                                              }
                                              const auto& row     = transaction.before;
                                              const auto  removed = MakeSaveResult(db::PreparedStmt(
                                                                                       "DELETE FROM chara_status_effects WHERE character_id=? AND status_id=? "
                                                                                       "AND duration=? AND magnitude=? AND tick=? AND tier=? AND extra=?",
                                                                                       transaction.characterId,
                                                                                       row.statusId,
                                                                                       row.duration,
                                                                                       row.magnitude,
                                                                                       row.tick,
                                                                                       row.tier,
                                                                                       row.extra),
                                                                                   "attribute medicine expiry failed");
                                              if (!removed.Succeeded() || removed.rowsAffected != 1U)
                                              {
                                                  medicineAbort(work, removed.Succeeded() ? CharacterRepositoryError::InvalidRow : removed.error);
                                              }
                                              if (loadMedicineStatusRowsFenced(transaction.characterId, work, row.statusId).attribute)
                                              {
                                                  medicineAbort(work, CharacterRepositoryError::InvalidRow);
                                              }
                                                                },
                                                                &detail);
    result.resultCode                          = InventoryResultCode(detail);
    result.error                               = work.error;
    if (!committed && result.error == CharacterRepositoryError::None)
    {
        result.error = CharacterRepositoryError::TransactionFailed;
    }
    transaction.state = result.error == CharacterRepositoryError::InvalidRow ? AttributeMedicineExpiryState::Conflict
                        : result.resultCode == InventorySaveResult::Saved    ? AttributeMedicineExpiryState::Removed
                        : result.resultCode == InventorySaveResult::NotSaved ? AttributeMedicineExpiryState::Pending
                                                                             : AttributeMedicineExpiryState::Unknown;
    return result;
}

AttributeMedicineExpiryResult ReadAttributeMedicineExpiryOutcome(AttributeMedicineExpiryTransaction& transaction)
{
    AttributeMedicineExpiryResult result;
    if (transaction.state != AttributeMedicineExpiryState::Unknown || transaction.characterId == 0U ||
        !DecodeAttributeMedicineRow(transaction.before))
    {
        return result;
    }
    transaction.state = AttributeMedicineExpiryState::Saving;
    ResourceMedicineRepositoryResult work;
    InventoryTransactionDetail       detail;
    const bool                       read = RunTransaction([&]
                                                           {
                                         const auto locked = LockCharacterRow(transaction.characterId);
                                         if (locked != CharacterRepositoryError::None)
                                         {
                                             medicineAbort(work, locked);
                                         }
                                         const auto observed = loadMedicineStatusRowsFenced(transaction.characterId, work, transaction.before.statusId).attribute;
                                         if (!observed)
                                         {
                                             result.resultCode = InventorySaveResult::Saved;
                                         }
                                         else if (sameMedicineStatus(observed, transaction.before))
                                         {
                                             result.resultCode = InventorySaveResult::NotSaved;
                                         }
                                         else
                                         {
                                             medicineAbort(work, CharacterRepositoryError::InvalidRow);
                                         }
                                                           },
                                                           &detail);
    result.error                          = work.error;
    if (!read)
    {
        result.resultCode = InventorySaveResult::Unknown;
    }
    transaction.state = result.error == CharacterRepositoryError::InvalidRow ? AttributeMedicineExpiryState::Conflict
                        : result.resultCode == InventorySaveResult::Saved    ? AttributeMedicineExpiryState::Removed
                        : result.resultCode == InventorySaveResult::NotSaved ? AttributeMedicineExpiryState::Pending
                                                                             : AttributeMedicineExpiryState::Unknown;
    return result;
}

} // namespace bahamut::map
