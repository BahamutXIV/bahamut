#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace bahamut::map
{

// Admission range, response window and inclusive lot bounds.
inline constexpr double        kPartyLootAdmissionRange  = 40.0;
inline constexpr std::uint32_t kPartyLootResponseSeconds = 300U;
inline constexpr std::uint16_t kPartyLootMinimumLot      = 1U;
inline constexpr std::uint16_t kPartyLootMaximumLot      = 999U;

enum class PartyLootResponse
{
    None,
    Lot,
    Pass,
    Forfeited
};

struct PartyLootParticipant
{
    std::uint32_t     characterId = 0U;
    PartyLootResponse response    = PartyLootResponse::None;
    std::uint16_t     lot         = 0U;
};

// Participants are in a once-shuffled tie order. Only confirmed inventory
// refusal advances the frozen ranking; a transaction retry retains its winner.
class PartyLootResponses
{
public:
    PartyLootResponses(std::vector<PartyLootParticipant> participants, std::uint64_t deadline);
    [[nodiscard]] bool                                  Respond(std::uint32_t characterId, bool pass, std::uint16_t lot, std::uint64_t now);
    [[nodiscard]] bool                                  Forfeit(std::uint32_t characterId);
    [[nodiscard]] bool                                  BeginSettlement(std::uint64_t now, const std::function<bool(std::uint32_t)>& connected);
    [[nodiscard]] bool                                  Closed() const noexcept;
    [[nodiscard]] std::span<const PartyLootParticipant> Participants() const noexcept;
    [[nodiscard]] std::span<const std::uint32_t>        Ranking() const noexcept;
    [[nodiscard]] std::uint64_t                         Deadline() const noexcept;

private:
    std::vector<PartyLootParticipant> participants_;
    std::vector<std::uint32_t>        ranking_;
    std::uint64_t                     deadline_ = 0U;
    bool                              closed_   = false;
};

} // namespace bahamut::map
