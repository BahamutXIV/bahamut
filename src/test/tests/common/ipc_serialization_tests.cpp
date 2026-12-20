#include <catch2/catch_test_macros.hpp>

#include "harness/require.h"
#include "ipc.h"
#include "ipc/ipc_envelope.h"
#include "ipp.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace
{

using bahamut::ipc::AirshipTransferContext;
using bahamut::ipc::AnyMessage;
using bahamut::ipc::ClientBoundPackets;
using bahamut::ipc::ClientPacketRelay;
using bahamut::ipc::CreateLinkshell;
using bahamut::ipc::DeleteLinkshell;
using bahamut::ipc::EmptyStruct;
using bahamut::ipc::FromBytesWithHeader;
using bahamut::ipc::GroupInviteResult;
using bahamut::ipc::Heartbeat;
using bahamut::ipc::Ipp;
using bahamut::ipc::kClientPacketRelayName;
using bahamut::ipc::kSessionBeginName;
using bahamut::ipc::kSessionLinkDeadName;
using bahamut::ipc::LinkshellChange;
using bahamut::ipc::LinkshellInvite;
using bahamut::ipc::LinkshellInviteCancel;
using bahamut::ipc::LinkshellLeave;
using bahamut::ipc::LinkshellPlate;
using bahamut::ipc::LinkshellRankChange;
using bahamut::ipc::LinkshellResult;
using bahamut::ipc::MapAdmissionChallenge;
using bahamut::ipc::MapAdmissionClosePublished;
using bahamut::ipc::MapAdmissionConfirm;
using bahamut::ipc::MapAdmissionQuery;
using bahamut::ipc::MapAdmissionRelease;
using bahamut::ipc::MapAdmissionState;
using bahamut::ipc::MapDrainPendingSends;
using bahamut::ipc::MessageType;
using bahamut::ipc::ModifyLinkshell;
using bahamut::ipc::ParseIp;
using bahamut::ipc::PartyInvite;
using bahamut::ipc::PartyLeave;
using bahamut::ipc::PartyModify;
using bahamut::ipc::PartySync;
using bahamut::ipc::RetainerRosterChanged;
using bahamut::ipc::SessionBegin;
using bahamut::ipc::SessionBeginConfirm;
using bahamut::ipc::SessionEnd;
using bahamut::ipc::SessionEndConfirm;
using bahamut::ipc::SessionLinkDead;
using bahamut::ipc::SocialBlacklistChanged;
using bahamut::ipc::SocialPresenceRequest;
using bahamut::ipc::SocialPresenceResult;
using bahamut::ipc::ToBytes;
using bahamut::ipc::ToBytesWithHeader;
using bahamut::ipc::TradeAccept;
using bahamut::ipc::TradeCancel;
using bahamut::ipc::TradeOffer;
using bahamut::ipc::TradeSync;
using bahamut::ipc::WorldError;
using bahamut::ipc::WorldRequestZoneChange;
using bahamut::ipc::ZoneRequestId;
using bahamut::ipc::ZoneTransferDestination;

ZoneTransferDestination MakeZoneTransferDestination()
{
    ZoneTransferDestination destination;
    destination.destinationZoneId    = 1001;
    destination.destinationSpawnType = 7;
    destination.destinationX         = 11.500F;
    destination.destinationY         = 22.250F;
    destination.destinationZ         = 33.750F;
    destination.destinationRot       = 1.500F;
    return destination;
}

void ExpectZoneTransferDestinationEqual(const ZoneTransferDestination& a, const ZoneTransferDestination& b, std::string_view label)
{
    BAHAMUT_REQUIRE((a.destinationZoneId == b.destinationZoneId && a.destinationSpawnType == b.destinationSpawnType && a.destinationX == b.destinationX && a.destinationY == b.destinationY && a.destinationZ == b.destinationZ && a.destinationRot == b.destinationRot), label);
}

TEST_CASE("IPC empty struct round-trips", "[common][ipc-serialization]")
{
    const EmptyStruct original{};
    const auto        bytes   = ToBytesWithHeader(original);
    const auto        decoded = FromBytesWithHeader<EmptyStruct>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "EmptyStruct: FromBytesWithHeader must succeed");
}

TEST_CASE("IPC SessionBegin round-trips", "[common][ipc-serialization]")
{
    SessionBegin original;
    original.sessionId                   = 111;
    original.isLogin                     = true;
    original.activeLinkshellCrest        = 0x1234;
    original.worldRegistrationGeneration = 0xFEDCBA9876543210ULL;

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<SessionBegin>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "SessionBegin: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->isLogin == original.isLogin && decoded->activeLinkshellCrest == original.activeLinkshellCrest && decoded->worldRegistrationGeneration == original.worldRegistrationGeneration), "SessionBegin: fields must round-trip");
}

TEST_CASE("IPC SessionLinkDead round-trips", "[common][ipc-serialization]")
{
    SessionLinkDead original;
    original.sessionId = 4242;
    original.linkDead  = true;

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<SessionLinkDead>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "SessionLinkDead: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->linkDead == original.linkDead), "SessionLinkDead: fields must round-trip");
}

TEST_CASE("IPC SessionBeginConfirm round-trips", "[common][ipc-serialization]")
{
    SessionBeginConfirm original;
    original.sessionId  = 222;
    original.errorCode  = 333;
    original.reloadOnly = true;

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<SessionBeginConfirm>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "SessionBeginConfirm: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->errorCode == original.errorCode), "SessionBeginConfirm: fields must round-trip");
    REQUIRE(decoded->reloadOnly);
    auto previousLayout = bytes;
    previousLayout.pop_back();
    CHECK_FALSE(FromBytesWithHeader<SessionBeginConfirm>(previousLayout));
}

TEST_CASE("IPC SessionEnd round-trips", "[common][ipc-serialization]")
{
    SessionEnd original;
    original.sessionId                   = 444;
    original.worldRegistrationGeneration = 0xFEDCBA9876543210ULL;
    original.destination                 = MakeZoneTransferDestination();

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<SessionEnd>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "SessionEnd: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE(decoded->sessionId == original.sessionId, "SessionEnd: sessionId must round-trip");

    BAHAMUT_REQUIRE(decoded->worldRegistrationGeneration == original.worldRegistrationGeneration, "SessionEnd: World identity must round-trip");
    ExpectZoneTransferDestinationEqual(decoded->destination, original.destination, "SessionEnd: destination must round-trip");
}

TEST_CASE("IPC SessionEndConfirm round-trips", "[common][ipc-serialization]")
{
    SessionEndConfirm original;
    original.sessionId                   = 555;
    original.errorCode                   = 666;
    original.destinationZone             = 777;
    original.worldRegistrationGeneration = 0xFEDCBA9876543210ULL;

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<SessionEndConfirm>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "SessionEndConfirm: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->errorCode == original.errorCode && decoded->destinationZone == original.destinationZone && decoded->worldRegistrationGeneration == original.worldRegistrationGeneration), "SessionEndConfirm: fields must round-trip");
}

TEST_CASE("IPC WorldRequestZoneChange round-trips", "[common][ipc-serialization]")
{
    WorldRequestZoneChange original;
    original.sessionId                   = 888;
    original.destination                 = MakeZoneTransferDestination();
    original.sessionGeneration           = 0x0123456789ABCDEFULL;
    original.worldRegistrationGeneration = 0xFEDCBA9876543210ULL;

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<WorldRequestZoneChange>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "WorldRequestZoneChange: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE(decoded->sessionId == original.sessionId, "WorldRequestZoneChange: sessionId must round-trip");

    BAHAMUT_REQUIRE(decoded->sessionGeneration == original.sessionGeneration, "WorldRequestZoneChange: sessionGeneration must round-trip");

    CHECK(decoded->worldRegistrationGeneration == original.worldRegistrationGeneration);
    ExpectZoneTransferDestinationEqual(decoded->destination, original.destination, "WorldRequestZoneChange: destination must round-trip");
}

TEST_CASE("IPC MapDrainPendingSends round-trips", "[common][ipc-serialization]")
{
    MapDrainPendingSends original;
    original.sessionId = 999;

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<MapDrainPendingSends>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "MapDrainPendingSends: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE(decoded->sessionId == original.sessionId, "MapDrainPendingSends: sessionId must round-trip");
}

TEST_CASE("IPC WorldError round-trips", "[common][ipc-serialization]")
{
    WorldError original;
    original.sessionId         = 1010;
    original.errorCode         = 2020;
    original.sessionGeneration = 0xFEDCBA9876543210ULL;

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<WorldError>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "WorldError: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->errorCode == original.errorCode && decoded->sessionGeneration == original.sessionGeneration), "WorldError: fields must round-trip");
}

TEST_CASE("IPC PartyInvite round-trips", "[common][ipc-serialization]")
{
    PartyInvite original;
    original.sessionId = 3030;
    original.command   = 4;
    original.name      = "Alice";
    original.actorId   = 5050;

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<PartyInvite>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "PartyInvite: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->command == original.command && decoded->name == original.name && decoded->actorId == original.actorId), "PartyInvite: fields must round-trip");
}

TEST_CASE("IPC PartyModify round-trips", "[common][ipc-serialization]")
{
    PartyModify original;
    original.sessionId = 6060;
    original.command   = 5;
    original.name      = "Bob";
    original.actorId   = 7070;

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<PartyModify>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "PartyModify: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->command == original.command && decoded->name == original.name && decoded->actorId == original.actorId), "PartyModify: fields must round-trip");
}

