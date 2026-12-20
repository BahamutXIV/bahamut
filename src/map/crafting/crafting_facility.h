#pragma once

#include "actor/status_effect_container.h"
#include "class_id.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace bahamut::map
{

enum class InventorySaveResult;

}

namespace bahamut::map::crafting
{

class SynthesisTransaction;

inline constexpr std::uint32_t kCraftingFacilityDurationSec = 3600;

[[nodiscard]] int CraftingFacilityProviderClass(std::uint32_t actorClassId);

[[nodiscard]] int CraftingFacilityPrice(std::uint32_t actorClassId, int tier);

[[nodiscard]] int CraftingFacilityId(ClassId classId, int tier, int supportedClass);

struct CraftingFacilityPurchaseResult
{
    std::vector<protocol::SubPacket> clientSends;
    std::vector<protocol::SubPacket> statusSends;
};

// No live state or packets are applied until the debit and status save succeed.
[[nodiscard]] std::optional<CraftingFacilityPurchaseResult> PurchaseCraftingFacility(
    CharacterCore&              character,
    StatusEffectContainer&      effects,
    std::uint32_t               providerClassId,
    std::uint8_t                tier,
    std::uint64_t               nowMillis,
    const SynthesisTransaction* synthesisTransaction,
    InventorySaveResult*        resultCode = nullptr);

} // namespace bahamut::map::crafting
