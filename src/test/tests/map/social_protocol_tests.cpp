#include "harness/test_application.h"
#include "harness/test_player.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "actor/static_actors.h"
#include "hash/murmur2.h"
#include "map_runtime.h"
#include "map_runtime_social.h"
#include "protocol/game/support/lua_params.h"
#include "session_lifecycle.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace
{

constexpr std::uint32_t kMarker        = 0x100;
constexpr std::uint32_t kMember        = 0x200;
constexpr std::uint16_t kSetProperty   = 0x0137;
constexpr std::uint16_t kEndEvent      = 0x0131;
constexpr std::uint16_t kSetActorIcon  = 0x0145;
constexpr std::uint32_t kPartyTargetId = bahamut::map::kStaticActorIdBase | 12011U;
constexpr std::uint32_t kNetStatUserId = bahamut::map::kStaticActorIdBase | 24239U;
constexpr std::uint32_t kKickedCommand = bahamut::map::kStaticActorIdBase | 22004U;
constexpr std::uint8_t  kKickRefusal   = 75;

using Sends = std::vector<bahamut::test::ClientSendView>;

void AppendInt(std::vector<std::uint8_t>& bytes, std::uint32_t value)
{
    bytes.push_back(bahamut::protocol::game::support::LUA_PARAM_INT32);
    for (int shift = 24; shift >= 0; shift -= 8)
    {
        bytes.push_back(static_cast<std::uint8_t>(value >> shift));
    }
}

// The PartyTarget 12011 tuple: (mappedId, mode, 0, nil, target).
std::vector<std::uint8_t> SignParams(std::uint32_t signId, std::uint32_t mode, std::uint32_t target)
{
    std::vector<std::uint8_t> bytes;
    AppendInt(bytes, signId);
    AppendInt(bytes, mode);
    AppendInt(bytes, 0);
    bytes.push_back(bahamut::protocol::game::support::LUA_PARAM_NIL);
    bytes.push_back(bahamut::protocol::game::support::LUA_PARAM_ACTOR);
    for (int shift = 24; shift >= 0; shift -= 8)
    {
        bytes.push_back(static_cast<std::uint8_t>(target >> shift));
    }
    bytes.push_back(bahamut::protocol::game::support::LUA_PARAM_END);
    return bytes;
}

std::vector<std::uint8_t> AwayParams(std::uint32_t desired)
{
    std::vector<std::uint8_t> bytes;
    AppendInt(bytes, 1);
    AppendInt(bytes, desired);
    bytes.push_back(bahamut::protocol::game::support::LUA_PARAM_END);
    return bytes;
}

// The last targetInformation value sent about an actor.
std::optional<std::uint32_t> SignValue(const Sends& sends, std::uint32_t actorId)
{
    const std::uint32_t       hash = bahamut::hash::MurmurHash2("charaWork.parameterTemp.targetInformation");
    std::vector<std::uint8_t> needle;
    for (int shift = 0; shift < 32; shift += 8)
    {
        needle.push_back(static_cast<std::uint8_t>(hash >> shift));
    }
    std::optional<std::uint32_t> value;
    for (const auto& send : sends)
    {
        if (send.opcode != kSetProperty || send.sourceId != actorId)
        {
            continue;
        }
        const auto found = std::search(send.payload.begin(), send.payload.end(), needle.begin(), needle.end());
        if (found == send.payload.end() || send.payload.end() - found < 8)
        {
            continue;
        }
        value = 0U;
        for (int index = 0; index < 4; ++index)
        {
            *value |= static_cast<std::uint32_t>(found[4 + index]) << (8 * index);
        }
    }
    return value;
}

std::size_t CountOpcode(const Sends& sends, std::uint16_t opcode)
{
    return static_cast<std::size_t>(std::count_if(sends.begin(), sends.end(), [opcode](const auto& send)
                                                  {
                                                      return send.opcode == opcode;
                                                  }));
}

struct TwoPlayers
{
    bahamut::test::TestApplication application;
    bahamut::test::TestPlayer      marker{ application, kMarker };
    bahamut::test::TestPlayer      member{ application, kMember };

    TwoPlayers()
    {
        Register(kMarker, "Markmaker");
        Register(kMember, "Onlooker");
    }

    void Register(std::uint32_t sessionId, const std::string& name)
    {
        bahamut::test::PlayerSpec spec;
        spec.sessionId = sessionId;
        spec.name      = name;
        application.RegisterPlayer(spec);
        bahamut::test::TestPlayer player(application, sessionId);
        REQUIRE(player.Login().succeeded);
        REQUIRE(player.FinishLogin().succeeded);
    }

    bahamut::map::MapSession& Session(std::uint32_t sessionId)
    {
        auto* session = application.Runtime().Sessions().GetSession(sessionId);
        REQUIRE(session != nullptr);
        return *session;
    }

    void FormParty()
    {
        for (const std::uint32_t id : { kMarker, kMember })
        {
            Session(id).currentParty = bahamut::map::MapPartyState{ 0x8000000100000001ULL, kMarker, { kMarker, kMember }, false, false };
        }
    }

    // Each player then knows the other's actor.
    void ZoneInBoth()
    {
        static_cast<void>(marker.CompleteZoneIn());
        static_cast<void>(member.CompleteZoneIn());
        static_cast<void>(Drain(marker));
        static_cast<void>(Drain(member));
    }

    Sends Drain(bahamut::test::TestPlayer& player)
    {
        return player.DrainPendingSessionSends().clientSends;
    }
};

} // namespace