TEST_CASE("IPC PartyLeave round-trips", "[common][ipc-serialization]")
{
    PartyLeave original;
    original.sessionId = 8080;
    original.isDisband = true;

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<PartyLeave>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "PartyLeave: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->isDisband == original.isDisband), "PartyLeave: fields must round-trip");
}

TEST_CASE("IPC PartySync round-trips", "[common][ipc-serialization]")
{
    PartySync original;
    original.sessionId      = 9090;
    original.partyGroupId   = 123456789012ULL;
    original.ownerActorId   = 1111;
    original.memberActorIds = { 2222, 3333, 4444 };

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<PartySync>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "PartySync: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->partyGroupId == original.partyGroupId && decoded->ownerActorId == original.ownerActorId && decoded->memberActorIds == original.memberActorIds), "PartySync: fields must round-trip");
}

TEST_CASE("IPC trade messages round-trip", "[common][ipc-serialization]")
{
    TradeOffer offer;
    offer.sessionId = 9091;
    offer.name      = "Trader";
    offer.actorId   = 9092;

    const auto offerBytes   = ToBytesWithHeader(offer);
    const auto decodedOffer = FromBytesWithHeader<TradeOffer>(offerBytes);
    BAHAMUT_REQUIRE(decodedOffer.has_value(), "TradeOffer: FromBytesWithHeader must succeed");

    TradeCancel cancel;
    cancel.sessionId         = 9093;
    cancel.relationGroupId   = 0x8000000000000041ULL;
    const auto cancelBytes   = ToBytesWithHeader(cancel);
    const auto decodedCancel = FromBytesWithHeader<TradeCancel>(cancelBytes);
    BAHAMUT_REQUIRE(decodedCancel.has_value(), "TradeCancel: FromBytesWithHeader must succeed");

    TradeSync sync;
    sync.sessionId         = 9094;
    sync.relationGroupId   = 0x8000000000000042ULL;
    sync.otherActorId      = 9095;
    const auto syncBytes   = ToBytesWithHeader(sync);
    const auto decodedSync = FromBytesWithHeader<TradeSync>(syncBytes);
    BAHAMUT_REQUIRE(decodedSync.has_value(), "TradeSync: FromBytesWithHeader must succeed");

    bahamut::ipc::TradeAccept accept;
    accept.sessionId         = 9096;
    const auto acceptBytes   = ToBytesWithHeader(accept);
    const auto decodedAccept = FromBytesWithHeader<bahamut::ipc::TradeAccept>(acceptBytes);
    BAHAMUT_REQUIRE((decodedAccept.has_value() && decodedAccept->sessionId == accept.sessionId), "TradeAccept: FromBytesWithHeader must round-trip the session");
    BAHAMUT_REQUIRE(!FromBytesWithHeader<TradeSync>(acceptBytes).has_value(), "TradeAccept must carry its own message type");

    BAHAMUT_REQUIRE((decodedOffer->sessionId == offer.sessionId && decodedOffer->name == offer.name && decodedOffer->actorId == offer.actorId && decodedCancel->sessionId == cancel.sessionId && decodedCancel->relationGroupId == cancel.relationGroupId && decodedSync->sessionId == sync.sessionId && decodedSync->relationGroupId == sync.relationGroupId && decodedSync->otherActorId == sync.otherActorId), "Trade IPC fields must round-trip");
}

TEST_CASE("IPC GroupInviteResult round-trips", "[common][ipc-serialization]")
{
    GroupInviteResult original;
    original.sessionId = 5555;
    original.groupType = 2;
    original.result    = 9;

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<GroupInviteResult>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "GroupInviteResult: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->groupType == original.groupType && decoded->result == original.result), "GroupInviteResult: fields must round-trip");
}

TEST_CASE("IPC CreateLinkshell round-trips", "[common][ipc-serialization]")
{
    CreateLinkshell original;
    original.sessionId = 6666;
    original.name      = "Shell";
    original.crestId   = 42;
    original.master    = 7777;

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<CreateLinkshell>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "CreateLinkshell: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->name == original.name && decoded->crestId == original.crestId && decoded->master == original.master), "CreateLinkshell: fields must round-trip");
}

TEST_CASE("IPC ModifyLinkshell round-trips", "[common][ipc-serialization]")
{
    ModifyLinkshell original;
    original.sessionId   = 8888;
    original.currentName = "OldName";
    original.argCode     = 3;
    original.name        = "NewName";
    original.crestId     = 99;
    original.master      = 1234;

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<ModifyLinkshell>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "ModifyLinkshell: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->currentName == original.currentName && decoded->argCode == original.argCode && decoded->name == original.name && decoded->crestId == original.crestId && decoded->master == original.master), "ModifyLinkshell: fields must round-trip");
}

TEST_CASE("IPC DeleteLinkshell round-trips", "[common][ipc-serialization]")
{
    DeleteLinkshell original;
    original.sessionId         = 2345;
    original.name              = "DeleteMe";
    original.operationId       = 77;
    original.sessionGeneration = 5;

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<DeleteLinkshell>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "DeleteLinkshell: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->name == original.name && decoded->operationId == original.operationId && decoded->sessionGeneration == original.sessionGeneration), "DeleteLinkshell: fields must round-trip");
}

TEST_CASE("IPC LinkshellChange round-trips", "[common][ipc-serialization]")
{
    LinkshellChange original;
    original.sessionId = 3456;
    original.lsName    = "MyLS";

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<LinkshellChange>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "LinkshellChange: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->lsName == original.lsName), "LinkshellChange: fields must round-trip");
}

TEST_CASE("IPC LinkshellInvite round-trips", "[common][ipc-serialization]")
{
    LinkshellInvite original;
    original.sessionId   = 4567;
    original.actorId     = 8901;
    original.lsName      = "InviteLS";
    original.inviteeName = "Invitee Name";

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<LinkshellInvite>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "LinkshellInvite: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->actorId == original.actorId && decoded->lsName == original.lsName && decoded->inviteeName == original.inviteeName), "LinkshellInvite: fields must round-trip");
}

TEST_CASE("IPC LinkshellInviteCancel round-trips", "[common][ipc-serialization]")
{
    LinkshellInviteCancel original;
    original.sessionId = 5678;

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<LinkshellInviteCancel>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "LinkshellInviteCancel: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE(decoded->sessionId == original.sessionId, "LinkshellInviteCancel: sessionId must round-trip");
}

TEST_CASE("IPC LinkshellLeave round-trips", "[common][ipc-serialization]")
{
    LinkshellLeave original;
    original.sessionId  = 6789;
    original.isKicked   = true;
    original.lsName     = "LeaveLS";
    original.kickedName = "Victim";

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<LinkshellLeave>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "LinkshellLeave: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->isKicked == original.isKicked && decoded->lsName == original.lsName && decoded->kickedName == original.kickedName), "LinkshellLeave: fields must round-trip");
}

TEST_CASE("IPC LinkshellRankChange round-trips", "[common][ipc-serialization]")
{
    LinkshellRankChange original;
    original.sessionId = 7890;
    original.name      = "Ranker";
    original.lsName    = "RankLS";
    original.rank      = 5;

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<LinkshellRankChange>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "LinkshellRankChange: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->name == original.name && decoded->lsName == original.lsName && decoded->rank == original.rank), "LinkshellRankChange: fields must round-trip");
}

TEST_CASE("IPC LinkshellResult round-trips", "[common][ipc-serialization]")
{
    LinkshellResult original;
    original.sessionId = 8901;
    original.result    = -7;

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<LinkshellResult>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "LinkshellResult: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->result == original.result), "LinkshellResult: fields must round-trip");
}

TEST_CASE("IPC LinkshellPlate round-trips with its own message type", "[common][ipc-serialization]")
{
    bahamut::ipc::LinkshellPlate original;
    original.sessionId = 8902;
    original.crestIcon = 0x0185;

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<bahamut::ipc::LinkshellPlate>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "LinkshellPlate: FromBytesWithHeader must succeed");
    BAHAMUT_REQUIRE(!FromBytesWithHeader<LinkshellResult>(bytes).has_value(), "LinkshellPlate must carry its own message type");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->crestIcon == original.crestIcon), "LinkshellPlate: fields must round-trip");
}

TEST_CASE("IPC ClientPacketRelay round-trips", "[common][ipc-serialization]")
{
    ClientPacketRelay original;
    original.sessionId = 9012;
    original.stream    = { 0xDE, 0xAD, 0xBE, 0xEF, 0x01 };

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<ClientPacketRelay>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "ClientPacketRelay: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->stream == original.stream), "ClientPacketRelay: fields must round-trip");
}

TEST_CASE("IPC ClientBoundPackets round-trips", "[common][ipc-serialization]")
{
    ClientBoundPackets original;
    original.sessionId = 1234;
    original.stream    = { 0x10, 0x20, 0x30 };

    const auto bytes   = ToBytesWithHeader(original);
    const auto decoded = FromBytesWithHeader<ClientBoundPackets>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "ClientBoundPackets: FromBytesWithHeader must succeed");

    BAHAMUT_REQUIRE((decoded->sessionId == original.sessionId && decoded->stream == original.stream), "ClientBoundPackets: fields must round-trip");
}

TEST_CASE("IPC Heartbeat round-trips", "[common][ipc-serialization]")
{
    const Heartbeat original{};
    const auto      bytes   = ToBytesWithHeader(original);
    const auto      decoded = FromBytesWithHeader<Heartbeat>(bytes);
    BAHAMUT_REQUIRE(decoded.has_value(), "Heartbeat: FromBytesWithHeader must succeed");
}

