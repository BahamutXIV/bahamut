#pragma once

#include "ipc_structs.h"
#include "map_runtime_results.h"
#include "protocol/game/s2c/0x017a_synch_group_work_values.h"
#include "protocol/game/s2c/0x017c_group_header.h"
#include "protocol/game/s2c/0x01cc_friendlist_added.h"
#include "protocol/game/s2c/0x01cf_friend_status.h"
#include "protocol/game/s2c/0x01d8_item_search_results_body.h"
#include "protocol/game/s2c/group_members.h"
#include "protocol/game/support/search_types.h"
#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::protocol::map
{

struct CurrentRecruitmentDetailsPacket;

} // namespace bahamut::protocol::map

namespace bahamut::map
{

class MapRuntime;
class MapRuntimeMovement;
struct CharacterPosition;
struct MapContentAreaState;
struct MapSession;

// charaWork/gameParameter, then charaWork/linkshellIcon with the crest and
// depictionJudge, both sourced from the player.

[[nodiscard]] std::optional<std::vector<protocol::SubPacket>> BuildLinkshellPlatePackets(
    std::uint32_t playerActorId,
    std::uint16_t crestIcon);

// Party, linkshell, friend, search and support-ticket traffic. It reaches the
// session store and the shared send helpers through the owning MapRuntime.
class MapRuntimeSocial final
{
public:
    explicit MapRuntimeSocial(MapRuntime& runtime) noexcept
    : runtime_(runtime)
    {
    }

    MapRuntimeSocial(const MapRuntimeSocial&)            = delete;
    MapRuntimeSocial& operator=(const MapRuntimeSocial&) = delete;

    [[nodiscard]] MapRuntimeResult ProcessSocialPresenceResult(const bahamut::ipc::SocialPresenceResult& message);
    [[nodiscard]] MapRuntimeResult ProcessPartySync(const bahamut::ipc::PartySync& message);
    // Resumes the script parked on waitForSignal('ls_result') with the result code.
    [[nodiscard]] MapRuntimeResult ProcessLinkshellResult(const bahamut::ipc::LinkshellResult& message);
    // Sends the crest properties to the player and to players in range.
    [[nodiscard]] MapRuntimeResult ProcessLinkshellPlate(const bahamut::ipc::LinkshellPlate& message);

    [[nodiscard]] EventRuntimeResult SendGroupRoster(
        std::uint32_t                               sessionId,
        std::uint32_t                               actorId,
        std::uint32_t                               locationCode,
        std::uint64_t                               sequenceId,
        const protocol::map::GroupHeader&           group,
        std::span<const protocol::map::GroupMember> members,
        bool                                        useContentMemberRows = false);
    [[nodiscard]] EventRuntimeResult SendCurrentContentGroup(
        std::uint32_t sessionId,
        std::uint32_t locationCode,
        std::uint64_t sequenceId = 0);
    // Queues each loaded player's party markers, at once on a roster change
    // and otherwise on the resend interval.
    void TickPartyMapMarkers(std::uint64_t nowMillis);

