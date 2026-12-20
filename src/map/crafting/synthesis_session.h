#pragma once

#include "actor/character_state.h"
#include "lua/map_lua_recipe.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map::crafting
{

struct SynthesisIngredient
{
    bool          atSlot       = false;
    std::uint16_t packageId    = 0;
    std::uint32_t itemId       = 0;
    std::uint32_t quantity     = 0;
    std::uint16_t quality      = 1;
    std::uint16_t slot         = 0;
    std::uint64_t serverItemId = 0;

    bool operator==(const SynthesisIngredient&) const = default;
};

// Owns a recipe's item/tool claims and one terminal status.
// Beginning and cancelling a transaction do not consume any inventory.
class SynthesisTransaction
{
public:
    // Supplied inputs are authorized by the native local reservation owner.
    [[nodiscard]] static std::optional<SynthesisTransaction> Begin(
        const CharacterCore& character, const MapLuaRecipeEntry& recipe, std::span<const SynthesisIngredient> debits, std::uint16_t toolSlot, bool supplied = false);

    [[nodiscard]] const std::string&                              Token() const;
    [[nodiscard]] bool                                            IsTerminal() const;
    void                                                          Cancel();
    [[nodiscard]] bool                                            ClaimsItem(std::uint64_t serverItemId) const;
    [[nodiscard]] bool                                            PreservesClaims(const CharacterCore& character) const;
    void                                                          StageSavedExperience(std::vector<protocol::SubPacket> packets);
    [[nodiscard]] std::optional<std::vector<protocol::SubPacket>> TakeSavedExperience(
        std::string_view token, const CharacterCore& character);
    [[nodiscard]] bool Consume(
        std::string_view token, const CharacterCore& character, std::span<const SynthesisIngredient> debits, std::uint32_t resultItemId, std::uint32_t resultQuantity, std::uint16_t resultQuality, std::uint32_t experience);

private:
    struct TerminalStatus
    {
        bool                             consumed            = false;
        bool                             experienceSaved     = false;
        bool                             experiencePublished = false;
        std::vector<protocol::SubPacket> experiencePackets;
    };

    struct Claim
    {
        std::uint16_t              packageId;
        std::uint16_t              slot;
        CharacterInventoryItem     item;
        std::vector<std::uint16_t> equipmentSlots;
    };

    [[nodiscard]] bool MatchesClaims(const CharacterCore& character) const;

    std::vector<CharacterEquipmentEntry>   tools_;
    std::string                            token_;
    std::uint32_t                          characterId_    = 0;
    ClassId                                classId_        = kNoClassId;
    std::uint32_t                          resultItemId_   = 0;
    std::uint32_t                          resultQuantity_ = 0;
    std::vector<SynthesisIngredient>       debits_;
    std::vector<Claim>                     claims_;
    std::map<std::uint64_t, std::uint32_t> debitQuantities_;
    // Session snapshots share terminal status; copying cannot revive a closed token.
    std::shared_ptr<TerminalStatus> terminalStatus_;
};

} // namespace bahamut::map::crafting
