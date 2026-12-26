#include "harness/starter_actions.h"
#include "harness/test_char.h"
#include "map_lua_runtime_tests_common.h"

#include <catch2/catch_test_macros.hpp>

#include <fstream>
#include <iterator>
#include <string>

using namespace bahamut::test::map_lua_runtime;

TEST_CASE("normal status loss reaches explicit remove and expiry", "[map][lua][status][normal-status-loss]")
{
    auto fixture = MakeSession();
    fixture.character->statusEffects.clear();
    auto                            character = bahamut::test::TestChar::Create(*fixture.character);
    auto                            zones     = MakeZoneRegistry();
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime lua(host);
    bahamut::map::SeededMapRuntime  runtime(zones, lua);
    REQUIRE(runtime.ProcessSessionBegin({ fixture.sessionId, true }).Succeeded());
    auto* session = runtime.Sessions().GetSession(fixture.sessionId);
    REQUIRE(session != nullptr);
    const auto              actor     = session->ActorId();
    constexpr std::uint32_t effect    = 223180;
    const auto              checkLoss = [&](const auto& sends, bool visible)
    {
        const auto row = std::find_if(sends.begin(), sends.end(), [](const auto& packet)
                                      {
                                          return HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX01);
                                      });
        if (!visible)
        {
            CHECK(row == sends.end());
            return;
        }
        REQUIRE(row != sends.end());
        CHECK(row == sends.begin());
        CHECK(row->header.sourceId == actor);
        CHECK(ReadUInt32At(row->payload, 0x04) == 0x7C000062);
        CHECK(ReadUInt32At(row->payload, 0x28) == actor);
        CHECK(ReadUInt16At(row->payload, 0x2E) == 30331);
        CHECK(ReadUInt32At(row->payload, 0x30) == (0x28000000U | effect));
        CHECK(ReadUInt16At(row->payload, 0x24) == 0);
        CHECK(std::count_if(sends.begin(), sends.end(), [](const auto& packet)
                            {
                                return HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX01);
                            }) == 1);
    };
    for (const bool silent : { false, true })
    {
        bahamut::map::StatusEffectCatalog catalog;
        catalog.Add(effect, { silent, 30331 });
        runtime.SetStatusEffectCatalog(std::move(catalog));
        REQUIRE(runtime.AddActorStatusEffect(fixture.sessionId, actor, effect, 1, 0, 0, 0).Succeeded());
        const auto removed = runtime.RemoveActorStatusEffect(fixture.sessionId, actor, effect);
        REQUIRE(removed.Succeeded());
        checkLoss(removed.clientSends, !silent);
        REQUIRE(session->statusEffects.Empty());
        REQUIRE(runtime.AddActorStatusEffect(fixture.sessionId, actor, effect, 1, 0, 1, 0).Succeeded());
        const auto expired = runtime.TickStatusEffectsAt(fixture.sessionId, 9999999999999ULL);
        REQUIRE(expired.Succeeded());
        checkLoss(expired.clientSends, !silent);
        REQUIRE(session->statusEffects.Empty());
        CHECK(session->character->statusEffects.empty());
        CHECK(runtime.TickStatusEffectsAt(fixture.sessionId, 9999999999999ULL).clientSends.empty());
    }
    runtime.SetStatusEffectCatalog({});
    REQUIRE(runtime.AddActorStatusEffect(fixture.sessionId, actor, effect, 1, 0, 0, 0).Succeeded());
    const auto unknown = runtime.RemoveActorStatusEffect(fixture.sessionId, actor, effect);
    REQUIRE(unknown.Succeeded());
    checkLoss(unknown.clientSends, false);
    REQUIRE(runtime.AddActorStatusEffect(fixture.sessionId, actor, effect, 1, 0, 1, 0).Succeeded());
    const auto unknownExpired = runtime.TickStatusEffectsAt(fixture.sessionId, 9999999999999ULL);
    REQUIRE(unknownExpired.Succeeded());
    checkLoss(unknownExpired.clientSends, false);
    CHECK(session->statusEffects.Empty());
    CHECK(session->character->statusEffects.empty());
    bahamut::map::StatusEffectCatalog zeroText;
    zeroText.Add(effect, { false, 0 });
    runtime.SetStatusEffectCatalog(std::move(zeroText));
    REQUIRE(runtime.AddActorStatusEffect(fixture.sessionId, actor, effect, 1, 0, 1, 0).Succeeded());
    checkLoss(runtime.TickStatusEffectsAt(fixture.sessionId, 9999999999999ULL).clientSends, false);
    REQUIRE(runtime.AddActorStatusEffect(fixture.sessionId, actor, effect, 1, 0, 0, 0).Succeeded());
    checkLoss(runtime.RemoveActorStatusEffect(fixture.sessionId, actor, effect).clientSends, false);
}