    [[nodiscard]] EventRuntimeResult SendCurrentParty(
        std::uint32_t sessionId,
        std::uint32_t locationCode,
        std::uint64_t sequenceId = 0);
    [[nodiscard]] EventRuntimeResult CreateNamedGroup(
        std::uint32_t                     sessionId,
        std::uint32_t                     actorId,
        const protocol::map::GroupHeader& group);
    [[nodiscard]] EventRuntimeResult CreateNamedGroups(
        std::uint32_t                               sessionId,
        std::uint32_t                               actorId,
        std::span<const protocol::map::GroupHeader> groups);
    [[nodiscard]] EventRuntimeResult DeleteGroup(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        std::uint64_t groupId);
    [[nodiscard]] EventRuntimeResult SynchGroupWorkValues(
        std::uint32_t                                  sessionId,
        std::uint32_t                                  actorId,
        std::uint64_t                                  groupId,
        std::string_view                               targetName,
        std::span<const protocol::map::GroupWorkValue> values,
        bool                                           isMore = false);
    [[nodiscard]] EventRuntimeResult StartRecruitingResponse(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        bool          success);
    [[nodiscard]] EventRuntimeResult EndRecruitment(
        std::uint32_t sessionId,
        std::uint32_t actorId);
    [[nodiscard]] EventRuntimeResult RecruiterState(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        bool          isRecruiting,
        bool          isRecruiter,
        std::uint64_t recruitmentId);
    [[nodiscard]] EventRuntimeResult CurrentRecruitmentDetails(
        std::uint32_t                                         sessionId,
        std::uint32_t                                         actorId,
        const protocol::map::CurrentRecruitmentDetailsPacket& details);
    [[nodiscard]] EventRuntimeResult EmptyCurrentRecruitmentDetails(
        std::uint32_t sessionId,
        std::uint32_t actorId);
    [[nodiscard]] EventRuntimeResult BlacklistAdded(
        std::uint32_t    sessionId,
        std::uint32_t    actorId,
        bool             isSuccess,
        std::string_view nameToAdd);
    [[nodiscard]] EventRuntimeResult BlacklistRemoved(
        std::uint32_t    sessionId,
        std::uint32_t    actorId,
        bool             isSuccess,
        std::string_view nameToRemove);
    [[nodiscard]] EventRuntimeResult SendBlacklist(
        std::uint32_t                sessionId,
        std::uint32_t                actorId,
        std::span<const std::string> blacklistedNames,
        std::size_t                  offset = 0);
    [[nodiscard]] EventRuntimeResult FriendlistAdded(
        std::uint32_t    sessionId,
        std::uint32_t    actorId,
        bool             isSuccess,
        std::uint64_t    friendId,
        bool             isOnline,
        std::string_view nameToAdd);
    [[nodiscard]] EventRuntimeResult FriendlistRemoved(
        std::uint32_t    sessionId,
        std::uint32_t    actorId,
        bool             isSuccess,
        std::string_view nameToRemove);
    [[nodiscard]] EventRuntimeResult SendFriendlist(
        std::uint32_t                                   sessionId,
        std::uint32_t                                   actorId,
        std::span<const protocol::map::FriendlistEntry> friends,
        std::size_t                                     offset = 0);
    [[nodiscard]] EventRuntimeResult FriendStatus(
        std::uint32_t                                     sessionId,
        std::uint32_t                                     actorId,
        std::span<const protocol::map::FriendStatusEntry> friendStatuses = {});
    [[nodiscard]] EventRuntimeResult FaqListResponse(
        std::uint32_t                     sessionId,
        std::uint32_t                     actorId,
        std::span<const std::string_view> faqTitles);
    [[nodiscard]] EventRuntimeResult FaqBodyResponse(
        std::uint32_t    sessionId,
        std::uint32_t    actorId,
        std::string_view bodyText);
    [[nodiscard]] EventRuntimeResult IssueListResponse(
        std::uint32_t                     sessionId,
        std::uint32_t                     actorId,
        std::span<const std::string_view> issueStrings);
    [[nodiscard]] EventRuntimeResult StartGMTicket(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        bool          startGm);
    [[nodiscard]] EventRuntimeResult GMTicket(
        std::uint32_t    sessionId,
        std::uint32_t    actorId,
        std::string_view titleText,
        std::string_view bodyText);
    [[nodiscard]] EventRuntimeResult GMTicketSentResponse(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        bool          wasSent);
    [[nodiscard]] EventRuntimeResult EndGMTicket(
        std::uint32_t sessionId,
        std::uint32_t actorId);
    [[nodiscard]] EventRuntimeResult ItemSearchResultsBegin(
        std::uint32_t sessionId,
        std::uint32_t actorId);
    [[nodiscard]] EventRuntimeResult ItemSearchResultsBody(
        std::uint32_t                                    sessionId,
        std::uint32_t                                    actorId,
        std::span<const protocol::map::ItemSearchResult> results,
        std::size_t                                      offset = 0);
    [[nodiscard]] EventRuntimeResult ItemSearchResults(
        std::uint32_t                                    sessionId,
        std::uint32_t                                    actorId,
        std::span<const protocol::map::ItemSearchResult> results);
    [[nodiscard]] EventRuntimeResult ItemSearchResultsEnd(
        std::uint32_t sessionId,
        std::uint32_t actorId);
    [[nodiscard]] EventRuntimeResult ItemSearchClose(
        std::uint32_t sessionId,
        std::uint32_t actorId);
    [[nodiscard]] EventRuntimeResult RetainerResultBody(
        std::uint32_t sessionId,
        std::uint32_t actorId);
    [[nodiscard]] EventRuntimeResult RetainerResultUpdate(
        std::uint32_t sessionId,
        std::uint32_t actorId);
    [[nodiscard]] EventRuntimeResult RetainerResultEnd(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        bool          isSuccess);
    [[nodiscard]] EventRuntimeResult RetainerSearchHistory(
        std::uint32_t sessionId,
        std::uint32_t actorId,
        bool          hasEnded);
    [[nodiscard]] EventRuntimeResult PlayerSearchInfoResult(
        std::uint32_t                                                sessionId,
        std::uint32_t                                                actorId,
        std::uint32_t                                                searchSessionId,
        protocol::game::support::PlayerSearchCompletion              completion,
        std::span<const protocol::game::support::PlayerSearchResult> results,
        std::size_t                                                  offset = 0);
    [[nodiscard]] EventRuntimeResult PlayerSearchCommentResult(
        std::uint32_t                                                sessionId,
        std::uint32_t                                                actorId,
        std::uint32_t                                                searchSessionId,
        protocol::game::support::PlayerSearchCompletion              completion,
        std::span<const protocol::game::support::PlayerSearchResult> results,
        std::size_t                                                  offset = 0);

private:
    friend class MapRuntime;
    friend class MapRuntimeMovement;

