#include "ipc_server.h"
#include "ipc_server_internal.h"

#include "listener_handlers.h"

#include <algorithm>

namespace bahamut::world
{

void IpcServer::ReleaseSessionAdmission(WorldIpcContext& context, const bahamut::ipc::Ipp& peer, const bahamut::ipc::IpcScope& scope)
{
    for (const auto& receipt : channel_.ReleaseAdmission(peer, scope))
    {
        const auto held = std::find_if(heldRequests_.begin(), heldRequests_.end(), [&](const HeldRequest& request)
                                       {
                                           return request.peer == peer && request.scope == receipt.scope && request.type == receipt.type;
                                       });
        if (held == heldRequests_.end())
        {
            continue;
        }
        if (held->owesReply)
        {
            if (const auto client = ResolveZonePeerKeyForSession(context, scope.sessionId))
            {
                RecordDispatchedBackendSends(context.pendingBackendResponses, *client, scope.sessionId, 1, 1, held->worldPartyGroupId, held->worldPartyGroupInitialized, scope);
            }
        }
        heldRequests_.erase(held);
    }
}

bool IpcServer::HandleMessage_MapAdmissionChallenge(const bahamut::ipc::Ipp& peer, const bahamut::ipc::MapAdmissionChallenge& message)
{
    if (!context_)
    {
        return false;
    }
    const auto sends = context_->registry.ApplyAdmissionChallenge({ peer.IpString(), peer.Port() }, message);
    if (sends.empty())
    {
        return false;
    }
    static_cast<void>(DispatchScopedBackendSends(*context_, sends));
    return true;
}

void IpcServer::HandleMessage_MapAdmissionState(const bahamut::ipc::Ipp& peer, const bahamut::ipc::MapAdmissionState& message)
{
    if (context_)
    {
        static_cast<void>(DispatchBackendSends(context_->registry.ApplyAdmissionState({ peer.IpString(), peer.Port() }, message)));
    }
}

void IpcServer::HandleMessage_MapAdmissionQuery(const bahamut::ipc::Ipp&, const bahamut::ipc::MapAdmissionQuery&)
{
}

void IpcServer::HandleMessage_MapAdmissionConfirm(const bahamut::ipc::Ipp&, const bahamut::ipc::MapAdmissionConfirm&)
{
}

void IpcServer::HandleMessage_MapAdmissionClosePublished(const bahamut::ipc::Ipp&, const bahamut::ipc::MapAdmissionClosePublished&)
{
}

void IpcServer::HandleMessage_MapAdmissionRelease(const bahamut::ipc::Ipp&, const bahamut::ipc::MapAdmissionRelease&)
{
}

} // namespace bahamut::world