TEST_CASE("normal middle-slot loss compacts around internal gathering effects", "[map][lua][status][normal-status-loss]")
{
    auto fixture = MakeSession();
    fixture.character->statusEffects.clear();
    auto                           character = bahamut::test::TestChar::Create(*fixture.character);
    auto                           zones     = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zones);
    REQUIRE(runtime.ProcessSessionBegin({ fixture.sessionId, true }).Succeeded());
    const auto                        actor = runtime.Sessions().GetSession(fixture.sessionId)->ActorId();
    bahamut::map::StatusEffectCatalog catalog;
    catalog.Add(223180, { false, 30331 });
    runtime.SetStatusEffectCatalog(std::move(catalog));
    for (const auto effect : { 223179U, 230105U, 223180U, 230106U, 223181U })
    {
        REQUIRE(runtime.AddActorStatusEffect(fixture.sessionId, actor, effect, 1, 0, 0, 0).Succeeded());
    }
    const auto removed = runtime.RemoveActorStatusEffect(fixture.sessionId, actor, 223180);
    REQUIRE(removed.Succeeded());
    REQUIRE(!removed.clientSends.empty());
    CHECK(HasOpcode(removed.clientSends[0], bahamut::protocol::MapServerOpcode::CommandResultX01));
    CHECK(ReadUInt16At(removed.clientSends[0].payload, 0x2E) == 30331);
    CHECK(ReadUInt32At(removed.clientSends[0].payload, bahamut::protocol::map::kCommandResultX01EffectIdOffset) == (0x28000000U | 223180U));
    const auto shifted = std::find_if(removed.clientSends.begin(), removed.clientSends.end(), [](const auto& packet)
                                      {
                                          return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorStatus) &&
                                                 ReadUInt16At(packet.payload, 0) == 1 && ReadUInt16At(packet.payload, 2) == 23181;
                                      });
    CHECK(std::any_of(removed.clientSends.begin(), shifted, [](const auto& packet)
                      {
                          return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorStatus) &&
                                 ReadUInt16At(packet.payload, 0) == 1 && ReadUInt16At(packet.payload, 2) == 0;
                      }));
    const auto cleared = std::find_if(removed.clientSends.begin(), removed.clientSends.end(), [](const auto& packet)
                                      {
                                          return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorStatus) &&
                                                 ReadUInt16At(packet.payload, 0) == 2;
                                      });
    REQUIRE(shifted != removed.clientSends.end());
    REQUIRE(cleared != removed.clientSends.end());
    CHECK(shifted > removed.clientSends.begin());
    CHECK(cleared > shifted);
    CHECK(ReadUInt16At(cleared->payload, 2) == 0);
    auto* session = runtime.Sessions().GetSession(fixture.sessionId);
    CHECK(session->statusEffects.Has(bahamut::map::ToEffectId(30105U)));
    CHECK(session->statusEffects.Has(bahamut::map::ToEffectId(30106U)));
    const auto hiddenRemoved = runtime.RemoveActorStatusEffect(fixture.sessionId, actor, 230105U);
    REQUIRE(hiddenRemoved.Succeeded());
    CHECK(std::none_of(hiddenRemoved.clientSends.begin(), hiddenRemoved.clientSends.end(), [](const auto& packet)
                       {
                           return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorStatus);
                       }));
    const auto replaced = runtime.ReplaceActorStatusEffect(fixture.sessionId, actor, 223179U, 230105U, 1, 0, 1);
    REQUIRE(replaced.Succeeded());
    CHECK(std::none_of(replaced.clientSends.begin(), replaced.clientSends.end(), [](const auto& packet)
                       {
                           return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorStatus) &&
                                  (ReadUInt16At(packet.payload, 2) == 30105U || ReadUInt16At(packet.payload, 2) == 30106U);
                       }));
    const auto expired = runtime.TickStatusEffectsAt(fixture.sessionId, 9999999999999ULL);
    REQUIRE(expired.Succeeded());
    CHECK_FALSE(session->statusEffects.Has(bahamut::map::ToEffectId(30105U)));
    CHECK(session->statusEffects.Has(bahamut::map::ToEffectId(23181U)));
    CHECK(std::none_of(expired.clientSends.begin(), expired.clientSends.end(), [](const auto& packet)
                       {
                           return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorStatus);
                       }));
}