    // Multi-member rosters must be announced before the content-warp actor wipe.
    [[nodiscard]] bool AppendPreWarpPartyAnnounce(
        std::vector<protocol::SubPacket>& out,
        MapSession&                       session,
        std::uint32_t                     locationCode);

    // Returns false rather than emitting a partial roster when any member cannot resolve.
    // A member position is empty when the member is outside the viewer's region.
    [[nodiscard]] bool BuildCurrentPartyCache(
        const MapSession&                              session,
        std::uint32_t                                  sessionId,
        protocol::map::GroupHeader&                    group,
        std::vector<protocol::map::GroupMember>&       members,
        std::vector<std::optional<CharacterPosition>>* memberPositions = nullptr) const;

    [[nodiscard]] bool ApplyLuaWorldManagerPartyChange(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    // Sends the text to the other players in Say range of the script's player.
    [[nodiscard]] bool ApplyLuaBroadcastGameMessage(
        MapRuntimeResult&             result,
        const MapLuaRuntimeStatus&    status,
        const MapLuaRuntimeAction&    action,
        std::span<const std::uint8_t> encodedLuaParams);

    [[nodiscard]] bool AppendPreWarpContentGroupKickEvent(
        MapRuntimeResult&          result,
        MapSession&                session,
        const MapContentAreaState& contentArea,
        bool&                      appended);

    [[nodiscard]] bool ApplyLuaCurrentPartyAddMember(
        MapRuntimeResult&          result,
        const MapLuaRuntimeStatus& status,
        const MapLuaRuntimeAction& action);

    [[nodiscard]] bool ApplyGroupInitIntent(
        MapRuntimeResult& result,
        std::uint32_t     sessionId);

    MapRuntime& runtime_;
};

} // namespace bahamut::map