TEST_CASE("A self sign is written in the thousands and reaches a late viewer", "[map][lua][social-protocol]")
{
    TwoPlayers world;
    world.FormParty();

    const auto result = world.marker.StartEvent(kMarker, "commandContent", 0, kPartyTargetId, SignParams(2, 1, kMarker));

    REQUIRE(result.succeeded);
    CHECK(SignValue(result.clientSends, kMarker) == 2000U);

    // The member streams the marker in after the sign was set.
    static_cast<void>(world.marker.CompleteZoneIn());
    const auto arrival = world.member.CompleteZoneIn();
    Sends      seen    = arrival.clientSends;
    const auto queued  = world.Drain(world.member);
    seen.insert(seen.end(), queued.begin(), queued.end());
    CHECK(SignValue(seen, kMarker) == 2000U);
}

TEST_CASE("A target mark is written on the marked actor for the party with one holder", "[map][lua][social-protocol]")
{
    TwoPlayers world;
    world.FormParty();
    world.ZoneInBoth();
    REQUIRE((std::ranges::find(world.Session(kMarker).knownPlayerActorIds, kMember) != world.Session(kMarker).knownPlayerActorIds.end()));
    static_cast<void>(world.marker.StartEvent(kMarker, "commandContent", 0, kPartyTargetId, SignParams(2, 1, kMarker)));
    static_cast<void>(world.Drain(world.marker));
    static_cast<void>(world.Drain(world.member));

    const auto first = world.marker.StartEvent(kMarker, "commandContent", 0, kPartyTargetId, SignParams(100, 2, kMember));
    REQUIRE(first.succeeded);
    Sends marker = first.clientSends;
    auto  queued = world.Drain(world.marker);
    marker.insert(marker.end(), queued.begin(), queued.end());

    CHECK(SignValue(marker, kMember) == 100000000U);
    CHECK(SignValue(world.Drain(world.member), kMember) == 100000000U);
    CHECK_FALSE(SignValue(marker, kMarker).has_value());

    // Moving the mark clears the old holder and keeps its self sign.
    static_cast<void>(world.marker.StartEvent(kMarker, "commandContent", 0, kPartyTargetId, SignParams(100, 2, kMarker)));
    queued = world.Drain(world.member);
    CHECK(SignValue(queued, kMember) == 0U);
    CHECK(SignValue(queued, kMarker) == 100002000U);

    static_cast<void>(world.marker.StartEvent(kMarker, "commandContent", 0, kPartyTargetId, SignParams(0, 2, kMarker)));
    CHECK(SignValue(world.Drain(world.member), kMarker) == 2000U);
}

TEST_CASE("A self sign never carries the party's target mark to strangers", "[map][lua][social-protocol]")
{
    TwoPlayers world;
    world.ZoneInBoth();
    static_cast<void>(world.marker.StartEvent(kMarker, "commandContent", 0, kPartyTargetId, SignParams(100, 2, kMarker)));
    static_cast<void>(world.Drain(world.marker));
    static_cast<void>(world.Drain(world.member));

    const auto result = world.marker.StartEvent(kMarker, "commandContent", 0, kPartyTargetId, SignParams(2, 1, kMarker));
    REQUIRE(result.succeeded);
    Sends      own    = result.clientSends;
    const auto queued = world.Drain(world.marker);
    own.insert(own.end(), queued.begin(), queued.end());

    CHECK(SignValue(own, kMarker) == 100002000U);
    CHECK(SignValue(world.Drain(world.member), kMarker) == 2000U);
}

TEST_CASE("A target mark reaches only members who know the marked actor", "[map][lua][social-protocol]")
{
    TwoPlayers world;
    world.FormParty();
    constexpr std::uint32_t kUnseen = 0x400B0001U;
    world.Session(kMarker).streamedActorIds.push_back(kUnseen);

    const auto result = world.marker.StartEvent(kMarker, "commandContent", 0, kPartyTargetId, SignParams(100, 2, kUnseen));
    REQUIRE(result.succeeded);

    CHECK(SignValue(world.Drain(world.marker), kUnseen) == 100000000U);
    CHECK_FALSE(SignValue(world.Drain(world.member), kUnseen).has_value());
}

