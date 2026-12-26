#pragma once

#include "actor/character_state.h"

#include <array>
#include <cstdint>
#include <optional>

namespace bahamut::map
{

inline constexpr std::uint16_t kTradeOfferingPackageId       = 0x00FD;
inline constexpr std::uint16_t kTradeOfferingPackageCapacity = 4;

struct MapTradeOfferingSlot
{
    std::uint16_t          sourcePackageId = 0;
    std::uint16_t          sourceSlot      = 0;
    std::uint32_t          tradeQuantity   = 0;
    CharacterInventoryItem item;
};

struct MapTradeOfferingPackageState
{
    std::uint16_t                                                                  packageId = kTradeOfferingPackageId;
    std::uint16_t                                                                  capacity  = kTradeOfferingPackageCapacity;
    std::array<std::optional<MapTradeOfferingSlot>, kTradeOfferingPackageCapacity> slots;
};

struct MapTradeTransactionState
{
    std::uint64_t                relationGroupId      = 0;
    std::uint32_t                hostActorId          = 0;
    std::uint32_t                otherActorId         = 0;
    std::uint32_t                otherTraderActorId   = 0;
    bool                         isAccepted           = false;
    bool                         otherTraderIsTrading = true;
    bool                         otherTraderAccepted  = false;
    bool                         cancelTextSent       = false;
    MapTradeOfferingPackageState offeringPackage;
};

} // namespace bahamut::map