TEST_CASE("IPC decode rejects a buffer with the wrong message type", "[common][ipc-serialization]")
{
    SessionEnd wrongType;
    wrongType.sessionId   = 999;
    wrongType.destination = MakeZoneTransferDestination();

    const auto bytes   = ToBytesWithHeader(wrongType);
    const auto decoded = FromBytesWithHeader<SessionBegin>(bytes);
    BAHAMUT_REQUIRE(!decoded.has_value(), "FromBytesWithHeader<SessionBegin> must reject a SessionEnd-headered buffer");
}

TEST_CASE("IPC decode rejects an empty buffer", "[common][ipc-serialization]")
{
    const std::vector<std::uint8_t> empty;
    const auto                      decoded = FromBytesWithHeader<SessionBeginConfirm>(empty);
    BAHAMUT_REQUIRE(!decoded.has_value(), "FromBytesWithHeader must reject an empty buffer");
}

TEST_CASE("IPC decode rejects a header-only buffer", "[common][ipc-serialization]")
{
    const std::vector<std::uint8_t> headerOnly{ static_cast<std::uint8_t>(MessageType::SessionBeginConfirm) };
    const auto                      decoded = FromBytesWithHeader<SessionBeginConfirm>(headerOnly);
    BAHAMUT_REQUIRE(!decoded.has_value(), "FromBytesWithHeader must reject a header-only buffer for a struct with required fields");
}

TEST_CASE("IPC decode rejects a truncated payload", "[common][ipc-serialization]")
{
    CreateLinkshell original;
    original.sessionId = 100;
    original.name      = "TruncateMe";
    original.crestId   = 7;
    original.master    = 200;

    auto bytes = ToBytesWithHeader(original);
    BAHAMUT_REQUIRE(bytes.size() > 4, "CreateLinkshell serialization must be long enough to truncate");

    bytes.resize(bytes.size() - 4);

    const auto decoded = FromBytesWithHeader<CreateLinkshell>(bytes);
    BAHAMUT_REQUIRE(!decoded.has_value(), "FromBytesWithHeader must reject a truncated payload");
}

TEST_CASE("IPC decode rejects a frame truncated mid-varint", "[common][ipc-serialization]")
{
    SessionBegin original;
    original.sessionId = 300;
    original.isLogin   = true;

    auto bytes = ToBytesWithHeader(original);
    bytes.resize(2);

    const auto decoded = FromBytesWithHeader<SessionBegin>(bytes);
    BAHAMUT_REQUIRE(!decoded.has_value(), "FromBytesWithHeader must reject a frame truncated mid-varint");
}

TEST_CASE("IPC decode rejects trailing bytes after the payload", "[common][ipc-serialization]")
{
    SessionBeginConfirm original;
    original.sessionId = 41;
    original.errorCode = 3;

    auto bytes = ToBytesWithHeader(original);
    bytes.push_back(0xEE);

    const auto decoded = FromBytesWithHeader<SessionBeginConfirm>(bytes);
    BAHAMUT_REQUIRE(!decoded.has_value(), "FromBytesWithHeader must reject trailing bytes after the payload");
}

TEST_CASE("IPC message type names match their enum members", "[common][ipc-serialization]")
{
    BAHAMUT_REQUIRE(ToString(MessageType::SessionBegin) == "SessionBegin", "ToString must name SessionBegin");
    BAHAMUT_REQUIRE(ToString(MessageType::ClientBoundPackets) == "ClientBoundPackets", "ToString must name the last enum member");
    BAHAMUT_REQUIRE(ToString(MessageType::Unknown) == "Unknown", "ToString must map 0 to Unknown");
    BAHAMUT_REQUIRE(ToString(static_cast<MessageType>(0xFF)) == "Unknown", "ToString must map out-of-range to Unknown");
}

template <typename Message>
Message RoundTripScopedMessage(Message message)
{
    using namespace bahamut::ipc;
    PeerNonce nonce{};
    nonce[0] = 1;
    IpcScope scope{ MessageScope::Session, message.sessionId, 1, 1, nonce };
    if constexpr (requires { message.worldRegistrationGeneration; })
    {
        message.worldRegistrationGeneration = 1;
    }
    const auto bytes = EncodeEnvelope(scope, message);
    REQUIRE(bytes);
    const auto decoded = DecodeEnvelope(*bytes);
    REQUIRE(decoded);
    CHECK(decoded->scope == scope);
    const auto* body = std::get_if<Message>(&decoded->message);
    REQUIRE(body);
    return *body;
}

TEST_CASE("IPC envelope dispatch decodes SessionBegin", "[common][ipc-serialization]")
{
    const auto decoded = RoundTripScopedMessage(SessionBegin{ 4242, true });
    CHECK(decoded.sessionId == 4242);
    CHECK(decoded.isLogin);
    CHECK(decoded.worldRegistrationGeneration == 1);
}

TEST_CASE("IPC envelope dispatch decodes RetainerRosterChanged", "[common][ipc-serialization]")
{
    CHECK(RoundTripScopedMessage(RetainerRosterChanged{ 4200 }).sessionId == 4200);
}

TEST_CASE("IPC envelope dispatch rejects a malformed RetainerRosterChanged", "[common][ipc-serialization]")
{
    using namespace bahamut::ipc;
    PeerNonce nonce{};
    nonce[0] = 1;
    const IpcScope scope{ MessageScope::Session, 4200, 1, 1, nonce };
    const auto     bytes = EncodeEnvelope(scope, RetainerRosterChanged{ 4200 });
    REQUIRE(bytes);
    CHECK_FALSE(DecodeEnvelope(std::span<const std::uint8_t>(*bytes).first(kEnvelopeHeaderBytes)));
    auto truncated = *bytes;
    truncated.pop_back();
    CHECK_FALSE(DecodeEnvelope(truncated));
    auto overlong = *bytes;
    overlong.push_back(0xEE);
    CHECK_FALSE(DecodeEnvelope(overlong));
}

TEST_CASE("IPC envelope dispatch decodes SessionLinkDead", "[common][ipc-serialization]")
{
    for (const bool linkDead : { true, false })
    {
        const auto decoded = RoundTripScopedMessage(SessionLinkDead{ 4242, linkDead });
        CHECK(decoded.sessionId == 4242);
        CHECK(decoded.linkDead == linkDead);
    }
}

TEST_CASE("IPC envelope dispatch decodes PartyInvite", "[common][ipc-serialization]")
{
    PartyInvite message;
    message.sessionId  = 5151;
    message.command    = 3;
    message.name       = "Dispatch";
    message.actorId    = 6262;
    const auto decoded = RoundTripScopedMessage(message);
    CHECK(decoded.sessionId == message.sessionId);
    CHECK(decoded.command == message.command);
    CHECK(decoded.name == message.name);
    CHECK(decoded.actorId == message.actorId);
}

TEST_CASE("IPC envelope dispatch decodes TradeOffer", "[common][ipc-serialization]")
{
    const TradeOffer message{ 6161, "DispatchTrade", 6262 };
    const auto       decoded = RoundTripScopedMessage(message);
    CHECK(decoded.sessionId == message.sessionId);
    CHECK(decoded.name == message.name);
    CHECK(decoded.actorId == message.actorId);
}

TEST_CASE("IPC envelope dispatch rejects an unknown message type", "[common][ipc-serialization]")
{
    using namespace bahamut::ipc;
    PeerNonce nonce{};
    nonce[0]           = 1;
    const auto encoded = EncodeEnvelope({ MessageScope::Session, 1, 1, 1, nonce }, RetainerRosterChanged{ 1 });
    REQUIRE(encoded);
    auto unknown                  = *encoded;
    unknown[kEnvelopeHeaderBytes] = 0xFF;
    CHECK_FALSE(DecodeEnvelope(unknown));
    CHECK_FALSE(DecodeEnvelope(std::vector<std::uint8_t>{ 0xFF, 0x01, 0x02 }));
}

TEST_CASE("IPC AnyMessage serializes the same as the direct message", "[common][ipc-serialization]")
{
    SessionBegin sessionBegin;
    sessionBegin.sessionId = 7070;
    sessionBegin.isLogin   = true;

    const AnyMessage sessionBeginAny{ sessionBegin };
    BAHAMUT_REQUIRE(ToBytesWithHeader(sessionBeginAny) == ToBytesWithHeader(sessionBegin), "AnyMessage(SessionBegin) bytes must match direct ToBytesWithHeader");

    BAHAMUT_REQUIRE(ToString(sessionBeginAny) == kSessionBeginName, "AnyMessage(SessionBegin) name must match kSessionBeginName");

    ClientPacketRelay relay;
    relay.sessionId = 8080;
    relay.stream    = { 0x01, 0x02, 0x03 };

    const AnyMessage relayAny{ relay };
    BAHAMUT_REQUIRE(ToBytesWithHeader(relayAny) == ToBytesWithHeader(relay), "AnyMessage(ClientPacketRelay) bytes must match direct ToBytesWithHeader");

    BAHAMUT_REQUIRE(ToString(relayAny) == kClientPacketRelayName, "AnyMessage(ClientPacketRelay) name must match kClientPacketRelayName");
}

} // namespace