TEST_CASE("A despawned mob drops its target mark", "[map][lua][social-protocol]")
{
    TwoPlayers world;
    world.FormParty();
    world.ZoneInBoth();
    constexpr std::uint32_t kMobId = 0x400B0002U;
    auto&                   mob    = world.application.Runtime().Mobs().GetOrCreate(kMobId);
    mob.actorId                    = kMobId;
    mob.zoneId                     = world.Session(kMarker).zoneId;
    mob.hp                         = 0U;
    mob.hpMax                      = 100U;
    mob.deathMillis                = 1U;
    mob.currentAIState             = bahamut::map::MobAIState::Dead;
    world.Session(kMarker).streamedActorIds.push_back(kMobId);
    static_cast<void>(world.marker.StartEvent(kMarker, "commandContent", 0, kPartyTargetId, SignParams(100, 2, kMobId)));
    REQUIRE(SignValue(world.Drain(world.marker), kMobId) == 100000000U);

    REQUIRE(world.application.Runtime().TickMobAt(kMobId, 600000U).Succeeded());
    REQUIRE(world.application.Runtime().Mobs().Get(kMobId) == nullptr);
    static_cast<void>(world.Drain(world.marker));
    // The id comes back, as a respawn would, and the mark moves elsewhere.
    world.Session(kMarker).streamedActorIds.push_back(kMobId);
    static_cast<void>(world.marker.StartEvent(kMarker, "commandContent", 0, kPartyTargetId, SignParams(100, 2, kMember)));

    CHECK_FALSE(SignValue(world.Drain(world.marker), kMobId).has_value());
}

TEST_CASE("A relog drops the marks a player held", "[map][lua][social-protocol]")
{
    TwoPlayers world;
    world.FormParty();
    world.ZoneInBoth();
    static_cast<void>(world.marker.StartEvent(kMarker, "commandContent", 0, kPartyTargetId, SignParams(100, 2, kMember)));
    REQUIRE(SignValue(world.Drain(world.member), kMember) == 100000000U);

    REQUIRE(world.member.Login().succeeded);
    REQUIRE(world.member.FinishLogin().succeeded);
    world.FormParty();
    world.ZoneInBoth();
    const auto result = world.member.StartEvent(kMember, "commandContent", 0, kPartyTargetId, SignParams(2, 1, kMember));
    REQUIRE(result.succeeded);

    CHECK(SignValue(result.clientSends, kMember) == 2000U);
}

TEST_CASE("A disband drops the party's target marks", "[map][lua][social-protocol]")
{
    TwoPlayers world;
    world.FormParty();
    world.ZoneInBoth();
    static_cast<void>(world.marker.StartEvent(kMarker, "commandContent", 0, kPartyTargetId, SignParams(100, 2, kMarker)));
    static_cast<void>(world.Drain(world.marker));

    // World answers a disband with one solo party per member, each under a new id.
    std::uint64_t groupId = 0x8000000100000002ULL;
    for (const std::uint32_t id : { kMarker, kMember })
    {
        bahamut::ipc::PartySync sync;
        sync.sessionId      = id;
        sync.partyGroupId   = groupId++;
        sync.ownerActorId   = id;
        sync.memberActorIds = { id };
        REQUIRE(world.application.Runtime().Social().ProcessPartySync(sync).Succeeded());
    }
    static_cast<void>(world.Drain(world.marker));
    const auto result = world.marker.StartEvent(kMarker, "commandContent", 0, kPartyTargetId, SignParams(2, 1, kMarker));
    REQUIRE(result.succeeded);

    CHECK(SignValue(result.clientSends, kMarker) == 2000U);
}

TEST_CASE("The away command sets and clears the away bubble", "[map][lua][social-protocol]")
{
    TwoPlayers world;

    const auto on = world.marker.StartEvent(kMarker, "commandContent", 0, kNetStatUserId, AwayParams(1));

    REQUIRE(on.succeeded);
    CHECK(world.Session(kMarker).searchProfile.status == 4);
    CHECK((bahamut::map::PlayerNetStatus(world.Session(kMarker)) != 0U));
    CHECK(CountOpcode(on.clientSends, kSetActorIcon) == 1);
    CHECK(CountOpcode(on.clientSends, kEndEvent) == 1);

    const auto off = world.marker.StartEvent(kMarker, "commandContent", 0, kNetStatUserId, AwayParams(0));

    CHECK(world.Session(kMarker).searchProfile.status == 0);
    CHECK(CountOpcode(off.clientSends, kSetActorIcon) == 1);
}

