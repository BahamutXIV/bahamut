#include "party_loot.h"

#include <algorithm>
#include <utility>

namespace bahamut::map
{

PartyLootResponses::PartyLootResponses(std::vector<PartyLootParticipant> participants, std::uint64_t deadline)
: participants_(std::move(participants))
, deadline_(deadline)
{
}

bool PartyLootResponses::Respond(std::uint32_t characterId, bool pass, std::uint16_t lot, std::uint64_t now)
{
    if (closed_ || now >= deadline_ || (!pass && (lot < kPartyLootMinimumLot || lot > kPartyLootMaximumLot)))
    {
        return false;
    }
    const auto member = std::find_if(participants_.begin(), participants_.end(), [characterId](const auto& candidate)
                                     {
                                         return candidate.characterId == characterId;
                                     });
    if (member == participants_.end() || member->response != PartyLootResponse::None)
    {
        return false;
    }
    member->response = pass ? PartyLootResponse::Pass : PartyLootResponse::Lot;
    member->lot      = pass ? 0U : lot;
    return true;
}

bool PartyLootResponses::Forfeit(std::uint32_t characterId)
{
    if (closed_)
    {
        return false;
    }
    for (auto& member : participants_)
    {
        if (member.characterId == characterId && member.response != PartyLootResponse::Forfeited)
        {
            member.response = PartyLootResponse::Forfeited;
            return true;
        }
    }
    return false;
}

bool PartyLootResponses::BeginSettlement(std::uint64_t now, const std::function<bool(std::uint32_t)>& connected)
{
    if (closed_ || (now < deadline_ && std::any_of(participants_.begin(), participants_.end(), [](const auto& member)
                                                   {
                                                       return member.response == PartyLootResponse::None;
                                                   })))
    {
        return false;
    }
    closed_      = true;
    auto ordered = participants_;
    std::stable_sort(ordered.begin(), ordered.end(), [](const auto& left, const auto& right)
                     {
                         return left.lot > right.lot;
                     });
    for (const auto& member : ordered)
    {
        if (member.response == PartyLootResponse::Lot && connected(member.characterId))
        {
            ranking_.push_back(member.characterId);
        }
    }
    return true;
}

bool PartyLootResponses::Closed() const noexcept
{
    return closed_;
}

std::span<const PartyLootParticipant> PartyLootResponses::Participants() const noexcept
{
    return participants_;
}

std::span<const std::uint32_t> PartyLootResponses::Ranking() const noexcept
{
    return ranking_;
}

std::uint64_t PartyLootResponses::Deadline() const noexcept
{
    return deadline_;
}

} // namespace bahamut::map
