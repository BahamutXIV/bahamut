#include "synthesis_persistence.h"

#include "inventory/item_persistence.h"
#include "session_lifecycle.h"

#include "db/database.h"

#include <cstdint>

namespace bahamut::map
{

CharacterLoadResult LoadSynthesisCharacterFenced(std::uint32_t characterId)
{
    CharacterLoadResult        result;
    InventoryTransactionDetail detail;
    const bool                 committed = RunTransaction([&]
                                                          {
                                              result.error = LockCharacterRow(characterId);
                                              if (result.error != CharacterRepositoryError::None)
                                              {
                                                  throw TransactionAbort{};
                                              }
                                              result = LoadCharacterCore(characterId);
                                              if (!result.Succeeded())
                                              {
                                                  throw TransactionAbort{};
                                              }
                                                          },
                                                          &detail);
    if (!committed)
    {
        result.character.reset();
        if (result.error == CharacterRepositoryError::None)
        {
            result.error = CharacterRepositoryError::TransactionFailed;
        }
        result.dbStatus = { db::DbError::TransactionFailed, "synthesis reload read failed" };
    }
    return result;
}

} // namespace bahamut::map