TEST_CASE("IPC retains trade linkshell and social correlation", "[common][ipc][ipc-serialization]")
{
    constexpr std::uint64_t relation = 0x8000000000000043ULL;
    const auto              trade    = FromBytesWithHeader<TradeAccept>(ToBytesWithHeader(TradeAccept{ 4200, relation }));
    REQUIRE(trade.has_value());
    CHECK(trade->relationGroupId == relation);
    const auto cancel = FromBytesWithHeader<TradeSync>(ToBytesWithHeader(TradeSync{ relation, 4200, 4300, true }));
    REQUIRE(cancel.has_value());
    CHECK(cancel->relationGroupId == relation);
    CHECK(cancel->cancel);
    const auto result = FromBytesWithHeader<LinkshellResult>(ToBytesWithHeader(LinkshellResult{ 4200, 3, relation, 19 }));
    REQUIRE(result.has_value());
    CHECK(result->operationId == relation);
    CHECK(result->sessionGeneration == 19);
    const SocialPresenceRequest request{ 4200, 19, relation, { 4300, 4400, 0 } };
    const auto                  presence = FromBytesWithHeader<SocialPresenceRequest>(ToBytesWithHeader(request));
    REQUIRE(presence.has_value());
    CHECK(presence->sessionGeneration == request.sessionGeneration);
    CHECK(presence->requestId == request.requestId);
    CHECK(presence->targetCharacterIds == request.targetCharacterIds);
    const auto reply = FromBytesWithHeader<SocialPresenceResult>(ToBytesWithHeader(SocialPresenceResult{ 4200, 19, relation, { 1, 0, 0 } }));
    REQUIRE(reply.has_value());
    CHECK(reply->requestId == relation);
    CHECK(reply->online == std::vector<std::uint8_t>{ 1, 0, 0 });
    const auto changed = FromBytesWithHeader<SocialBlacklistChanged>(ToBytesWithHeader(SocialBlacklistChanged{ 4200 }));
    REQUIRE(changed.has_value());
    CHECK(changed->sessionId == 4200);
    const auto rosterBytes = ToBytesWithHeader(RetainerRosterChanged{ 4200 });
    CHECK(rosterBytes == std::vector<std::uint8_t>{ static_cast<std::uint8_t>(MessageType::RetainerRosterChanged), 0xE8, 0x20 });
    CHECK(static_cast<std::uint8_t>(MessageType::RetainerRosterChanged) == 35);
    const auto roster = FromBytesWithHeader<RetainerRosterChanged>(rosterBytes);
    REQUIRE(roster.has_value());
    CHECK(roster->sessionId == 4200);
}

namespace
{

struct SessionBeginPrefix
{
    std::uint32_t sessionId;
    bool          isLogin;
    std::uint16_t activeLinkshellCrest;
};

struct SessionEndPrefix
{
    std::uint32_t           sessionId;
    ZoneTransferDestination destination;
};

struct SessionEndConfirmPrefix
{
    std::uint32_t sessionId;
    std::uint16_t errorCode;
    std::uint32_t destinationZone;
};

template <typename Message, typename Prefix>
void CheckLifecycleWireIdentity(const Message& message, const Prefix& oldPrefix)
{
    const auto bytes   = ToBytesWithHeader(message);
    const auto decoded = FromBytesWithHeader<Message>(bytes);
    REQUIRE(decoded.has_value());
    CHECK(decoded->worldRegistrationGeneration == message.worldRegistrationGeneration);
    auto legacy = bahamut::ipc::ToBytes(oldPrefix);
    legacy.insert(legacy.begin(), bytes.front());
    REQUIRE(bytes.size() > legacy.size());
    CHECK_FALSE(FromBytesWithHeader<Message>(legacy).has_value());
    auto truncated = bytes;
    truncated.pop_back();
    CHECK_FALSE(FromBytesWithHeader<Message>(truncated).has_value());
    auto overlong = bytes;
    overlong.push_back(0xEE);
    CHECK_FALSE(FromBytesWithHeader<Message>(overlong).has_value());
}

template <typename Message>
void CheckLifecycleAirshipContext(Message message, const AirshipTransferContext& context)
{
    INFO(bahamut::ipc::ToString(bahamut::ipc::kMessageTypeV<Message>));
    REQUIRE(!bahamut::ipc::HasAirshipTransferContext(message.airshipTransfer));
    const auto absentBytes = ToBytesWithHeader(message);
    const auto absent      = FromBytesWithHeader<Message>(absentBytes);
    REQUIRE(absent.has_value());
    REQUIRE(!bahamut::ipc::HasAirshipTransferContext(absent->airshipTransfer));

    // Missing required trailing fields must fail strict aggregate decoding.
    const auto contextBytes = bahamut::ipc::ToBytes(AirshipTransferContext{}).size();
    REQUIRE(absentBytes.size() > contextBytes);
    auto oldLayout = absentBytes;
    oldLayout.resize(absentBytes.size() - contextBytes);
    REQUIRE(!FromBytesWithHeader<Message>(oldLayout).has_value());

    message.airshipTransfer      = context;
    const auto oldIdentityLayout = ToBytesWithHeader(message);
    message.requestId            = { 0xFEDCBA9876543210ULL, 0x8123456789ABCDEFULL };
    const auto bytes             = ToBytesWithHeader(message);
    const auto decoded           = FromBytesWithHeader<Message>(bytes);
    REQUIRE(decoded.has_value());
    REQUIRE(decoded->sessionId == message.sessionId);
    REQUIRE(decoded->airshipTransfer == context);
    REQUIRE(decoded->requestId == message.requestId);
    auto withoutRequest = oldIdentityLayout;
    auto suffixSize     = ToBytes(ZoneRequestId{}).size();
    if constexpr (std::is_same_v<Message, WorldRequestZoneChange>)
    {
        struct WorldGenerationSuffix
        {
            std::uint64_t generation = 0;
        };

        suffixSize += ToBytes(WorldGenerationSuffix{}).size();
    }
    withoutRequest.resize(withoutRequest.size() - suffixSize);
    REQUIRE_FALSE(FromBytesWithHeader<Message>(withoutRequest).has_value());

    auto truncated = bytes;
    truncated.pop_back();
    REQUIRE(!FromBytesWithHeader<Message>(truncated).has_value());
    auto overlong = bytes;
    overlong.push_back(0xEE);
    REQUIRE(!FromBytesWithHeader<Message>(overlong).has_value());
}

} // namespace

TEST_CASE("lifecycle airship context round-trips full width and rejects the old layout", "[common][ipc][session][ipc-serialization]")
{
    const AirshipTransferContext context{
        0xFEDCBA98U,
        0xFEDCBA9876543210ULL,
        0x8123456789ABCDEFULL,
        0xF123456789ABCDEFULL,
        0x923456789ABCDEF0ULL,
        0xE23456789ABCDEF1ULL
    };
    constexpr std::uint64_t generation = 0xFEDCBA9876543210ULL;
    SECTION("WorldRequestZoneChange")
    {
        CheckLifecycleAirshipContext(WorldRequestZoneChange{ context.characterId, MakeZoneTransferDestination(), generation }, context);
    }
    SECTION("SessionBegin")
    {
        CheckLifecycleAirshipContext(SessionBegin{ context.characterId, true, 0x1234, generation }, context);
    }
    SECTION("SessionBeginConfirm")
    {
        CheckLifecycleAirshipContext(SessionBeginConfirm{ context.characterId, 0 }, context);
    }
    SECTION("SessionEnd")
    {
        CheckLifecycleAirshipContext(SessionEnd{ context.characterId, MakeZoneTransferDestination(), generation }, context);
    }
    SECTION("SessionEndConfirm")
    {
        CheckLifecycleAirshipContext(SessionEndConfirm{ context.characterId, 0, 1001, generation }, context);
    }
    SECTION("WorldError")
    {
        CheckLifecycleAirshipContext(WorldError{ context.characterId, bahamut::ipc::kWorldErrorZoneChangeAirshipRefused, generation }, context);
    }
}

TEST_CASE("airship transfer context validates the pending identity", "[common][ipc][session][ipc-serialization]")
{
    const AirshipTransferContext context{ 4200, 0, 1, 1, 1, 0 };
    INFO("Either word can make a 128-bit ID nonzero; every identity component is required");
    REQUIRE(bahamut::ipc::ValidAirshipTransferContext(context, 4200));
    REQUIRE(!bahamut::ipc::ValidAirshipTransferContext(context, 4300));
    auto invalid           = context;
    invalid.bookingIdWord0 = 0;
    invalid.bookingIdWord1 = 0;
    REQUIRE(!bahamut::ipc::ValidAirshipTransferContext(invalid, 4200));
    invalid                         = context;
    invalid.pendingOperationIdWord0 = 0;
    invalid.pendingOperationIdWord1 = 0;
    REQUIRE(!bahamut::ipc::ValidAirshipTransferContext(invalid, 4200));
    invalid                = context;
    invalid.pendingVersion = 0;
    REQUIRE(!bahamut::ipc::ValidAirshipTransferContext(invalid, 4200));
    const AirshipTransferContext otherWords{ 4200, 1, 0, 1, 0, 1 };
    REQUIRE(bahamut::ipc::ValidAirshipTransferContext(otherWords, 4200));
}