TEST_CASE("production deleffect Lua command consumes normal status loss", "[map][lua][status][normal-status-loss]")
{
    auto fixture = MakeSession();
    fixture.character->statusEffects.clear();
    fixture.character->gmLevel                = 5;
    auto                            character = bahamut::test::TestChar::Create(*fixture.character);
    auto                            zones     = MakeZoneRegistry();
    bahamut::lua::LuaHost           host(ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime lua(host);
    bahamut::map::SeededMapRuntime  runtime(zones, lua);
    REQUIRE(runtime.LoadGmCommands(host).succeeded);
    REQUIRE(runtime.ProcessSessionBegin({ fixture.sessionId, true }).Succeeded());
    const auto                        actor = runtime.Sessions().GetSession(fixture.sessionId)->ActorId();
    bahamut::map::StatusEffectCatalog catalog;
    catalog.Add(223180, { false, 30331 });
    runtime.SetStatusEffectCatalog(std::move(catalog));
    REQUIRE(runtime.AddActorStatusEffect(fixture.sessionId, actor, 223180, 1, 0, 0, 0).Succeeded());
    bahamut::protocol::ByteWriter payload(0x280);
    REQUIRE(payload.WriteUInt64(0));
    for (int i = 0; i < 4; ++i)
    {
        REQUIRE(payload.WriteFloat32(0));
    }
    REQUIRE(payload.WriteUInt32(0));
    for (const char value : std::string("!deleffect 223180"))
    {
        REQUIRE(payload.WriteUInt8(value));
    }
    REQUIRE(payload.WriteUInt8(0));
    const auto chat = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Chat), fixture.sessionId, payload.Bytes());
    REQUIRE(chat.has_value());
    const auto removed = ProcessClientSubPacket(runtime, *chat);
    REQUIRE(removed.Succeeded());
    CHECK(runtime.Sessions().GetSession(fixture.sessionId)->character->statusEffects.empty());
    CHECK(runtime.Sessions().GetSession(fixture.sessionId)->statusEffects.Empty());
    const auto loss = std::find_if(removed.clientSends.begin(), removed.clientSends.end(), [](const auto& packet)
                                   {
                                       return HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX01);
                                   });
    REQUIRE(loss != removed.clientSends.end());
    CHECK(ReadUInt32At(loss->payload, 0x04) == 0x7C000062);
    CHECK(ReadUInt16At(loss->payload, 0x2E) == 30331);
    CHECK(ReadUInt32At(loss->payload, 0x30) == (0x28000000U | 223180U));
}

