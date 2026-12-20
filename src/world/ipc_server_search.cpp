#include "ipc_server.h"
#include "ipc_server_internal.h"

#include "listener_handlers.h"
#include "social/character_social.h"

#include <algorithm>
#include <utility>

namespace bahamut::world
{

void IpcServer::FinishPlayerSearch(std::uint32_t sessionId, bool failed)
{
    auto pending = std::move(playerSearches_.at(sessionId));
    playerSearches_.erase(sessionId);
    const auto* requester = context_->registry.GetZoneSession(sessionId);
    if (!requester || requester->registrationGeneration != pending.worldGeneration ||
        ResolveExpectedMapSenderIpp(*context_, sessionId, false) != pending.requester ||
        (pending.scope.kind == bahamut::ipc::MessageScope::Session && !context_->registry.MatchesIpcScope(pending.scope)))
    {
        return;
    }
    auto& rows = pending.reply.searchRows;
    std::erase_if(rows, [&](const auto& row)
                  {
                      const auto* candidate = context_->registry.GetZoneSession(row.characterId);
                      return !candidate || candidate->registrationGeneration != pending.candidateGenerations.at(row.characterId) ||
                             (pending.scope.kind == bahamut::ipc::MessageScope::Session &&
                              !context_->registry.MatchesIpcScope(pending.candidateScopes.at(row.characterId)));
                  });
    std::sort(rows.begin(), rows.end(), [](const auto& left, const auto& right)
              {
                  return left.name < right.name;
              });
    if (rows.size() > protocol::game::support::kPlayerSearchResultLimit)
    {
        rows.resize(protocol::game::support::kPlayerSearchResultLimit);
    }
    pending.reply.searchFailed = failed || pending.reply.searchFailed;
    if (!pending.reply.searchFailed && !rows.empty())
    {
        const auto blacklist = social::Load(sessionId, false);
        // Each target's map already screens the requester's identity against its cached blacklist.
        std::erase_if(rows, [&](const auto& row)
                      {
                          return !blacklist.succeeded || std::any_of(blacklist.entries.begin(), blacklist.entries.end(), [&](const social::Entry& entry)
                                                                     {
                                                                         if (entry.targetCharacterId)
                                                                         {
                                                                             return *entry.targetCharacterId == row.characterId;
                                                                         }
                                                                         return entry.name.size() == row.name.size() &&
                                                                                std::equal(entry.name.begin(), entry.name.end(), row.name.begin(), [](char a, char b)
                                                                                           {
                                                                                               const auto lower = [](char c)
                                                                                               {
                                                                                                   return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
                                                                                               };
                                                                                               return lower(a) == lower(b);
                                                                                           });
                                                                     });
                      });
    }
    if (pending.reply.searchFailed)
    {
        rows.clear();
    }
    static_cast<void>(PublishBackendSend(*context_, { { pending.requester.IpString(), pending.requester.Port() }, pending.reply, pending.scope, true }));
}

void IpcServer::HandleMessage_PlayerSearchPeerCollectRequest(const bahamut::ipc::Ipp&, const bahamut::ipc::PlayerSearchPeerCollectRequest&)
{
}

void IpcServer::HandleMessage_PlayerSearchPeerCollectResult(const bahamut::ipc::Ipp& peer, const bahamut::ipc::PlayerSearchPeerCollectResult& message)
{
    if (!context_ || !dispatchScope_ || dispatchScope_->kind != bahamut::ipc::MessageScope::Peer)
    {
        return;
    }
    const auto pending = playerSearches_.find(message.sessionId);
    if (pending == playerSearches_.end())
    {
        return;
    }
    HandleMessage_SocialPresenceResult(peer, { message.sessionId, pending->second.reply.sessionGeneration, message.queryId, {}, true, message.searchFailed, message.searchRows });
}

} // namespace bahamut::world