TEST_CASE("lifecycle IPC identity refuses missing truncated and trailing fields", "[common][ipc][session][ipc-serialization]")
{
    constexpr std::uint64_t generation = 0xFEDCBA9876543210ULL;
    SECTION("SessionBegin")
    {
        CheckLifecycleWireIdentity(SessionBegin{ 111, true, 0x1234, generation }, SessionBeginPrefix{ 111, true, 0x1234 });
    }
    SECTION("SessionEnd")
    {
        const auto destination = MakeZoneTransferDestination();
        CheckLifecycleWireIdentity(SessionEnd{ 444, destination, generation }, SessionEndPrefix{ 444, destination });
    }
    SECTION("SessionEndConfirm")
    {
        CheckLifecycleWireIdentity(SessionEndConfirm{ 555, 0, 777, generation }, SessionEndConfirmPrefix{ 555, 0, 777 });
    }
}

TEST_CASE("ClientBoundPackets carries the unsolicited marker as its last byte", "[common][ipc][ipc-serialization]")
{
    ClientBoundPackets reply;
    reply.sessionId   = 1234;
    reply.stream      = { 0x10, 0x20, 0x30 };
    reply.unsolicited = true;
    CHECK(bahamut::ipc::ToBytes(reply) == std::vector<std::uint8_t>{ 0xD2, 0x09, 0x03, 0x10, 0x20, 0x30, 0x01 });
    reply.unsolicited = false;
    CHECK(bahamut::ipc::ToBytes(reply) == std::vector<std::uint8_t>{ 0xD2, 0x09, 0x03, 0x10, 0x20, 0x30, 0x00 });
    reply.unsolicited  = true;
    const auto decoded = FromBytesWithHeader<ClientBoundPackets>(ToBytesWithHeader(reply));
    REQUIRE(decoded.has_value());
    CHECK(decoded->unsolicited);
}

TEST_CASE("admission status rides only the lifecycle messages", "[common][ipc][session][ipc-serialization]")
{
    const bahamut::ipc::AdmissionStatus admissionStatus{ { 1, 2 }, { 3, 4 }, 5, 6 };
    SessionBegin                        begin{ 4200, true };
    begin.admissionStatus = admissionStatus;
    const auto decoded    = FromBytesWithHeader<SessionBegin>(ToBytesWithHeader(begin));
    REQUIRE(decoded.has_value());
    CHECK(decoded->admissionStatus == admissionStatus);
    CHECK_FALSE(decoded->sourceAdmissionStatus.Valid());
    // Unrelated messages keep their pre-barrier wire layout.
    const MapAdmissionRelease release{ 4200, { 1, 2 }, { 3, 4 } };
    const auto                releaseRoundTrip = FromBytesWithHeader<MapAdmissionRelease>(ToBytesWithHeader(release));
    REQUIRE(releaseRoundTrip.has_value());
    CHECK(releaseRoundTrip->barrier == release.barrier);
    CHECK(releaseRoundTrip->incarnation == release.incarnation);
    CHECK(ToBytesWithHeader(MapDrainPendingSends{ 4200 }) ==
          std::vector<std::uint8_t>{ static_cast<std::uint8_t>(MessageType::MapDrainPendingSends), 0xE8, 0x20 });
}

