#include "actor/status_effect_catalog.h"

#include "actor/character_state.h"

#include <memory>
#include <string>

namespace bahamut::map
{

void StatusEffectCatalog::Add(
    const std::uint32_t        statusId,
    const StatusEffectLossText entry,
    const AddPolicy            overwrite,
    const std::uint32_t        flags)
{
    if (statusId == 0U)
    {
        return;
    }
    entries_[statusId] = Entry{ entry, overwrite, flags };
}

std::optional<StatusEffectLossText> StatusEffectCatalog::FindLossText(
    const std::uint32_t statusId) const noexcept
{
    const std::uint32_t fullId = statusId < kCharacterStatusEffectIdBase
                                     ? statusId + kCharacterStatusEffectIdBase
                                     : statusId;
    const auto          found  = entries_.find(fullId);
    if (found == entries_.end())
    {
        return std::nullopt;
    }
    return found->second.lossText;
}

AddPolicy StatusEffectCatalog::FindAddPolicy(const std::uint32_t statusId) const noexcept
{
    const std::uint32_t fullId = statusId < kCharacterStatusEffectIdBase
                                     ? statusId + kCharacterStatusEffectIdBase
                                     : statusId;
    const auto          found  = entries_.find(fullId);
    return found == entries_.end() ? AddPolicy::Replace : found->second.overwrite;
}

std::uint32_t StatusEffectCatalog::FindFlags(const std::uint32_t statusId) const noexcept
{
    const std::uint32_t fullId = statusId < kCharacterStatusEffectIdBase
                                     ? statusId + kCharacterStatusEffectIdBase
                                     : statusId;
    const auto          found  = entries_.find(fullId);
    return found == entries_.end() ? 0U : found->second.flags;
}

bool StatusEffectCatalogResult::Succeeded() const
{
    return error == StatusEffectCatalogError::None && dbStatus.Succeeded();
}

StatusEffectCatalogResult LoadStatusEffectCatalog()
{
    std::unique_ptr<db::ResultSet> rset =
        db::PreparedStmt(std::string(kGetStatusEffectLossTextsSql));
    if (rset == nullptr)
    {
        return { StatusEffectCatalogError::QueryFailed,
                 { db::DbError::QueryFailed, "status_effects query failed" },
                 {} };
    }

    if (rset->ColumnCount() < 4U)
    {
        return { StatusEffectCatalogError::InvalidRow,
                 { db::DbError::QueryFailed,
                   "status_effects query returned an invalid row" },
                 {} };
    }

    StatusEffectCatalogResult result;
    while (rset->Next())
    {
        if (rset->IsNull("id") || rset->IsNull("status_loss_text_id"))
        {
            return { StatusEffectCatalogError::InvalidRow,
                     { db::DbError::QueryFailed,
                       "status_effects query returned a null key" },
                     {} };
        }
        StatusEffectLossText entry;
        entry.silentOnLoss =
            !rset->IsNull("silent_on_loss") && rset->Get<std::uint32_t>("silent_on_loss") != 0U;
        entry.lossTextId =
            static_cast<std::uint16_t>(rset->Get<std::uint32_t>("status_loss_text_id"));
        const AddPolicy     overwrite = rset->IsNull("overwrite")
                                            ? AddPolicy::Replace
                                            : AddPolicyFromOverwrite(rset->Get<std::uint32_t>("overwrite"));
        const std::uint32_t flags     = rset->ColumnCount() < 5U || rset->IsNull("flags")
                                            ? 0U
                                            : rset->Get<std::uint32_t>("flags");
        result.catalog.Add(rset->Get<std::uint32_t>("id"), entry, overwrite, flags);
    }
    return result;
}

} // namespace bahamut::map
