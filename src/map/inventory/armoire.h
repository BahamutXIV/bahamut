#pragma once

#include "actor/character_state.h"
#include "item_operations.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <set>
#include <vector>

namespace bahamut::map
{

struct ArmoireEntry
{
    std::uint32_t catalogId;
    std::uint8_t  category;
    std::uint8_t  storageBit;
};

// xivl-decomp:docs/net/armoire-storage-state.md:105-243
// clang-format off
inline constexpr std::array<ArmoireEntry, 130> kArmoireCatalog = {{
    { 8013501, 1, 0 }, { 8032701, 1, 1 }, { 8051401, 1, 2 }, { 8071401, 1, 3 }, { 8081801, 1, 4 },
    { 8013502, 1, 5 }, { 8032702, 1, 6 }, { 8051402, 1, 7 }, { 8071402, 1, 8 }, { 8081802, 1, 9 },
    { 8013503, 1, 10 }, { 8032703, 1, 11 }, { 8051403, 1, 12 }, { 8071403, 1, 13 }, { 8081803, 1, 14 },
    { 8013504, 1, 15 }, { 8032704, 1, 16 }, { 8051404, 1, 17 }, { 8071404, 1, 18 }, { 8081804, 1, 19 },
    { 8013505, 1, 20 }, { 8032705, 1, 21 }, { 8051405, 1, 22 }, { 8071405, 1, 23 }, { 8081805, 1, 24 },
    { 8013506, 1, 25 }, { 8032706, 1, 26 }, { 8051406, 1, 27 }, { 8071406, 1, 28 }, { 8081806, 1, 29 },
    { 8013507, 1, 30 }, { 8032707, 1, 31 }, { 8051407, 1, 32 }, { 8071407, 1, 33 }, { 8081807, 1, 34 },
    { 8012604, 2, 35 }, { 8012605, 2, 36 }, { 8012606, 2, 37 }, { 8012607, 2, 38 }, { 9040019, 2, 39 },
    { 9040020, 2, 40 }, { 9040021, 2, 41 }, { 9030053, 2, 42 }, { 8012801, 2, 43 }, { 8012802, 2, 44 },
    { 8012803, 2, 45 }, { 8012804, 2, 46 }, { 8012805, 2, 47 }, { 9050058, 2, 48 }, { 9050061, 2, 49 },
    { 9050060, 2, 50 }, { 9050059, 2, 51 }, { 9050062, 2, 52 }, { 8032401, 2, 53 }, { 8032402, 2, 54 },
    { 8032403, 2, 55 }, { 8032404, 2, 56 }, { 8032405, 2, 57 }, { 8032406, 2, 58 }, { 8032407, 2, 59 },
    { 8032408, 2, 60 }, { 8032409, 2, 61 }, { 8032410, 2, 62 }, { 8051301, 2, 63 }, { 8051302, 2, 64 },
    { 8051303, 2, 65 }, { 8051304, 2, 66 }, { 8051305, 2, 67 }, { 8051306, 2, 68 }, { 8051307, 2, 69 },
    { 8051308, 2, 70 }, { 8051309, 2, 71 }, { 8051310, 2, 72 }, { 8013301, 2, 73 }, { 8013302, 2, 74 },
    { 8013303, 2, 75 }, { 8013304, 2, 76 }, { 8012502, 2, 77 }, { 8032102, 2, 78 }, { 9030020, 2, 79 },
    { 9040018, 2, 80 }, { 8032834, 2, 81 }, { 8032835, 2, 82 }, { 8032836, 2, 83 }, { 8032837, 2, 84 },
    { 8032838, 2, 85 }, { 8032839, 2, 86 }, { 8051521, 2, 87 }, { 8051522, 2, 88 }, { 8051523, 2, 89 },
    { 8051524, 2, 90 }, { 8051525, 2, 91 }, { 8051526, 2, 92 }, { 8081921, 2, 93 }, { 8081922, 2, 94 },
    { 8010932, 2, 95 }, { 8050521, 2, 96 }, { 8012102, 2, 97 }, { 8013623, 2, 98 }, { 9030063, 2, 99 },
    { 8013401, 3, 100 }, { 8013402, 3, 101 }, { 8013403, 3, 102 }, { 8013404, 3, 103 }, { 6010016, 3, 104 },
    { 6020015, 3, 105 }, { 6030016, 3, 106 }, { 6040016, 3, 107 }, { 6050016, 3, 108 }, { 6060015, 3, 109 },
    { 6070016, 3, 110 }, { 6080016, 3, 111 }, { 7010017, 3, 112 }, { 7020016, 3, 113 }, { 7030016, 3, 114 },
    { 4100801, 3, 115 }, { 4100802, 3, 116 }, { 4100803, 3, 117 }, { 9030050, 3, 118 }, { 9030051, 3, 119 },
    { 9030052, 3, 120 }, { 9050055, 3, 121 }, { 9050056, 3, 122 }, { 9050057, 3, 123 }, { 8013626, 3, 124 },
    { 8013635, 3, 125 }, { 8010225, 4, 150 }, { 8012101, 4, 151 }, { 8070512, 4, 152 }, { 8080512, 4, 153 },
}};
// clang-format on

[[nodiscard]] constexpr const ArmoireEntry* FindArmoireEntry(std::uint32_t catalogId)
{
    for (const ArmoireEntry& entry : kArmoireCatalog)
    {
        if (entry.catalogId == catalogId)
        {
            return &entry;
        }
    }
    return nullptr;
}

static_assert([]()
              {
                  std::array<unsigned, 4> groups{};
                  for (std::size_t i = 0; i < kArmoireCatalog.size(); ++i)
                  {
                      const ArmoireEntry& entry = kArmoireCatalog[i];
                      if (entry.catalogId == 0 || entry.category < 1 || entry.category > 4 ||
                          (entry.storageBit > 125 && (entry.storageBit < 150 || entry.storageBit > 153)))
                      {
                          return false;
                      }
                      ++groups[entry.category - 1];
                      for (std::size_t j = 0; j < i; ++j)
                      {
                          if (kArmoireCatalog[j].catalogId == entry.catalogId ||
                              kArmoireCatalog[j].storageBit == entry.storageBit)
                          {
                              return false;
                          }
                      }
                  }
                  return groups == std::array<unsigned, 4>{ 35, 65, 26, 4 };
              }());

struct ArmoireState
{
    std::set<std::uint32_t> storedIds;
};

[[nodiscard]] std::array<std::uint8_t, 32> BuildArmoireStorageBits(const ArmoireState& saved);

enum class ArmoireReason
{
    None,
    InvalidInput,
    Unavailable,
    NotOwned,
    AmbiguousInstance,
    Equipped,
    Busy,
    Condition,
    AlreadyStored,
    NotStored,
    Full,
    AlreadyHasUnique,
    StaleState,
    RepositoryFailed,
    RepositoryUncertain
};

struct ArmoireCatalogItem
{
    std::uint32_t maxStack    = 0;
    std::uint32_t durability  = 0;
    bool          isRare      = false;
    bool          isExclusive = false;
};

struct ArmoireOperationResult
{
    bool                    success        = false;
    ArmoireReason           reason         = ArmoireReason::Unavailable;
    InventoryOperationError inventoryError = InventoryOperationError::None;
};

struct ArmoirePlan
{
    bool                    planned        = false;
    ArmoireReason           reason         = ArmoireReason::Unavailable;
    InventoryOperationError inventoryError = InventoryOperationError::None;
    CharacterCore           after;
    ArmoireState            storedAfter;
    std::vector<ItemChange> changes;
    std::uint64_t           generatedServerItemId = 0;
    std::uint64_t           nextItemIdFloor       = 0;
};

// Resolve the owned instance at this call and plan on copies without changing live state.
[[nodiscard]] ArmoirePlan PlanArmoireStore(
    const CharacterCore& character, const ArmoireState& stored, std::uint32_t catalogId, const ArmoireCatalogItem& catalog);
[[nodiscard]] ArmoirePlan PlanArmoireRetrieve(
    const CharacterCore& character, const ArmoireState& stored, std::uint32_t catalogId, const ArmoireCatalogItem& catalog);

} // namespace bahamut::map