namespace
{

const bahamut::ipc::PeerNonce kEnvelopeNonce{ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
const bahamut::ipc::PeerNonce kEnvelopePeer{ 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31 };

std::vector<std::uint8_t> HelloVector()
{
    return {
        0x42, 0x49, 0x50, 0x43, 1, 0, 0x30, 0, 0x11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x2A, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15
    };
}

bahamut::ipc::IpcScope EnvelopePeerScope()
{
    return { bahamut::ipc::MessageScope::Peer, 0, 0, 0, kEnvelopePeer };
}

bahamut::ipc::IpcScope EnvelopeSessionScope()
{
    return { bahamut::ipc::MessageScope::Session, 1234, 0xFEDCBA9876543210ULL, 0x8123456789ABCDEFULL, kEnvelopePeer };
}

std::vector<std::uint8_t> ReplaceEnvelopeBody(
    std::vector<std::uint8_t> frame, const std::vector<std::uint8_t>& body)
{
    frame.resize(48);
    for (std::size_t index = 0; index < 4; ++index)
    {
        frame[8 + index] = static_cast<std::uint8_t>(body.size() >> (8 * index));
    }
    frame.insert(frame.end(), body.begin(), body.end());
    return frame;
}

} // namespace

TEST_CASE("IPC v1 envelope pins byte vectors and scope classification", "[common][ipc][ipc-serialization]")
{
    using namespace bahamut::ipc;
    const IpcScope bootstrap{ MessageScope::Bootstrap };
    const auto     hello = EncodeEnvelope(bootstrap, PeerHello{ kEnvelopeNonce });
    REQUIRE(hello.has_value());
    CHECK(hello->size() == 65);
    CHECK(*hello == HelloVector());
    const auto decodedHello = DecodeEnvelope(*hello);
    REQUIRE(decodedHello.has_value());
    CHECK(decodedHello->scope == bootstrap);
    CHECK(std::get<PeerHello>(decodedHello->message).mapNonce == kEnvelopeNonce);

    const std::array<AnyMessage, 3> controls{
        PeerChallenge{ kEnvelopeNonce, kEnvelopePeer }, PeerReady{ kEnvelopeNonce, kEnvelopePeer }, PeerEstablished{ kEnvelopeNonce, kEnvelopePeer }
    };
    for (std::size_t index = 0; index < controls.size(); ++index)
    {
        auto expected = HelloVector();
        expected[8]   = 33;
        expected[48]  = static_cast<std::uint8_t>(0x2B + index);
        expected.insert(expected.end(), kEnvelopePeer.begin(), kEnvelopePeer.end());
        const auto encoded = EncodeEnvelope(bootstrap, controls[index]);
        REQUIRE(encoded.has_value());
        CHECK(encoded->size() == 81);
        CHECK(*encoded == expected);
        const auto decoded = DecodeEnvelope(expected);
        REQUIRE(decoded.has_value());
        CHECK(EncodeEnvelope(decoded->scope, decoded->message) == encoded);
    }

    const ClientBoundPackets        packets{ 1234, { 0x10, 0x20, 0x30 }, true };
    const std::vector<std::uint8_t> packetVector{
        0x42, 0x49, 0x50, 0x43, 1, 2, 0x30, 0, 8, 0, 0, 0, 0xD2, 4, 0, 0, 0x10, 0x32, 0x54, 0x76, 0x98, 0xBA, 0xDC, 0xFE, 0xEF, 0xCD, 0xAB, 0x89, 0x67, 0x45, 0x23, 0x81, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 0x18, 0xD2, 9, 3, 0x10, 0x20, 0x30, 1
    };
    CHECK(EncodeEnvelope(EnvelopeSessionScope(), packets) == packetVector);
    const auto decodedPackets = DecodeEnvelope(packetVector);
    REQUIRE(decodedPackets.has_value());
    CHECK(decodedPackets->scope == EnvelopeSessionScope());
    CHECK(std::get<ClientBoundPackets>(decodedPackets->message).stream == packets.stream);
    CHECK(std::vector<std::uint8_t>(packetVector.begin() + 48, packetVector.end()) == ToBytesWithHeader(packets));
    SessionBegin begin{ 1234, true, 0, EnvelopeSessionScope().worldRegistrationGeneration };
    const auto   encodedBegin = EncodeEnvelope(EnvelopeSessionScope(), begin);
    REQUIRE(encodedBegin.has_value());
    REQUIRE(DecodeEnvelope(*encodedBegin).has_value());

    const std::array<std::string_view, 51> names{
        "EmptyStruct", "SessionBegin", "SessionBeginConfirm", "SessionEnd", "SessionEndConfirm", "WorldRequestZoneChange", "MapDrainPendingSends", "WorldError", "PartyInvite", "PartyModify", "PartyLeave", "PartySync", "GroupInviteResult", "CreateLinkshell", "ModifyLinkshell", "DeleteLinkshell", "LinkshellChange", "LinkshellInvite", "LinkshellInviteCancel", "LinkshellLeave", "LinkshellRankChange", "LinkshellResult", "ClientPacketRelay", "ClientBoundPackets", "Heartbeat", "SessionLinkDead", "TradeOffer", "TradeCancel", "TradeSync", "TradeAccept", "LinkshellPlate", "SocialPresenceRequest", "SocialPresenceResult", "SocialBlacklistChanged", "RetainerRosterChanged", "MapAdmissionQuery", "MapAdmissionChallenge", "MapAdmissionConfirm", "MapAdmissionState", "MapAdmissionClosePublished", "MapAdmissionRelease", "PeerHello", "PeerChallenge", "PeerReady", "PeerEstablished", "PlayerSearchPeerCollectRequest", "PlayerSearchPeerCollectResult", "RecruitmentStatusCommand", "RecruitmentStatusResult", "TrustAdd", "TrustRemove"
    };
    CHECK(kMessageTypeNames.size() == names.size());
    for (std::size_t index = 0; index < names.size(); ++index)
    {
        const auto id   = index + 1;
        const auto type = static_cast<MessageType>(id);
        INFO(id);
        CHECK(ToString(type) == names[index]);
        const MessageScope expected = id == 1 ? MessageScope::Invalid : (id >= 42 && id <= 45)                                       ? MessageScope::Bootstrap
                                                                    : (id == 25 || (id >= 36 && id <= 41) || (id >= 46 && id <= 49)) ? MessageScope::Peer
                                                                                                                                     : MessageScope::Session;
        CHECK(ScopeOf(type) == expected);
    }
    CHECK(ScopeOf(MessageType::Unknown) == MessageScope::Invalid);
    CHECK(ScopeOf(static_cast<MessageType>(255)) == MessageScope::Invalid);

    PlayerSearchPeerCollectRequest request{ 999, 0x8000000000000043ULL, { 1234, 4567 }, std::vector<std::uint8_t>(264), std::string(70, 'N') };
    const auto                     requestFrame = EncodeEnvelope(EnvelopePeerScope(), request);
    REQUIRE(requestFrame.has_value());
    CHECK(std::vector<std::uint8_t>(requestFrame->begin() + 48, requestFrame->end()) == ToBytesWithHeader(request));
    const auto decodedRequest = DecodeEnvelope(*requestFrame);
    REQUIRE(decodedRequest.has_value());
    const auto& requestCopy = std::get<PlayerSearchPeerCollectRequest>(decodedRequest->message);
    CHECK(requestCopy.queryId == request.queryId);
    CHECK(requestCopy.requesterName == request.requesterName);
    CHECK(requestCopy.targetCharacterIds == request.targetCharacterIds);
    CHECK(requestCopy.searchFilters == request.searchFilters);

    const PlayerSearchPeerCollectRequest minimalRequest{ 1, 2, { 3 }, std::vector<std::uint8_t>(264), "R" };
    std::vector<std::uint8_t>            requestVector{ 0x2E, 1, 2, 1, 3, 0x88, 2 };
    requestVector.insert(requestVector.end(), 264, 0);
    requestVector.insert(requestVector.end(), { 1, 'R' });
    const auto minimalRequestFrame = EncodeEnvelope(EnvelopePeerScope(), minimalRequest);
    REQUIRE(minimalRequestFrame.has_value());
    CHECK(std::vector<std::uint8_t>(minimalRequestFrame->begin() + 48, minimalRequestFrame->end()) == requestVector);
    REQUIRE(DecodeEnvelope(ReplaceEnvelopeBody(*minimalRequestFrame, requestVector)).has_value());
    const auto failedResult = EncodeEnvelope(EnvelopePeerScope(), PlayerSearchPeerCollectResult{ 1, 2, true, {} });
    REQUIRE(failedResult.has_value());
    CHECK(std::vector<std::uint8_t>(failedResult->begin() + 48, failedResult->end()) ==
          std::vector<std::uint8_t>{ 0x2F, 1, 2, 1, 0 });
    REQUIRE(DecodeEnvelope(*failedResult).has_value());

    bahamut::protocol::game::support::PlayerSearchResult row;
    row.name        = std::string(70, 'N');
    row.comment     = std::string(700, 'C');
    row.status      = 0x8123;
    row.currentZone = 0xFEDC;
    row.classLevels.fill(50);
    row.jobClasses.fill(20);
    row.characterId = 0xFEDCBA98;
    PlayerSearchPeerCollectResult result{ 999, request.queryId, false, { row } };
    const auto                    resultFrame = EncodeEnvelope(EnvelopePeerScope(), result);
    REQUIRE(resultFrame.has_value());
    CHECK(std::vector<std::uint8_t>(resultFrame->begin() + 48, resultFrame->end()) == ToBytesWithHeader(result));
    const auto decodedResult = DecodeEnvelope(*resultFrame);
    REQUIRE(decodedResult.has_value());
    const auto& resultCopy = std::get<PlayerSearchPeerCollectResult>(decodedResult->message);
    REQUIRE(resultCopy.searchRows.size() == 1);
    CHECK(ToBytes(resultCopy) == ToBytes(result));
    SocialPresenceResult final{ 1234, 19, 23, {}, true, false, { row } };
    const auto           finalFrame = EncodeEnvelope(EnvelopeSessionScope(), final);
    REQUIRE(finalFrame.has_value());
    const auto decodedFinal = DecodeEnvelope(*finalFrame);
    REQUIRE(decodedFinal.has_value());
    CHECK(ToBytes(std::get<SocialPresenceResult>(decodedFinal->message)) == ToBytes(final));
    request.targetCharacterIds.clear();
    REQUIRE(EncodeEnvelope(EnvelopePeerScope(), request).has_value());
}

TEST_CASE("IPC v1 envelope rejects malformed and legacy input", "[common][ipc][ipc-serialization]")
{
    using namespace bahamut::ipc;
    const auto hello = HelloVector();
    for (std::size_t length = 0; length < hello.size(); ++length)
    {
        INFO(length);
        CHECK_FALSE(DecodeEnvelope(std::span(hello).first(length)).has_value());
    }
    for (const auto [offset, byte] : std::array<std::pair<std::size_t, std::uint8_t>, 15>{ { { 0, 0 }, { 4, 0 }, { 4, 2 }, { 5, 3 }, { 5, 1 }, { 6, 47 }, { 6, 49 }, { 7, 1 }, { 8, 0 }, { 8, 16 }, { 8, 18 }, { 48, 0 }, { 48, 1 }, { 48, 255 }, { 48, 25 } } })
    {
        auto invalid    = hello;
        invalid[offset] = byte;
        CHECK_FALSE(DecodeEnvelope(invalid).has_value());
    }
    for (const std::size_t offset : { 12, 16, 24, 32 })
    {
        auto invalid    = hello;
        invalid[offset] = 1;
        CHECK_FALSE(DecodeEnvelope(invalid).has_value());
    }
    auto invalid = hello;
    invalid.push_back(0);
    CHECK_FALSE(DecodeEnvelope(invalid).has_value());
    invalid = hello;
    std::fill(invalid.begin() + 8, invalid.begin() + 12, 0xFF);
    CHECK_FALSE(DecodeEnvelope(invalid).has_value());
    invalid.resize(kEnvelopeMaxBytes + 1);
    CHECK_FALSE(DecodeEnvelope(invalid).has_value());
    invalid = hello;
    std::fill(invalid.begin() + 49, invalid.end(), 0);
    CHECK_FALSE(DecodeEnvelope(invalid).has_value());
    auto helloBody = std::vector<std::uint8_t>(hello.begin() + 48, hello.end());
    helloBody.push_back(0);
    CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(hello, helloBody)).has_value());
    for (const auto type : { 0x2B, 0x2C, 0x2D })
    {
        auto control = hello;
        control[8]   = 33;
        control[48]  = static_cast<std::uint8_t>(type);
        control.insert(control.end(), kEnvelopePeer.begin(), kEnvelopePeer.end());
        REQUIRE(DecodeEnvelope(control).has_value());
        CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(control,
                                                       std::vector<std::uint8_t>(control.begin() + 48, control.end() - 1)))
                        .has_value());
        auto controlBody = std::vector<std::uint8_t>(control.begin() + 48, control.end());
        controlBody.push_back(0);
        CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(control, controlBody)).has_value());
        auto zero = control;
        std::fill(zero.begin() + 49, zero.begin() + 65, 0);
        CHECK_FALSE(DecodeEnvelope(zero).has_value());
        std::fill(control.begin() + 65, control.end(), 0);
        CHECK_FALSE(DecodeEnvelope(control).has_value());
    }
    CHECK_FALSE(EncodeEnvelope({}, PeerHello{ kEnvelopeNonce }).has_value());
    CHECK_FALSE(EncodeEnvelope({ MessageScope::Bootstrap }, PeerHello{}).has_value());
    CHECK_FALSE(EncodeEnvelope({ MessageScope::Bootstrap }, PeerReady{ kEnvelopeNonce, {} }).has_value());

    const auto packets = EncodeEnvelope(EnvelopeSessionScope(), ClientBoundPackets{ 1234, { 1, 2, 3 } });
    REQUIRE(packets.has_value());
    REQUIRE(DecodeEnvelope(*packets).has_value());
    for (const auto [offset, count] : std::array<std::pair<std::size_t, std::size_t>, 4>{ { { 12, 4 }, { 16, 8 }, { 24, 8 }, { 32, 16 } } })
    {
        invalid = *packets;
        std::fill_n(invalid.begin() + static_cast<std::ptrdiff_t>(offset), count, 0);
        CHECK_FALSE(DecodeEnvelope(invalid).has_value());
    }
    invalid = *packets;
    invalid[12] ^= 1;
    CHECK_FALSE(DecodeEnvelope(invalid).has_value());
    invalid    = *packets;
    invalid[5] = 1;
    CHECK_FALSE(DecodeEnvelope(invalid).has_value());
    invalid     = *packets;
    invalid[48] = 25;
    CHECK_FALSE(DecodeEnvelope(invalid).has_value());
    CHECK_FALSE(DecodeEnvelope(ToBytesWithHeader(ClientBoundPackets{ 1234, {} })).has_value());
    CHECK_FALSE(DecodeEnvelope(ToBytesWithHeader(PeerHello{ kEnvelopeNonce })).has_value());
    CHECK_FALSE(DecodeEnvelope(*packets, 80).has_value());
    CHECK_FALSE(DecodeEnvelope(*packets, kEnvelopeMaxBytes + 1).has_value());
    CHECK_FALSE(EncodeEnvelope(EnvelopeSessionScope(), ClientBoundPackets{ 1234, {} }, 80).has_value());
    CHECK_FALSE(EncodeEnvelope(EnvelopeSessionScope(), ClientBoundPackets{ 1234, {} }, kEnvelopeMaxBytes + 1).has_value());
    CHECK_FALSE(EncodeEnvelope(EnvelopeSessionScope(), ClientBoundPackets{ 999, {} }).has_value());
    CHECK_FALSE(EncodeEnvelope(EnvelopeSessionScope(), EmptyStruct{}).has_value());
    auto begin = EncodeEnvelope(EnvelopeSessionScope(), SessionBegin{ 1234, true, 0, EnvelopeSessionScope().worldRegistrationGeneration });
    REQUIRE(begin.has_value());
    (*begin)[16] ^= 1;
    CHECK_FALSE(DecodeEnvelope(*begin).has_value());
    auto normalBody = ToBytesWithHeader(ClientBoundPackets{ 1234, { 1, 2, 3 } });
    normalBody.pop_back();
    CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(*packets, normalBody)).has_value());
    normalBody = ToBytesWithHeader(ClientBoundPackets{ 1234, { 1, 2, 3 } });
    normalBody.push_back(0);
    CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(*packets, normalBody)).has_value());

    const auto peerFrame = EncodeEnvelope(EnvelopePeerScope(), Heartbeat{});
    REQUIRE(peerFrame.has_value());
    REQUIRE(DecodeEnvelope(*peerFrame).has_value());
    for (const std::size_t offset : { 12, 16, 24 })
    {
        invalid         = *peerFrame;
        invalid[offset] = 1;
        CHECK_FALSE(DecodeEnvelope(invalid).has_value());
    }
    invalid = *peerFrame;
    std::fill(invalid.begin() + 32, invalid.begin() + 48, 0);
    CHECK_FALSE(DecodeEnvelope(invalid).has_value());
    CHECK(EncodeEnvelope({ MessageScope::Bootstrap }, PeerHello{ kEnvelopeNonce }, 81) == hello);

    PlayerSearchPeerCollectRequest request{ 1, 1, {}, std::vector<std::uint8_t>(264), "Requester" };
    const auto                     requestFrame = EncodeEnvelope(EnvelopePeerScope(), request);
    REQUIRE(requestFrame.has_value());
    for (const std::size_t size : { 263, 265 })
    {
        request.searchFilters.resize(size);
        CHECK_FALSE(EncodeEnvelope(EnvelopePeerScope(), request).has_value());
        CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(*requestFrame, ToBytesWithHeader(request))).has_value());
    }
    request.searchFilters.assign(264, 0);
    request.searchFilters[0] = 1;
    CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(*requestFrame, ToBytesWithHeader(request))).has_value());
    request.searchFilters[0] = 0;
    request.queryId          = 0;
    CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(*requestFrame, ToBytesWithHeader(request))).has_value());
    request.queryId   = 1;
    request.sessionId = 0;
    CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(*requestFrame, ToBytesWithHeader(request))).has_value());
    for (const std::vector<std::uint8_t> body : {
             std::vector<std::uint8_t>{ 46, 1, 1, 0xFF, 0xFF, 0xFF, 0xFF, 0x0F },
             std::vector<std::uint8_t>{ 46, 1, 1, 0xFF, 0xFF, 0xFF, 0xFF, 0x10 },
             std::vector<std::uint8_t>{ 46, 1, 0x80 },
             std::vector<std::uint8_t>{ 46, 0x81, 0, 1, 0 },
             std::vector<std::uint8_t>{ 46, 1, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 2 },
             std::vector<std::uint8_t>{ 47, 1, 1, 2, 0 },
             std::vector<std::uint8_t>{ 47, 1, 1, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0x0F },
             std::vector<std::uint8_t>{ 47, 1, 1, 0, 1, 0xFF, 0xFF, 0xFF, 0xFF, 0x0F } })
    {
        CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(*requestFrame, body)).has_value());
    }
    PlayerSearchPeerCollectResult result{ 1, 1, false, {} };
    const auto                    resultFrame = EncodeEnvelope(EnvelopePeerScope(), result);
    REQUIRE(resultFrame.has_value());
    result.queryId = 0;
    CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(*resultFrame, ToBytesWithHeader(result))).has_value());
    result.queryId   = 1;
    result.sessionId = 0;
    CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(*resultFrame, ToBytesWithHeader(result))).has_value());
    result.sessionId = 1;
    invalid          = *resultFrame;
    invalid.push_back(0);
    CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(invalid,
                                                   std::vector<std::uint8_t>(invalid.begin() + 48, invalid.end())))
                    .has_value());
    result.searchRows.resize(1);
    const auto rowFrame = EncodeEnvelope(EnvelopePeerScope(), result);
    REQUIRE(rowFrame.has_value());
    result.searchFailed = true;
    CHECK_FALSE(EncodeEnvelope(EnvelopePeerScope(), result).has_value());
    CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(*rowFrame, ToBytesWithHeader(result))).has_value());
    result.searchFailed = false;
    auto body           = ToBytesWithHeader(result);
    body.pop_back();
    CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(*rowFrame, body)).has_value());
    body.resize(body.size() - result.searchRows[0].jobClasses.size() - 1);
    CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(*rowFrame, body)).has_value());
    const SocialPresenceResult scopedFinal{ 1234, 1, 1, {}, true, false, {} };
    const auto                 finalFrame = EncodeEnvelope(EnvelopeSessionScope(), scopedFinal);
    REQUIRE(finalFrame.has_value());
    auto finalBody = ToBytesWithHeader(scopedFinal);
    finalBody.pop_back();
    finalBody.insert(finalBody.end(), { 0xFF, 0xFF, 0xFF, 0xFF, 0x0F });
    CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(*finalFrame, finalBody)).has_value());
    result.searchRows[0].comment.assign(kEnvelopeMaxBytes, 'C');
    CHECK_FALSE(EncodeEnvelope(EnvelopePeerScope(), result).has_value());
    ClientBoundPackets boundary{ 1234, std::vector<std::uint8_t>(kEnvelopeMaxBytes - 56), false };
    const auto         boundaryFrame = EncodeEnvelope(EnvelopeSessionScope(), boundary);
    REQUIRE(boundaryFrame.has_value());
    CHECK(boundaryFrame->size() == kEnvelopeMaxBytes);
    REQUIRE(DecodeEnvelope(*boundaryFrame).has_value());
    CHECK_FALSE(DecodeEnvelope(*boundaryFrame, kEnvelopeMaxBytes - 1).has_value());
    boundary.stream.push_back(0);
    CHECK_FALSE(EncodeEnvelope(EnvelopeSessionScope(), boundary).has_value());
}