TEST_CASE("A refused command kick releases its wait and opens no event", "[map][social-protocol]")
{
    TwoPlayers                      world;
    const std::vector<std::uint8_t> refusal{ bahamut::protocol::game::support::LUA_PARAM_FALSE,
                                             bahamut::protocol::game::support::LUA_PARAM_END };

    SECTION("with a parked kick")
    {
        bahamut::map::MapEventCoroutineWait wait;
        wait.coroutineId                          = 77;
        wait.actorId                              = kMarker;
        wait.eventOwner                           = kKickedCommand;
        wait.eventType                            = 0;
        wait.eventName                            = "commandRequest";
        wait.waitKind                             = bahamut::map::MapCoroutineWaitKind::Event;
        wait.expectedEventStart                   = bahamut::map::MapEventCoroutineWait::EventStart{ kKickedCommand, 0, "commandJudgeMode" };
        world.Session(kMarker).eventCoroutineWait = wait;
        world.marker.SeedCurrentEvent(kKickedCommand, "commandRequest", 0);

        const auto result = world.marker.StartEvent(kMarker, "commandJudgeMode", kKickRefusal, kMarker, refusal);

        REQUIRE(result.succeeded);
        CHECK_FALSE(world.Session(kMarker).eventCoroutineWait.has_value());
        // Only the parked command's event closes.
        CHECK(CountOpcode(result.clientSends, kEndEvent) == 1);
        CHECK(world.Session(kMarker).currentEventName.empty());
    }

    SECTION("without a parked kick")
    {
        const auto result = world.marker.StartEvent(kMarker, "commandJudgeMode", kKickRefusal, kMarker, refusal);

        REQUIRE(result.succeeded);
        CHECK(result.clientSends.empty());
        CHECK(world.Session(kMarker).currentEventName.empty());
    }
}

TEST_CASE("A refused notice kick releases only the wait it names", "[map][social-protocol]")
{
    using bahamut::protocol::game::support::LUA_PARAM_END;
    using bahamut::protocol::game::support::LUA_PARAM_FALSE;
    using bahamut::protocol::game::support::LUA_PARAM_TRUE;
    constexpr std::uint8_t  kNoticeRefusal = 80;
    constexpr std::uint32_t kKicker        = 0x46400001U;

    TwoPlayers                          world;
    bahamut::map::MapEventCoroutineWait wait;
    wait.coroutineId                          = 77;
    wait.actorId                              = kMarker;
    wait.eventOwner                           = kKicker;
    wait.eventType                            = 1;
    wait.eventName                            = "talkDefault";
    wait.waitKind                             = bahamut::map::MapCoroutineWaitKind::Event;
    wait.expectedEventStart                   = bahamut::map::MapEventCoroutineWait::EventStart{ kKicker, 5, "noticeEvent" };
    world.Session(kMarker).eventCoroutineWait = wait;
    world.marker.SeedCurrentEvent(kKicker, "talkDefault", 1);

    const std::vector<std::uint8_t> refusal{ LUA_PARAM_FALSE, LUA_PARAM_END };

    SECTION("type 80 with either Boolean")
    {
        const std::uint8_t flag = GENERATE(LUA_PARAM_FALSE, LUA_PARAM_TRUE);

        const auto result = world.marker.StartEvent(
            kMarker, "noticeEvent", kNoticeRefusal, kMarker, { flag, LUA_PARAM_END });

        REQUIRE(result.succeeded);
        CHECK_FALSE(world.Session(kMarker).eventCoroutineWait.has_value());
        // The one EndEvent closes the parked script's own event.
        REQUIRE(CountOpcode(result.clientSends, kEndEvent) == 1);
        CHECK(world.Session(kMarker).currentEventName.empty());
    }

    SECTION("another name or kind keeps the wait")
    {
        const auto other = world.marker.StartEvent(kMarker, "otherNotice", kNoticeRefusal, kMarker, refusal);
        const auto kind0 = world.marker.StartEvent(kMarker, "noticeEvent", kKickRefusal, kMarker, refusal);

        CHECK(other.clientSends.empty());
        CHECK(kind0.clientSends.empty());
        CHECK(world.Session(kMarker).eventCoroutineWait.has_value());
        CHECK(world.Session(kMarker).currentEventName == "talkDefault");
    }
}

TEST_CASE("A refused notice kick with nothing parked opens no event", "[map][social-protocol]")
{
    TwoPlayers                      world;
    const std::vector<std::uint8_t> refusal{ bahamut::protocol::game::support::LUA_PARAM_FALSE,
                                             bahamut::protocol::game::support::LUA_PARAM_END };

    const auto result = world.marker.StartEvent(kMarker, "noticeEvent", 80, kMarker, refusal);

    REQUIRE(result.succeeded);
    CHECK(result.clientSends.empty());
    CHECK(world.Session(kMarker).currentEventName.empty());
}