TEST_CASE("party bonus status seed rows carry the shared loss text", "[map][status][normal-status-loss]")
{
    std::ifstream seed(ProjectScriptsRoot().parent_path() / "sql" / "status_effects.sql");
    REQUIRE(seed.is_open());
    const std::string text((std::istreambuf_iterator<char>(seed)), std::istreambuf_iterator<char>());
    for (const std::uint32_t id : { 223193U, 223194U })
    {
        const auto begin = text.find("VALUES (" + std::to_string(id) + ", ");
        REQUIRE(begin != std::string::npos);
        const auto row  = text.substr(begin, text.find(");", begin) - begin);
        const auto last = row.rfind(", ");
        REQUIRE(last != std::string::npos);
        const auto                        lossText = static_cast<std::uint16_t>(std::stoul(row.substr(last + 2)));
        bahamut::map::StatusEffectCatalog catalog;
        catalog.Add(id, { false, lossText });
        const auto found = catalog.FindLossText(id);
        REQUIRE(found.has_value());
        CHECK(found->lossTextId == 30331);
        CHECK_FALSE(found->silentOnLoss);
    }
}

TEST_CASE("status rows present under the client's two-branch wire ids", "[map][status][normal-status-loss]")
{
    const auto wire = [](std::uint32_t statusId)
    {
        bahamut::map::CharacterStatusEffect row;
        row.statusId = statusId;
        return row.PresentedStatusId();
    };
    CHECK(wire(223129U) == 0x5A59U);
    CHECK(wire(232768U) == 0x8000U);
    CHECK(wire(250001U) == 0x8001U);
    CHECK(wire(251001U) == 0x83E9U);
    CHECK(wire(253002U) == 0x8BBAU);
    CHECK(wire(282767U) == 0xFFFFU);
    for (const std::uint32_t unreachable : { 199999U, 200000U, 232769U, 250000U, 282768U })
    {
        CHECK_FALSE(wire(unreachable).has_value());
    }
}

TEST_CASE("withheld gathering statuses are never presented", "[map][status][normal-status-loss]")
{
    for (std::uint32_t id = 230099U; id <= 230113U; ++id)
    {
        bahamut::map::CharacterStatusEffect row;
        row.statusId        = id;
        const bool withheld = id >= 230100U && id <= 230113U;
        CHECK(bahamut::map::IsWithheldClientStatusId(id) == withheld);
        REQUIRE(row.ClientStatusId().has_value());
        CHECK(row.PresentedStatusId().has_value() == !withheld);
    }
}

TEST_CASE("withheld gathering status add and removal send no status or row packets", "[map][lua][status][normal-status-loss]")
{
    auto fixture = MakeSession();
    fixture.character->statusEffects.clear();
    auto                           character = bahamut::test::TestChar::Create(*fixture.character);
    auto                           zones     = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zones);
    REQUIRE(runtime.ProcessSessionBegin({ fixture.sessionId, true }).Succeeded());
    const auto                        actor = runtime.Sessions().GetSession(fixture.sessionId)->ActorId();
    bahamut::map::StatusEffectCatalog catalog;
    for (const auto id : { 230100U, 230109U, 230113U })
    {
        catalog.Add(id, { false, 30331 });
    }
    runtime.SetStatusEffectCatalog(std::move(catalog));
    const auto published = [](const std::vector<bahamut::protocol::SubPacket>& sends)
    {
        return std::any_of(sends.begin(), sends.end(), [](const auto& packet)
                           {
                               return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorStatus) ||
                                      HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX01);
                           });
    };
    for (const auto id : { 230100U, 230109U, 230113U })
    {
        const auto added = runtime.AddActorStatusEffect(fixture.sessionId, actor, id, 1, 0, 60, 0);
        REQUIRE(added.Succeeded());
        CHECK_FALSE(published(added.clientSends));
        auto* session = runtime.Sessions().GetSession(fixture.sessionId);
        CHECK(session->statusEffects.Has(bahamut::map::ToEffectId(id - bahamut::map::kCharacterStatusEffectIdBase)));
        const auto removed = runtime.RemoveActorStatusEffect(fixture.sessionId, actor, id);
        REQUIRE(removed.Succeeded());
        CHECK_FALSE(published(removed.clientSends));
        CHECK_FALSE(session->statusEffects.Has(bahamut::map::ToEffectId(id - bahamut::map::kCharacterStatusEffectIdBase)));
    }
}