namespace
{

bahamut::ipc::RecruitmentStatusCommand MakeRecruitmentStatusCommand()
{
    using namespace bahamut::ipc;
    return { 0xFEDCBA9876543210ULL, kRecruitmentStatusAcceptance, 0x8123456789ABCDEFULL, kRecruitmentStatusPoster | kRecruitmentStatusApplicant, { 0xFEDCBA98, 0x8000000000000001ULL, 0xFFFFFFFFFFFFFFFFULL }, { 0x81234567, 0xFEDCBA9876543211ULL, 0x8123456789ABCDE1ULL }, kRecruitmentStatusAcquire };
}

bahamut::ipc::RecruitmentStatusResult MakeRecruitmentStatusResult(
    const bahamut::ipc::RecruitmentStatusCommand& command, std::uint8_t status)
{
    using namespace bahamut::ipc;
    RecruitmentStatusResult result{
        command.operationId, command.stage, command.listingKey, command.targetRoles, command.poster, command.applicant, status
    };
    if (status == kRecruitmentStatusRestricted)
    {
        result.restrictedRoles = command.targetRoles;
    }
    if (status == kRecruitmentStatusHeld || status == kRecruitmentStatusRestricted)
    {
        result.posterLocalGeneration    = (command.targetRoles & kRecruitmentStatusPoster) != 0 ? 0xFFFFFFFFFFFFFFFEULL : 0;
        result.applicantLocalGeneration = (command.targetRoles & kRecruitmentStatusApplicant) != 0 ? 0x8000000000000002ULL : 0;
    }
    return result;
}

} // namespace

