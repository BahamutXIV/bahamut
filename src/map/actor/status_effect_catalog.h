#pragma once

#include "actor/status_effect_container.h"
#include "db/database.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <unordered_map>

namespace bahamut::map
{

inline constexpr std::string_view kGetStatusEffectLossTextsSql =
    "SELECT id, silent_on_loss, status_loss_text_id, overwrite, flags FROM status_effects "
    "ORDER BY id";

// Loss presentation for one status_effects row, keyed by the full status id.
struct StatusEffectLossText
{
    bool          silentOnLoss = false;
    std::uint16_t lossTextId   = 0;
};

class StatusEffectCatalog
{
public:
    void Add(
        std::uint32_t        statusId,
        StatusEffectLossText entry,
        AddPolicy            overwrite = AddPolicy::Replace,
        std::uint32_t        flags     = 0U);

    // Accepts either the full id or the id with the 200000 storage base shed.
    [[nodiscard]] std::optional<StatusEffectLossText> FindLossText(
        std::uint32_t statusId) const noexcept;

    // The status_effects.overwrite policy for a same-id reapplication.
    // A status without a row always replaces.
    [[nodiscard]] AddPolicy FindAddPolicy(std::uint32_t statusId) const noexcept;

    // The status_effects.flags word (the Lua statusEffectFlags bits); zero
    // for a status without a row.
    [[nodiscard]] std::uint32_t FindFlags(std::uint32_t statusId) const noexcept;

    [[nodiscard]] std::size_t Size() const noexcept
    {
        return entries_.size();
    }

private:
    struct Entry
    {
        StatusEffectLossText lossText;
        AddPolicy            overwrite = AddPolicy::Replace;
        std::uint32_t        flags     = 0U;
    };

    std::unordered_map<std::uint32_t, Entry> entries_;
};

enum class StatusEffectCatalogError
{
    None,
    QueryFailed,
    InvalidRow
};

struct StatusEffectCatalogResult
{
    StatusEffectCatalogError error = StatusEffectCatalogError::None;
    db::DbStatus             dbStatus;
    StatusEffectCatalog      catalog;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] StatusEffectCatalogResult LoadStatusEffectCatalog();

} // namespace bahamut::map
