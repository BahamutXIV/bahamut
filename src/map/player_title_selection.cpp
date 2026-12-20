#include "player_title_selection.h"

#include "db/database.h"
#include "inventory/item_persistence.h"
#include "player_titles.h"
#include "session_lifecycle.h"

#include <algorithm>
#include <string>
#include <vector>

namespace bahamut::map
{
namespace
{

CharacterSaveResult writeTitle(std::uint32_t characterId, std::optional<std::uint32_t> requested, std::uint32_t& selected, bool& refused)
{
    auto rows = db::PreparedStmt(std::string(kLoadSelectedPlayerTitleSql), characterId);
    if (!rows || !rows->Next() || rows->IsNull("current_title"))
    {
        return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "selected title load failed" }, 0 };
    }
    const auto current = rows->Get<std::uint32_t>("current_title");
    selected           = requested.value_or(current);
    if (selected != 0)
    {
        bool available = false;
        if (FindPlayerTitle(selected) != nullptr)
        {
            auto completions = db::PreparedStmt(std::string(kLoadTitleCompletionsSql), characterId);
            if (!completions)
            {
                return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "title completions load failed" }, 0 };
            }
            std::vector<std::uint32_t> ids;
            while (completions->Next())
            {
                ids.push_back(completions->Get<std::uint32_t>("achievement_id"));
            }
            const auto titles = AvailablePlayerTitles(ids);
            available         = std::find(titles.begin(), titles.end(), static_cast<PlayerTitle>(selected)) != titles.end();
        }
        if (!available)
        {
            refused = requested.has_value();
            // Login normalization ensures a refused request retains an available stored title.
            selected = refused ? current : 0;
        }
    }
    if (selected == current)
    {
        return {};
    }
    return MakeSaveResult(db::PreparedStmt(std::string(kSaveSelectedPlayerTitleSql), selected, characterId),
                          "selected title save failed");
}

PlayerTitleSelectionResult resolveTitle(CharacterCore& character, std::optional<std::uint32_t> requested)
{
    PlayerTitleSelectionResult result;
    std::uint32_t              selected = 0;
    bool                       refused  = false;
    const auto                 saved    = RunCharacterTransaction(character.id, [&]() -> CharacterSaveResult
                                                                  {
                                                   return writeTitle(character.id, requested, selected, refused);
                                                                  });
    result.save                         = saved.save;
    if (saved.outcome != InventorySaveResult::Saved)
    {
        result.status = PlayerTitleSelectionStatus::PersistenceFailed;
        return result;
    }
    result.status       = refused ? PlayerTitleSelectionStatus::Refused : PlayerTitleSelectionStatus::Applied;
    result.currentTitle = selected;
    if (!refused)
    {
        character.currentTitle = selected;
    }
    return result;
}

} // namespace

// Saved owner of title selection, availability validation, persistence and the failure hold.
PlayerTitleSelectionResult SelectPlayerTitle(MapSession& session, std::uint32_t title)
{
    if (!session.character || session.playerTitleSelectionHeld)
    {
        return {};
    }
    session.playerTitleSelectionHeld = true;
    auto result                      = resolveTitle(*session.character, title);
    session.playerTitleSelectionHeld = result.status == PlayerTitleSelectionStatus::PersistenceFailed;
    return result;
}

PlayerTitleSelectionResult RecoverPlayerTitleSelection(MapSession& session)
{
    if (!session.character)
    {
        return {};
    }
    auto result                      = resolveTitle(*session.character, std::nullopt);
    session.playerTitleSelectionHeld = result.status == PlayerTitleSelectionStatus::PersistenceFailed;
    return result;
}

CharacterSaveResult NormalizeLoadedPlayerTitle(CharacterCore& character)
{
    return resolveTitle(character, std::nullopt).save;
}

} // namespace bahamut::map