TEST_CASE("recruitment status controls preserve complete identities", "[common][ipc][ipc-serialization]")
{
    using namespace bahamut::ipc;
    CHECK(static_cast<std::uint8_t>(MessageType::RecruitmentStatusCommand) == 48);
    CHECK(static_cast<std::uint8_t>(MessageType::RecruitmentStatusResult) == 49);
    CHECK(kRecruitmentStatusAcceptance == 1);
    CHECK(kRecruitmentStatusFinalJoin == 2);
    CHECK(kRecruitmentStatusPartyInvite == 3);
    CHECK(ScopeOf(MessageType::RecruitmentStatusCommand) == MessageScope::Peer);
    CHECK(ScopeOf(MessageType::RecruitmentStatusResult) == MessageScope::Peer);
    for (const auto stage : { kRecruitmentStatusAcceptance, kRecruitmentStatusFinalJoin, kRecruitmentStatusPartyInvite })
    {
        for (const std::uint8_t roles : { std::uint8_t{ 1 }, std::uint8_t{ 2 }, std::uint8_t{ 3 } })
        {
            for (const auto phase : { kRecruitmentStatusAcquire, kRecruitmentStatusRelease })
            {
                auto command        = MakeRecruitmentStatusCommand();
                command.stage       = stage;
                command.targetRoles = roles;
                command.phase       = phase;
                REQUIRE(ValidRecruitmentStatusCommand(command));
                const auto frame = EncodeEnvelope(EnvelopePeerScope(), command);
                REQUIRE(frame.has_value());
                CHECK(std::vector<std::uint8_t>(frame->begin() + kEnvelopeHeaderBytes, frame->end()) ==
                      ToBytesWithHeader(command));
                const auto decoded = DecodeEnvelope(*frame);
                REQUIRE(decoded.has_value());
                CHECK(decoded->scope == EnvelopePeerScope());
                CHECK(std::get<RecruitmentStatusCommand>(decoded->message) == command);
                for (const auto status : { kRecruitmentStatusHeld, kRecruitmentStatusRestricted, kRecruitmentStatusUnavailable, kRecruitmentStatusReleased })
                {
                    const auto result = MakeRecruitmentStatusResult(command, status);
                    REQUIRE(ValidRecruitmentStatusResult(result));
                    CHECK(RecruitmentStatusResultMatchesCommand(result, command));
                    const auto resultFrame = EncodeEnvelope(EnvelopePeerScope(), result);
                    REQUIRE(resultFrame.has_value());
                    CHECK(std::vector<std::uint8_t>(resultFrame->begin() + kEnvelopeHeaderBytes, resultFrame->end()) ==
                          ToBytesWithHeader(result));
                    const auto decodedResult = DecodeEnvelope(*resultFrame);
                    REQUIRE(decodedResult.has_value());
                    CHECK(decodedResult->scope == EnvelopePeerScope());
                    CHECK(std::get<RecruitmentStatusResult>(decodedResult->message) == result);
                    if (status == kRecruitmentStatusRestricted)
                    {
                        for (const auto restrictedRoles : { kRecruitmentStatusPoster, kRecruitmentStatusApplicant })
                        {
                            if ((restrictedRoles & roles) != 0)
                            {
                                auto subset            = result;
                                subset.restrictedRoles = restrictedRoles;
                                REQUIRE(ValidRecruitmentStatusResult(subset));
                                const auto subsetFrame = EncodeEnvelope(EnvelopePeerScope(), subset);
                                REQUIRE(subsetFrame.has_value());
                                REQUIRE(DecodeEnvelope(*subsetFrame).has_value());
                            }
                        }
                    }
                }
            }
        }
    }
    const ClientPacketRelay relay{ 4200, { 0x10, 0x20 }, true };
    CHECK(ToBytesWithHeader(relay) == std::vector<std::uint8_t>{ 23, 0xE8, 0x20, 2, 0x10, 0x20, 1 });
    CHECK(ToBytesWithHeader(MapDrainPendingSends{ 4200 }) == std::vector<std::uint8_t>{ 7, 0xE8, 0x20 });
    const auto search = EncodeEnvelope(EnvelopePeerScope(), PlayerSearchPeerCollectResult{ 1, 2, true, {} });
    REQUIRE(search.has_value());
    CHECK(std::vector<std::uint8_t>(search->begin() + kEnvelopeHeaderBytes, search->end()) ==
          std::vector<std::uint8_t>{ 47, 1, 2, 1, 0 });
}

TEST_CASE("recruitment status controls reject invalid scope and roles", "[common][ipc][ipc-serialization]")
{
    using namespace bahamut::ipc;
    const auto command      = MakeRecruitmentStatusCommand();
    const auto result       = MakeRecruitmentStatusResult(command, kRecruitmentStatusHeld);
    const auto commandFrame = EncodeEnvelope(EnvelopePeerScope(), command);
    const auto resultFrame  = EncodeEnvelope(EnvelopePeerScope(), result);
    REQUIRE(commandFrame.has_value());
    REQUIRE(resultFrame.has_value());
    const auto reject = [&](const auto& message)
    {
        using T = std::decay_t<decltype(message)>;
        if constexpr (std::is_same_v<T, RecruitmentStatusCommand>)
        {
            CHECK_FALSE(ValidRecruitmentStatusCommand(message));
        }
        else
        {
            CHECK_FALSE(ValidRecruitmentStatusResult(message));
        }
        CHECK_FALSE(EncodeEnvelope(EnvelopePeerScope(), message).has_value());
        CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(*commandFrame, ToBytesWithHeader(message))).has_value());
    };
    const auto rejectContext = [&](auto message)
    {
        auto invalid        = message;
        invalid.operationId = 0;
        reject(invalid);
        invalid            = message;
        invalid.listingKey = 0;
        reject(invalid);
        for (const std::uint8_t stage : { std::uint8_t{ 0 }, std::uint8_t{ 4 }, std::uint8_t{ 255 } })
        {
            invalid       = message;
            invalid.stage = stage;
            reject(invalid);
        }
        for (const std::uint8_t roles : { std::uint8_t{ 0 }, std::uint8_t{ 4 }, std::uint8_t{ 255 } })
        {
            invalid             = message;
            invalid.targetRoles = roles;
            reject(invalid);
        }
        for (const bool poster : { false, true })
        {
            invalid                                                 = message;
            (poster ? invalid.poster : invalid.applicant).sessionId = 0;
            reject(invalid);
            invalid                                                                   = message;
            (poster ? invalid.poster : invalid.applicant).worldRegistrationGeneration = 0;
            reject(invalid);
            invalid                                                            = message;
            (poster ? invalid.poster : invalid.applicant).attachmentGeneration = 0;
            reject(invalid);
        }
        invalid                     = message;
        invalid.applicant.sessionId = invalid.poster.sessionId;
        reject(invalid);
    };
    rejectContext(command);
    rejectContext(result);
    for (const std::uint8_t phase : { std::uint8_t{ 0 }, std::uint8_t{ 3 }, std::uint8_t{ 255 } })
    {
        auto invalid  = command;
        invalid.phase = phase;
        reject(invalid);
    }
    for (const std::uint8_t status : { std::uint8_t{ 0 }, std::uint8_t{ 5 }, std::uint8_t{ 255 } })
    {
        auto invalid   = result;
        invalid.status = status;
        reject(invalid);
    }
    for (const std::uint8_t roles : { std::uint8_t{ 1 }, std::uint8_t{ 2 }, std::uint8_t{ 3 } })
    {
        auto split        = command;
        split.targetRoles = roles;
        for (const auto status : { kRecruitmentStatusHeld, kRecruitmentStatusRestricted, kRecruitmentStatusUnavailable, kRecruitmentStatusReleased })
        {
            const auto valid = MakeRecruitmentStatusResult(split, status);
            for (const bool poster : { false, true })
            {
                auto  invalid    = valid;
                auto& generation = poster ? invalid.posterLocalGeneration : invalid.applicantLocalGeneration;
                generation       = generation == 0 ? 1 : 0;
                reject(invalid);
            }
            for (const std::uint8_t restrictedRoles : { std::uint8_t{ 0 }, std::uint8_t{ 1 }, std::uint8_t{ 2 }, std::uint8_t{ 3 }, std::uint8_t{ 4 }, std::uint8_t{ 255 } })
            {
                if ((status == kRecruitmentStatusRestricted && restrictedRoles != 0 &&
                     (restrictedRoles & roles) == restrictedRoles) ||
                    (status != kRecruitmentStatusRestricted && restrictedRoles == 0))
                {
                    continue;
                }
                auto invalid            = valid;
                invalid.restrictedRoles = restrictedRoles;
                reject(invalid);
            }
        }
    }
    for (const AnyMessage message : { AnyMessage{ command }, AnyMessage{ result } })
    {
        CHECK_FALSE(EncodeEnvelope(EnvelopeSessionScope(), message).has_value());
        CHECK_FALSE(EncodeEnvelope({ MessageScope::Bootstrap }, message).has_value());
        const auto frame = EncodeEnvelope(EnvelopePeerScope(), message);
        REQUIRE(frame.has_value());
        const auto body = ToBytesWithHeader(message);
        CHECK_FALSE(DecodeEnvelope(body).has_value());
        const auto sessionFrame = EncodeEnvelope(EnvelopeSessionScope(), ClientBoundPackets{ 1234, {} });
        REQUIRE(sessionFrame.has_value());
        CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(*sessionFrame, body)).has_value());
        for (std::size_t size = 0; size < body.size(); ++size)
        {
            INFO(size);
            CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(*frame,
                                                           std::vector<std::uint8_t>(body.begin(), body.begin() + static_cast<std::ptrdiff_t>(size))))
                            .has_value());
        }
        auto trailing = body;
        trailing.push_back(0);
        CHECK_FALSE(DecodeEnvelope(ReplaceEnvelopeBody(*frame, trailing)).has_value());
        auto missingPeer = *frame;
        std::fill(missingPeer.begin() + 32, missingPeer.begin() + 48, 0);
        CHECK_FALSE(DecodeEnvelope(missingPeer).has_value());
    }
    const auto mismatch = [&](const RecruitmentStatusCommand& other)
    {
        REQUIRE(ValidRecruitmentStatusCommand(other));
        CHECK_FALSE(RecruitmentStatusResultMatchesCommand(result, other));
    };
    auto other = command;
    ++other.operationId;
    mismatch(other);
    other       = command;
    other.stage = kRecruitmentStatusFinalJoin;
    mismatch(other);
    other = command;
    ++other.listingKey;
    mismatch(other);
    other             = command;
    other.targetRoles = kRecruitmentStatusPoster;
    mismatch(other);
    for (const bool poster : { false, true })
    {
        other = command;
        ++(poster ? other.poster : other.applicant).sessionId;
        mismatch(other);
        other = command;
        --(poster ? other.poster : other.applicant).worldRegistrationGeneration;
        mismatch(other);
        other = command;
        --(poster ? other.poster : other.applicant).attachmentGeneration;
        mismatch(other);
    }
    other       = command;
    other.phase = 0;
    CHECK_FALSE(RecruitmentStatusResultMatchesCommand(result, other));
    auto invalidResult   = result;
    invalidResult.status = 0;
    CHECK_FALSE(RecruitmentStatusResultMatchesCommand(invalidResult, command));
}
