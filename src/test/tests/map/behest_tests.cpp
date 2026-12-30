#include "actor/achievement_data.h"
#include "actor/character_persistence.h"
#include "ai/helpers/target_find.h"
#include "fixtures/map_engine_test_access.h"
#include "harness/achievement_categories.h"
#include "harness/behest_harness.h"
#include "harness/character_interface_database.h"
#include "harness/level_growth_harness.h"
#include "harness/temp_directory.h"
#include "harness/test_game_messages.h"
#include "lua/lua_handle_resolver.h"
#include "lua/lua_host.h"
#include "lua/lua_host_runtime.h"
#include "map/map_runtime_social.h"
#include "map_runtime_internal.h"
#include "parameter_data.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "session_lifecycle.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <sol/sol.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{

// The warden's solo Bearded Rock payout: a lone entrant keeps 72 percent of the level-5 tier
// of 256 gil.
constexpr std::uint32_t kWardenGil = 184;

std::vector<bahamut::map::MapLuaRuntimeActionArgument> WardenCall(const bahamut::test::EventCallResult& result, std::string_view name)
{
    INFO(result.errorName);
    INFO(name);
    REQUIRE(result.succeeded);
    const auto packet = std::find_if(result.clientSends.begin(), result.clientSends.end(), [&](const auto& entry)
                                     {
                                         return entry.opcode == 0x130 && entry.payload.size() >= 0x49 &&
                                                std::equal(name.begin(), name.end(), entry.payload.begin() + 0x29) && entry.payload[0x29 + name.size()] == 0;
                                     });
    REQUIRE(packet != result.clientSends.end());
    const auto decoded = bahamut::map::DecodeLuaParams(std::span<const std::uint8_t>(packet->payload).subspan(0x49));
    REQUIRE(decoded.Succeeded());
    return decoded.arguments;
}

std::uint32_t Little32(const std::vector<std::uint8_t>& payload, std::size_t offset)
{
    REQUIRE(payload.size() >= offset + 4);
    return static_cast<std::uint32_t>(payload[offset]) | static_cast<std::uint32_t>(payload[offset + 1]) << 8 |
           static_cast<std::uint32_t>(payload[offset + 2]) << 16 | static_cast<std::uint32_t>(payload[offset + 3]) << 24;
}

void Win(bahamut::test::BehestHarness& fixture)
{
    REQUIRE(fixture.Join());
    fixture.Tick(1980);
    fixture.DefeatWave();
    fixture.DefeatWave();
    REQUIRE(fixture.Visit().reward);
}

bool HasText(const bahamut::test::EventCallResult& result, std::string_view text)
{
    return std::any_of(result.clientSends.begin(), result.clientSends.end(), [&](const auto& packet)
                       {
                           return std::search(packet.payload.begin(), packet.payload.end(), text.begin(), text.end()) != packet.payload.end();
                       });
}

const bahamut::map::MapContentAreaState* BehestArea(bahamut::test::BehestHarness& fixture, std::uint32_t sessionId)
{
    const auto* session = fixture.app.Runtime().Sessions().GetSession(sessionId);
    if (!session)
    {
        return nullptr;
    }
    const auto area = std::find_if(session->contentAreas.begin(), session->contentAreas.end(), [](const auto& entry)
                                   {
                                       return entry.publicEvent;
                                   });
    return area != session->contentAreas.end() ? &*area : nullptr;
}

const bahamut::map::MapDirectorState* BehestDirector(bahamut::test::BehestHarness& fixture, std::uint32_t sessionId)
{
    const auto* session = fixture.app.Runtime().Sessions().GetSession(sessionId);
    if (!session)
    {
        return nullptr;
    }
    const auto director = std::find_if(session->directors.begin(), session->directors.end(), [](const auto& entry)
                                       {
                                           return entry.behest.has_value();
                                       });
    return director != session->directors.end() ? &*director : nullptr;
}

std::size_t BehestDirectorCount(bahamut::test::BehestHarness& fixture, std::uint32_t sessionId)
{
    const auto* session = fixture.app.Runtime().Sessions().GetSession(sessionId);
    if (!session)
    {
        return 0;
    }
    return static_cast<std::size_t>(std::count_if(session->directors.begin(), session->directors.end(), [](const auto& entry)
                                                  {
                                                      return entry.behest.has_value();
                                                  }));
}

// The harness defeats waves through session 0x100, which may be gone.
void DefeatWaveOn(bahamut::test::BehestHarness& fixture, std::uint32_t hostId, std::uint32_t attackerId)
{
    const auto* area = BehestArea(fixture, hostId);
    REQUIRE(area);
    std::vector<std::uint32_t> targets;
    for (const auto& actor : area->spawnedActors)
    {
        if (!actor.isDefeated)
        {
            targets.push_back(actor.actorId);
        }
    }
    REQUIRE_FALSE(targets.empty());
    for (const auto id : targets)
    {
        fixture.app.DamageMob(id, attackerId, 100000);
    }
    fixture.app.Runtime().TickBehests(fixture.now);
}

std::uint32_t GilOf(bahamut::test::BehestHarness& fixture, std::uint32_t sessionId)
{
    std::uint32_t gil     = 0;
    const auto*   session = fixture.app.Runtime().Sessions().GetSession(sessionId);
    REQUIRE(session);
    for (const auto& package : session->character->itemPackages)
    {
        for (const auto& item : package.items)
        {
            if (item.itemId == 1000001)
            {
                gil += item.quantity;
            }
        }
    }
    return gil;
}

// The session's loot list item ids, live.
std::vector<std::uint32_t> ListedLoot(bahamut::test::BehestHarness& fixture, std::uint32_t sessionId)
{
    const auto* session = fixture.app.Runtime().Sessions().GetSession(sessionId);
    REQUIRE((session && session->character));
    fixture.app.TrackRuntimeItemIdsForCleanup(sessionId);
    std::vector<std::uint32_t> ids;
    for (const auto& package : session->character->itemPackages)
    {
        if (package.packageId != bahamut::map::kCharacterItemPackageLoot)
        {
            continue;
        }
        for (const auto& item : package.items)
        {
            ids.push_back(item.itemId);
        }
    }
    return ids;
}

using PropertyValue  = std::pair<std::uint32_t, std::uint32_t>;
using PropertyValues = std::vector<PropertyValue>;

// One director presentation frame: a guildleveWork property packet, or a content-group roster packet.
struct DirectorFrame
{
    bool           roster = false;
    std::string    target;
    PropertyValues values;
};

std::vector<DirectorFrame> DirectorFrames(const std::vector<bahamut::protocol::SubPacket>& sends)
{
    std::vector<DirectorFrame> frames;
    for (const auto& packet : sends)
    {
        const auto opcode = packet.GameOpcode();
        if (!opcode)
        {
            continue;
        }
        if (*opcode >= 0x17C && *opcode <= 0x182)
        {
            DirectorFrame frame;
            frame.roster = true;
            frames.push_back(std::move(frame));
            continue;
        }
        if (*opcode != 0x137)
        {
            continue;
        }
        // Layout: running total, then size/id/value rows, then the target marker and name.
        const auto&    bytes  = packet.payload;
        std::size_t    offset = 1;
        PropertyValues values;
        while (offset + 5 <= bytes.size() && bytes[offset] < 0x60)
        {
            const std::size_t size = bytes[offset];
            if (size > 4 || offset + 5 + size > bytes.size())
            {
                values.clear();
                break;
            }
            std::uint32_t raw = 0;
            for (std::size_t index = 0; index < size; ++index)
            {
                raw |= static_cast<std::uint32_t>(bytes[offset + 5 + index]) << (8 * index);
            }
            const std::uint32_t id = static_cast<std::uint32_t>(bytes[offset + 1]) | static_cast<std::uint32_t>(bytes[offset + 2]) << 8 |
                                     static_cast<std::uint32_t>(bytes[offset + 3]) << 16 | static_cast<std::uint32_t>(bytes[offset + 4]) << 24;
            values.emplace_back(id, raw);
            offset += 5 + size;
        }
        if (offset >= bytes.size() || bytes[offset] < 0x82)
        {
            continue;
        }
        const std::size_t length = bytes[offset] - 0x82U;
        if (offset + 1 + length > bytes.size())
        {
            continue;
        }
        DirectorFrame frame;
        frame.target.assign(bytes.begin() + static_cast<std::ptrdiff_t>(offset + 1), bytes.begin() + static_cast<std::ptrdiff_t>(offset + 1 + length));
        if (frame.target.rfind("guildleveWork/", 0) != 0)
        {
            continue;
        }
        frame.values = std::move(values);
        frames.push_back(std::move(frame));
    }
    return frames;
}

bool IsFinish(const DirectorFrame& frame)
{
    return !frame.roster && frame.target == std::string(bahamut::protocol::map::kGuildleveSignalTarget) &&
           frame.values == PropertyValues{ { bahamut::protocol::map::kGuildleveSignalProperty, 0xff } };
}

// The closure is the last five frames, opened by the final info update; nothing follows it.
void ExpectClosure(const std::vector<DirectorFrame>& frames)
{
    namespace map   = bahamut::protocol::map;
    const auto info = std::find_if(frames.rbegin(), frames.rend(), [](const auto& frame)
                                   {
                                       return !frame.roster && frame.target == std::string(map::kGuildleveInfoTarget);
                                   });
    REQUIRE(info != frames.rend());
    const auto first = static_cast<std::size_t>(frames.rend() - info) - 1;
    REQUIRE(frames.size() == first + 5);
    CHECK(std::count_if(frames.begin(), frames.end(), IsFinish) == 1);
    REQUIRE(frames[first].values.size() == 12);
    // One objective row: a four-entrant roster's five targets over every wave, all defeated.
    // The second row is empty.
    CHECK(frames[first].values[0] == PropertyValue{ map::kGuildleveAimNumProperties[0], 5 });
    CHECK(frames[first].values[1] == PropertyValue{ map::kGuildleveAimNumNowProperties[0], 5 });
    CHECK(frames[first].values[3] == PropertyValue{ map::kGuildleveAimNumProperties[1], 0 });
    CHECK(frames[first].values[4] == PropertyValue{ map::kGuildleveAimNumNowProperties[1], 0 });
    CHECK(IsFinish(frames[first + 1]));
    CHECK(frames[first + 2].target == std::string(map::kGuildleveStartTarget));
    CHECK(frames[first + 2].values == PropertyValues{ { map::kGuildleveStartTimeProperty, 0 } });
    CHECK(frames[first + 3].target == std::string(map::kGuildleveMarkerTarget));
    REQUIRE(frames[first + 3].values.size() == 9);
    for (std::size_t index = 0; index < 9; ++index)
    {
        CHECK(frames[first + 3].values[index] == PropertyValue{ map::kGuildleveMarkerProperties[index / 3][index % 3], 0 });
    }
    CHECK(frames[first + 4].target == std::string(map::kGuildleveSignalTarget));
    CHECK(frames[first + 4].values == PropertyValues{ { map::kGuildleveSignalProperty, 0 } });
    for (std::size_t index = first; index < frames.size(); ++index)
    {
        CHECK_FALSE(frames[index].roster);
    }
}

// Runs Lua in the fixture's production host, as a test-bound content definition.
void RunLua(bahamut::test::BehestHarness& fixture, const std::string& code)
{
    auto* host = bahamut::map::MapEngineTestAccess::LuaHost(fixture.app.EngineForTest());
    REQUIRE(host != nullptr);
    sol::state_view state(host->RawState());
    const auto      result = state.safe_script(code, sol::script_pass_on_error);
    INFO(code);
    REQUIRE(result.valid());
}

std::optional<double> RunField(bahamut::test::BehestHarness& fixture, std::uint64_t runId, const std::string& field)
{
    const auto* host = bahamut::map::MapEngineTestAccess::LuaHost(fixture.app.EngineForTest());
    REQUIRE(host != nullptr);
    return host->GetGlobalNumber("bahamut.content.runs[" + std::to_string(runId) + "]." + field);
}

struct SavedReward
{
    std::uint32_t gil        = 0;
    std::uint32_t experience = 0;
};

// The rows the next login would read, which a lost save reply leaves unknown to the live session.
SavedReward SavedRewardRows(std::uint32_t characterId)
{
    const auto loaded = bahamut::map::LoadCharacterCore(characterId);
    REQUIRE(loaded.Succeeded());
    SavedReward saved;
    for (const auto& package : loaded.character->itemPackages)
    {
        for (const auto& item : package.items)
        {
            if (item.itemId == 1000001)
            {
                saved.gil += item.quantity;
            }
        }
    }
    saved.experience = loaded.character->classExperience.GetExperienceForClassId(bahamut::ClassId::Gla).value_or(0);
    return saved;
}

// Runs "!behest <verb>" for the session through the real GM dispatch, at GM level 4.
bahamut::test::EventCallResult GmBehest(bahamut::test::BehestHarness& fixture, std::string_view verb)
{
    fixture.app.Runtime().Sessions().GetSession(0x100)->character->gmLevel = 4;
    return bahamut::test::TestPlayer(fixture.app, 0x100).SendChat("!behest " + std::string(verb));
}

} // namespace

using bahamut::map::BehestPhase;
using bahamut::test::BehestHarness;

TEST_CASE("Behest sign-up admits once and starts two waves", "[map][behest]")
{
    BehestHarness fixture;
    REQUIRE(fixture.Visit().eligible);
    REQUIRE(fixture.Join());
    CHECK_FALSE(fixture.Join());
    fixture.Tick(1980);
    CHECK(fixture.Visit().phase == BehestPhase::Battle);
    CHECK(fixture.Areas() == 1);
    fixture.DefeatWave();
    CHECK(fixture.Visit().phase == BehestPhase::Battle);
    fixture.DefeatWave();
    CHECK(fixture.Visit().phase == BehestPhase::Reward);
}

TEST_CASE("Behest entry cancellation preserves the entry window", "[map][behest]")
{
    BehestHarness fixture;
    REQUIRE(fixture.Join());
    REQUIRE(fixture.Leave());
    CHECK(fixture.Visit().eligible);
    CHECK(fixture.Join());
}

TEST_CASE("Behest warden dispatch resolves the native player visit", "[map][behest]")
{
    BehestHarness fixture;
    WardenCall(fixture.Talk(), "eventTalkRequestJoin");
}

TEST_CASE("Behest warden timers reach the client before the dialog request", "[map][behest]")
{
    BehestHarness fixture;
    const auto    talk = fixture.Talk();
    WardenCall(talk, "eventTalkRequestJoin");
    const auto position = [&](std::uint16_t opcode, std::uint8_t subOp)
    {
        return std::find_if(talk.clientSends.begin(), talk.clientSends.end(), [&](const auto& entry)
                            {
                                return entry.opcode == opcode && !entry.payload.empty() && (opcode != 0x193 || entry.payload[0] == subOp);
                            });
    };
    const auto normal  = position(0x193, 0x10);
    const auto company = position(0x193, 0x11);
    const auto dialog  = position(0x130, 0);
    REQUIRE(normal != talk.clientSends.end());
    REQUIRE(company != talk.clientSends.end());
    REQUIRE(dialog != talk.clientSends.end());
    CHECK(normal < dialog);
    CHECK(company < dialog);
}

TEST_CASE("Behest success rewards once and keeps cooldown", "[map][behest]")
{
    BehestHarness fixture;
    REQUIRE(fixture.Join());
    fixture.Tick(1980);
    fixture.DefeatWave();
    fixture.DefeatWave();
    REQUIRE(fixture.Visit().reward);
    const auto gil        = fixture.Gil();
    const auto experience = fixture.Experience();
    REQUIRE(fixture.Claim());
    CHECK(fixture.Gil() == gil + 100);
    CHECK(fixture.Experience() == experience + 100);
    CHECK_FALSE(fixture.Claim());
    CHECK(fixture.Gil() == gil + 100);
    CHECK(fixture.Experience() == experience + 100);
    REQUIRE(fixture.Leave());
    CHECK(fixture.Areas() == 0);
    CHECK_FALSE(fixture.Join());
}

TEST_CASE("Behest reward lost save reply stays held for the cycle and never pays twice", "[map][behest][inventory][database]")
{
    // The save reply is lost either way: the reward saved behind it, or it rolled back.
    const bool    applied = GENERATE(true, false);
    BehestHarness fixture;
    Win(fixture);
    const auto gil        = fixture.Gil();
    const auto experience = fixture.Experience();

    // The interface only wraps the production database; the anchor takes no part in the case.
    bahamut::test::PlayerSpec anchor;
    anchor.sessionId = 0x102;
    anchor.name      = "Behest Interface Anchor";
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(bahamut::test::MakeTestCharacter(anchor));
    auto&                                                     db = dbInterface.db;
    db.onNextRealQuery(std::string(bahamut::map::kSaveCharacterClassExperienceSql), [&db, applied]
                       {
                           if (applied)
                           {
                               db.onNextCommit([]
                                               {
                                               },
                                               true);
                           }
                           else
                           {
                               db.onFailureOnce("COMMIT", 2013U);
                           }
                       });

    CHECK_FALSE(fixture.Claim());
    CHECK_FALSE(fixture.Visit().reward);
    const auto* session = fixture.app.Runtime().Sessions().GetSession(0x100);
    REQUIRE((session && session->character));
    CHECK(session->synthesisReloadPending);
    // Neither the gil nor the experience reaches the live session before the fenced reload.
    CHECK(fixture.Gil() == gil);
    CHECK(fixture.Experience() == experience);
    const auto expectedGil        = applied ? gil + 100 : gil;
    const auto expectedExperience = applied ? experience + 100 : experience;
    const auto rows               = SavedRewardRows(0x100);
    CHECK(rows.gil == expectedGil);
    CHECK(rows.experience == expectedExperience);

    // A held reward is refused without a write while the outcome is open.
    const auto calls = db.calls().size();
    CHECK_FALSE(fixture.Claim());
    CHECK(db.calls().size() == calls);

    fixture.app.Runtime().TickEventCoroutines(fixture.now * 1000);
    CHECK_FALSE(session->synthesisReloadPending);
    CHECK(fixture.Gil() == expectedGil);
    CHECK(fixture.Experience() == expectedExperience);

    // The cycle stays held after reload, so an unpaid reward is lost and a paid one is not repeated.
    CHECK_FALSE(fixture.Visit().reward);
    CHECK_FALSE(fixture.Claim());
    CHECK(fixture.Gil() == expectedGil);
    CHECK(fixture.Experience() == expectedExperience);
    const auto after = SavedRewardRows(0x100);
    CHECK(after.gil == expectedGil);
    CHECK(after.experience == expectedExperience);
}

TEST_CASE("Behest reward lost save reply reload publishes a gained level", "[map][behest][inventory][database]")
{
    BehestHarness fixture;
    Win(fixture);
    const auto growth = bahamut::tests::harness::MakeTestLevelGrowth();
    fixture.app.Runtime().SetLevelGrowth(growth);
    auto* session = fixture.app.Runtime().Sessions().GetSession(0x100);
    REQUIRE((session && session->character));
    // The 100 experience of the reward crosses into the next level.
    const auto classId = bahamut::ClassId::Gla;
    const auto level   = session->character->classLevels.GetLevelForClassId(classId).value_or(1);
    REQUIRE(session->character->classExperience.SetExperienceForClassId(classId, growth.ForLevel(static_cast<std::int16_t>(level))->expToNext - 50));

    bahamut::test::PlayerSpec anchor;
    anchor.sessionId = 0x102;
    anchor.name      = "Behest Interface Anchor";
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(bahamut::test::MakeTestCharacter(anchor));
    auto&                                                     db = dbInterface.db;
    db.onNextRealQuery(std::string(bahamut::map::kSaveCharacterClassExperienceSql), [&db]
                       {
                           db.onNextCommit([]
                                           {
                                           },
                                           true);
                       });
    CHECK_FALSE(fixture.Claim());
    CHECK(session->synthesisReloadPending);
    CHECK(session->character->classLevels.GetLevelForClassId(classId) == level);
    static_cast<void>(fixture.Drain());

    fixture.app.Runtime().TickEventCoroutines(fixture.now * 1000);
    CHECK_FALSE(session->synthesisReloadPending);
    CHECK(session->character->classLevels.GetLevelForClassId(classId) == level + 1);

    // The level reaches the client once, as the settlement's own award would have sent it.
    std::vector<bahamut::protocol::SubPacket> attained;
    REQUIRE(bahamut::map::runtime_detail::AppendExpAttainLevelRows(attained, session->character->id, static_cast<std::uint16_t>(level + 1), 1));
    REQUIRE(attained.size() == 1);
    const auto sends = fixture.Drain();
    CHECK(std::count_if(sends.clientSends.begin(), sends.clientSends.end(), [&](const auto& packet)
                        {
                            return packet.payload == attained.front().payload;
                        }) == 1);
}

TEST_CASE("Behest KO keeps the roster place but refuses the claim while down", "[map][behest]")
{
    BehestHarness fixture;
    REQUIRE(fixture.Join());
    fixture.Tick(1980);
    fixture.KnockOut();
    CHECK(fixture.Visit().phase == BehestPhase::Battle);
    CHECK(fixture.Visit().registered);
    CHECK(fixture.Areas() == 1);
    fixture.DefeatWave();
    fixture.DefeatWave();
    CHECK(fixture.Visit().phase == BehestPhase::Reward);
    CHECK_FALSE(fixture.Claim());
}

TEST_CASE("Behest KO entrants cannot sign up", "[map][behest]")
{
    BehestHarness fixture;
    fixture.KnockOut();
    CHECK_FALSE(fixture.Visit().eligible);
    CHECK_FALSE(fixture.Join());
}

TEST_CASE("Behest battle runs its full thirty minutes beside the next recruitment", "[map][behest]")
{
    BehestHarness fixture;
    fixture.AddPlayer(0x101);
    REQUIRE(fixture.Join());
    fixture.Tick(1980);
    fixture.Tick(3180);
    CHECK(fixture.Visit().phase == BehestPhase::Battle);
    fixture.Tick(3600);
    // The battle keeps its cycle and deadline. Its participant cannot sign up for the next one.
    const auto running = fixture.Visit();
    CHECK(running.phase == BehestPhase::Battle);
    CHECK(running.cycle == 1800);
    CHECK(running.registered);
    CHECK_FALSE(running.eligible);
    CHECK(fixture.Areas() == 1);
    // The camp recruits the next cycle beside it, counting the running cycle as uncleared.
    const auto next = fixture.Visit(0x101);
    CHECK(next.phase == BehestPhase::Entry);
    CHECK(next.cycle == 3600);
    CHECK(next.participants == 0);
    CHECK(next.uncleared == 1);
    REQUIRE(fixture.Join(0x101));
    fixture.Tick(3779);
    CHECK(fixture.Visit().phase == BehestPhase::Battle);
    CHECK(fixture.Areas() == 1);
    fixture.Tick(3780);
    CHECK(fixture.Areas() == 0);
    CHECK_FALSE(fixture.Visit().registered);
    CHECK_FALSE(fixture.Claim());
    // The next cycle's roster started its own battle at the same moment.
    CHECK(fixture.Visit(0x101).phase == BehestPhase::Battle);
    CHECK(BehestArea(fixture, 0x101));
}

TEST_CASE("Behest reward window and clear outlast the schedule rollover", "[map][behest]")
{
    BehestHarness fixture;
    fixture.AddPlayer(0x101);
    REQUIRE(fixture.Join());
    fixture.Tick(1980);
    SECTION("a clear before the rollover keeps its five-minute window")
    {
        fixture.Tick(3500);
        fixture.DefeatWave();
        fixture.DefeatWave();
        fixture.Tick(3600);
        CHECK(fixture.Visit().reward);
        CHECK(fixture.Visit(0x101).uncleared == 0);
        CHECK(fixture.Claim());
        fixture.Tick(3800);
        CHECK(fixture.Areas() == 0);
    }
    SECTION("a clear after the rollover ends the uncleared streak")
    {
        fixture.Tick(3600);
        REQUIRE(fixture.Visit(0x101).uncleared == 1);
        fixture.DefeatWave();
        fixture.DefeatWave();
        CHECK(fixture.Visit().reward);
        CHECK(fixture.Visit(0x101).uncleared == 0);
        CHECK(fixture.Claim());
    }
}

TEST_CASE("Behest rollover keeps the running encounter's uncleared bonus", "[map][behest]")
{
    BehestHarness fixture;
    fixture.AddPlayer(0x101);
    // An unattended first cycle leaves the next run one uncleared cycle.
    fixture.now = 0;
    REQUIRE(fixture.Visit().phase == BehestPhase::Entry);
    fixture.Tick(1800);
    REQUIRE(fixture.Join());
    REQUIRE(fixture.Visit().uncleared == 1);
    fixture.Tick(1980);
    SECTION("a clear before the rollover")
    {
        fixture.Tick(3500);
        fixture.DefeatWave();
        fixture.DefeatWave();
        fixture.Tick(3600);
        CHECK(fixture.Visit(0x101).uncleared == 0);
    }
    SECTION("a clear after the rollover")
    {
        fixture.Tick(3600);
        CHECK(fixture.Visit(0x101).uncleared == 2);
        fixture.DefeatWave();
        fixture.DefeatWave();
        CHECK(fixture.Visit(0x101).uncleared == 0);
    }
    REQUIRE(fixture.Visit().reward);
    CHECK(fixture.Visit().uncleared == 1);
}

TEST_CASE("Behest rollover refuses an early entrant still holding a reward", "[map][behest]")
{
    BehestHarness fixture;
    fixture.AddPlayer(0x101);
    REQUIRE(fixture.Join());
    REQUIRE(fixture.Join(0x101));
    fixture.Tick(1980);
    fixture.Tick(3400);
    fixture.Assist(0x101);
    fixture.DefeatWave();
    fixture.DefeatWave();
    fixture.DefeatWave();
    REQUIRE(fixture.Visit(0x101).reward);
    // The host's departure tears down the content group but keeps the other reward.
    REQUIRE(fixture.Leave());
    REQUIRE(fixture.app.Runtime().Sessions().GetSession(0x101)->currentContentGroupId == 0);
    REQUIRE(fixture.Visit(0x101).early);
    REQUIRE(fixture.Join(0x101));
    REQUIRE(fixture.Visit(0x101).cooldown);
    fixture.Tick(3600);
    CHECK(fixture.Visit().cycle == 3600);
    CHECK(fixture.Visit().participants == 0);
    CHECK_FALSE(fixture.Visit(0x101).cooldown);
    CHECK(fixture.Visit(0x101).cycle == 1800);
    CHECK(fixture.Visit(0x101).reward);
    CHECK(fixture.Claim(0x101));
}

TEST_CASE("Behest abandonment disconnect and zone departure clean content", "[map][behest]")
{
    BehestHarness fixture;
    REQUIRE(fixture.Join());
    fixture.Tick(1980);
    const auto targets = fixture.Targets();
    REQUIRE(targets.size() == 2);
    SECTION("abandonment")
    {
        CHECK(fixture.Leave());
    }
    SECTION("disconnect")
    {
        fixture.Depart(true);
    }
    SECTION("zone change")
    {
        fixture.Depart(false);
    }
    CHECK(fixture.Areas() == 0);
    for (const auto target : targets)
    {
        CHECK(fixture.app.Runtime().Mobs().Get(target) == nullptr);
    }
}

TEST_CASE("Behest refuses outside entry window and when full", "[map][behest]")
{
    BehestHarness fixture;
    SECTION("closed entry")
    {
        fixture.Tick(1980);
        CHECK_FALSE(fixture.Join());
    }
    SECTION("full entry with independently signed party members")
    {
        REQUIRE(fixture.Join());
        for (std::uint32_t index = 1; index <= 32; ++index)
        {
            const auto id = 0x100 + index;
            fixture.AddPlayer(id);
            CHECK(fixture.Join(id) == (index < 32));
        }
        CHECK(fixture.Visit().participants == 32);
    }
}

TEST_CASE("Behest refuses entrants below the level floor", "[map][behest]")
{
    BehestHarness fixture;
    fixture.app.Runtime().Sessions().GetSession(0x100)->character->parameters.mainSkillLevel = 9;
    const auto visit                                                                         = fixture.Visit();
    CHECK(visit.recommendedLevel == 10);
    CHECK_FALSE(visit.eligible);
    CHECK_FALSE(fixture.Join());
}

TEST_CASE("Behest warden shows the stock level hint to an entrant below the floor", "[map][behest]")
{
    BehestHarness fixture;
    fixture.app.Runtime().Sessions().GetSession(0x100)->character->parameters.mainSkillLevel = 9;
    const auto talk                                                                          = fixture.Talk();
    WardenCall(talk, "eventTalkCancel");
    // Warden bank row 157: the place's Behest is recommended for the level.
    const auto hint = std::find_if(talk.clientSends.begin(), talk.clientSends.end(), [](const auto& send)
                                   {
                                       const auto message = bahamut::test::ReadGameMessage(send);
                                       return message.has_value() && message->textId == 157;
                                   });
    CHECK(hint != talk.clientSends.end());
}

TEST_CASE("Behest stale confirmation cannot join the next schedule", "[map][behest]")
{
    BehestHarness fixture;
    const auto    visit = fixture.Visit();
    fixture.Tick(3600);
    CHECK_FALSE(fixture.app.Runtime().JoinBehest(0x100, fixture.wardenId, visit.cycle, fixture.now));
}

TEST_CASE("Behest party sign-ups preserve the social party", "[map][behest]")
{
    BehestHarness fixture;
    fixture.AddPlayer(0x101);
    bahamut::ipc::PartySync sync;
    sync.sessionId      = 0x100;
    sync.partyGroupId   = 0x8000000000000500ULL;
    sync.ownerActorId   = 0x100;
    sync.memberActorIds = { 0x100, 0x101 };
    REQUIRE(fixture.app.Runtime().Social().ProcessPartySync(sync).error == bahamut::map::MapRuntimeError::None);
    REQUIRE(fixture.Join(0x100));
    REQUIRE(fixture.Join(0x101));
    fixture.Tick(1980);
    const auto* owner = fixture.app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(owner->currentParty);
    CHECK(owner->currentParty->groupId == sync.partyGroupId);
    CHECK(owner->currentParty->memberActorIds == sync.memberActorIds);
    REQUIRE(fixture.Leave(0x101));
    CHECK(owner->currentParty->memberActorIds == sync.memberActorIds);
    REQUIRE(owner->directors.size() >= 1);
    CHECK(owner->directors.back().memberActorIds == std::vector<std::uint32_t>{ 0x100 });
}

TEST_CASE("Behest targets stream in public but fight only the roster", "[map][behest]")
{
    BehestHarness fixture;
    fixture.AddPlayer(0x101);
    REQUIRE(fixture.Join());
    fixture.Tick(1980);
    const auto targets = fixture.Targets();
    REQUIRE(targets.size() == 2);
    const auto* viewer = fixture.app.Runtime().Sessions().GetSession(0x101);
    REQUIRE(viewer->character);
    CHECK(viewer->character->currentContentInstanceId == 0);
    for (const auto target : targets)
    {
        CHECK(std::find(viewer->streamedActorIds.begin(), viewer->streamedActorIds.end(), target) != viewer->streamedActorIds.end());
    }
    const bahamut::map::TargetFind outsider(fixture.app.Runtime().Sessions(), fixture.app.Runtime().Mobs(), 0x101);
    const bahamut::map::TargetFind member(fixture.app.Runtime().Sessions(), fixture.app.Runtime().Mobs(), 0x100);
    const bahamut::map::TargetFind mob(fixture.app.Runtime().Sessions(), fixture.app.Runtime().Mobs(), targets.front());
    CHECK_FALSE(outsider.FindSingleTarget(targets.front()).has_value());
    CHECK_FALSE(mob.FindSingleTarget(0x101).has_value());
    CHECK(member.FindSingleTarget(targets.front()).has_value());
    CHECK(mob.FindSingleTarget(0x100).has_value());
}

TEST_CASE("Behest targets shed outsider enmity and exchange no damage with outsiders", "[map][behest]")
{
    BehestHarness fixture;
    fixture.AddPlayer(0x101);
    REQUIRE(fixture.Join());
    fixture.Tick(1980);
    const auto targets = fixture.Targets();
    REQUIRE_FALSE(targets.empty());
    const auto target   = targets.front();
    const auto outsider = fixture.app.Runtime().Sessions().GetSession(0x101)->ActorId();
    const auto member   = fixture.app.Runtime().Sessions().GetSession(0x100)->ActorId();
    // Healing a participant can hand an outsider enmity. The target drops it on its next tick.
    auto& runtime = fixture.app.Runtime();
    runtime.Mobs().GetOrCreate(target).enmity.AddEnmity(outsider, 1000.0);
    runtime.Mobs().GetOrCreate(target).enmity.AddEnmity(member, 1.0);
    static_cast<void>(runtime.TickMobAt(target, fixture.now * 1000));
    REQUIRE(runtime.Mobs().Get(target));
    CHECK_FALSE(runtime.Mobs().Get(target)->enmity.EnmityForEntity(outsider).has_value());
    CHECK(runtime.Mobs().Get(target)->enmity.EnmityForEntity(member).has_value());
    // Neither a hit nor a retaliation crosses the roster line.
    const auto hp = runtime.Mobs().Get(target)->Hp();
    CHECK(runtime.DamageMob(target, outsider, 10).actualDamageTaken == 0);
    CHECK(runtime.Mobs().Get(target)->Hp() == hp);
    const auto outsiderHp = runtime.Sessions().GetSession(0x101)->Hp();
    CHECK(runtime.DamagePlayer(0x101, target, 10, fixture.now * 1000).actualDamageTaken == 0);
    CHECK(runtime.Sessions().GetSession(0x101)->Hp() == outsiderHp);
    CHECK(runtime.DamageMob(target, member, 10).actualDamageTaken > 0);
}

TEST_CASE("Behest kill EXP skips a party member who did not sign up", "[map][behest]")
{
    BehestHarness fixture;
    fixture.app.Runtime().SetLevelGrowth(bahamut::tests::harness::MakeTestLevelGrowth());
    fixture.AddPlayer(0x101);
    bahamut::ipc::PartySync sync;
    sync.sessionId      = 0x100;
    sync.partyGroupId   = 0x8000000000000501ULL;
    sync.ownerActorId   = 0x100;
    sync.memberActorIds = { 0x100, 0x101 };
    REQUIRE(fixture.app.Runtime().Social().ProcessPartySync(sync).error == bahamut::map::MapRuntimeError::None);
    REQUIRE(fixture.Join(0x100));
    fixture.Tick(1980);
    const auto experience = [&](std::uint32_t id)
    {
        return fixture.app.Runtime().Sessions().GetSession(id)->character->classExperience.GetExperienceForClassId(bahamut::ClassId::Gla).value_or(0);
    };
    const auto member   = experience(0x100);
    const auto outsider = experience(0x101);
    fixture.DefeatWave();
    CHECK(experience(0x100) > member);
    CHECK(experience(0x101) == outsider);
}

TEST_CASE("Behest targets roll their species' content drops for the roster only", "[map][behest][loot]")
{
    BehestHarness fixture;
    auto&         runtime = fixture.app.Runtime();
    fixture.AddPlayer(0x101);
    bahamut::ipc::PartySync sync;
    sync.sessionId      = 0x100;
    sync.partyGroupId   = 0x8000000000000502ULL;
    sync.ownerActorId   = 0x100;
    sync.memberActorIds = { 0x100, 0x101 };
    REQUIRE(runtime.Social().ProcessPartySync(sync).error == bahamut::map::MapRuntimeError::None);
    // A material row, so the roll does not wait on crystal eligibility.
    const auto drops = std::make_shared<const bahamut::map::data::mobs::LootDefinition>(
        bahamut::map::data::mobs::LootDefinition{ { { 10007005U, 1U, 100.0 } } });
    runtime.SetContentMobDrops({ { 2205702U, drops } });
    // The last candidate would be the non-roster member.
    runtime.SetLootListRecipientDraw([](std::size_t count)
                                     {
                                         return count - 1U;
                                     });
    unsigned draws = 0U;
    runtime.SetNormalLootDraw([&draws]
                              {
                                  ++draws;
                                  return 0.0;
                              });
    REQUIRE(fixture.Join(0x100));
    fixture.Tick(1980);
    const auto targets = fixture.Targets();
    REQUIRE(targets.size() == 2);
    for (const auto target : targets)
    {
        REQUIRE(runtime.Mobs().Get(target));
        CHECK(runtime.Mobs().Get(target)->loot == drops);
    }
    fixture.DefeatWave();
    CHECK(draws == 2U);
    // The party member who did not sign up is given none of the rolled drops.
    CHECK(ListedLoot(fixture, 0x100) == std::vector<std::uint32_t>{ 10007005U, 10007005U });
    CHECK(ListedLoot(fixture, 0x101).empty());
}

TEST_CASE("Behest targets drop for a roster killer after their claimant leaves the roster", "[map][behest][loot]")
{
    BehestHarness fixture;
    auto&         runtime = fixture.app.Runtime();
    fixture.AddPlayer(0x101);
    for (const std::uint32_t sessionId : { 0x100U, 0x101U })
    {
        bahamut::ipc::PartySync sync;
        sync.sessionId      = sessionId;
        sync.partyGroupId   = 0x8000000000000503ULL;
        sync.ownerActorId   = 0x100;
        sync.memberActorIds = { 0x100, 0x101 };
        REQUIRE(runtime.Social().ProcessPartySync(sync).error == bahamut::map::MapRuntimeError::None);
    }
    const auto drops = std::make_shared<const bahamut::map::data::mobs::LootDefinition>(
        bahamut::map::data::mobs::LootDefinition{ { { 10007005U, 1U, 100.0 } } });
    runtime.SetContentMobDrops({ { 2205702U, drops } });
    // The last candidate would be the non-roster member.
    runtime.SetLootListRecipientDraw([](std::size_t count)
                                     {
                                         return count - 1U;
                                     });
    unsigned draws = 0U;
    runtime.SetNormalLootDraw([&draws]
                              {
                                  ++draws;
                                  return 0.0;
                              });
    REQUIRE(fixture.Join(0x100));
    REQUIRE(fixture.Join(0x101));
    fixture.Tick(1980);
    const auto targets = fixture.Targets();
    REQUIRE_FALSE(targets.empty());
    const auto target   = targets.front();
    const auto claimant = runtime.Sessions().GetSession(0x101)->ActorId();
    fixture.app.DamageMob(target, claimant, 1);
    REQUIRE(runtime.Mobs().Get(target));
    REQUIRE(runtime.Mobs().Get(target)->claim);
    REQUIRE(runtime.Mobs().Get(target)->claim->holderActorId == claimant);
    // The claimant leaves the roster but stays in the zone, so the claim stands.
    runtime.Sessions().GetSession(0x101)->currentContentGroupId = 0;
    fixture.app.DamageMob(target, runtime.Sessions().GetSession(0x100)->ActorId(), 100000);
    CHECK(draws == 1U);
    CHECK(ListedLoot(fixture, 0x100) == std::vector<std::uint32_t>{ 10007005U });
    CHECK(ListedLoot(fixture, 0x101).empty());
}

TEST_CASE("Behest targets keep the drops of a species the zone places", "[map][behest][loot]")
{
    BehestHarness fixture;
    auto&         runtime = fixture.app.Runtime();
    const auto    content = std::make_shared<const bahamut::map::data::mobs::LootDefinition>(
        bahamut::map::data::mobs::LootDefinition{ { { 10007005U, 1U, 100.0 } } });
    const auto field = std::make_shared<const bahamut::map::data::mobs::LootDefinition>(
        bahamut::map::data::mobs::LootDefinition{ { { 10007005U, 1U, 25.0 } } });
    runtime.SetContentMobDrops({ { 2205702U, content } });
    // The harness's field placement of the objective species, which carries its own drops.
    const auto* warden = fixture.lookup.FindByActorId(fixture.wardenId);
    REQUIRE(warden);
    bahamut::map::AmbientMobSpawn spawn;
    spawn.spawn              = bahamut::test::ProductionActorSpawnDefinitions(166).front();
    spawn.spawn.actorClassId = 2205702;
    spawn.spawn.requiredQuestIds.clear();
    spawn.bnpcId            = 950;
    spawn.spawn.actorId     = bahamut::map::MakeNpcActorId(warden->spawn.zoneId, bahamut::map::kAmbientMobActorNumberBase + 1);
    spawn.spawn.actorNumber = bahamut::map::kAmbientMobActorNumberBase + 1;
    spawn.spawn.zoneId      = warden->spawn.zoneId;
    spawn.spawn.position    = warden->spawn.position;
    spawn.spawn.privateAreaName.clear();
    spawn.spawn.privateAreaLevel = 0;
    spawn.spawn.battleKind       = bahamut::map::ScriptActorBattleKind::HostileBattleNpc;
    spawn.poolOverrides.hp       = 100;
    spawn.level                  = 1;
    spawn.maxLevel               = 1;
    spawn.loot                   = field;
    runtime.SetAmbientMobSpawns({ spawn });
    REQUIRE(fixture.Join());
    fixture.Tick(1980);
    const auto targets = fixture.Targets();
    REQUIRE(targets.size() == 2);
    for (const auto target : targets)
    {
        REQUIRE(runtime.Mobs().Get(target));
        CHECK(runtime.Mobs().Get(target)->loot == field);
    }
}

TEST_CASE("Behest disconnect after an early sign-up restores the saved timer", "[map][behest][database]")
{
    BehestHarness fixture;
    // Early sign-up for the next cycle opens five minutes before it.
    fixture.Tick(3300);
    REQUIRE(fixture.Visit().early);
    REQUIRE(fixture.Join());
    REQUIRE(fixture.Visit().earlyRegistered);
    CHECK(fixture.Visit().cooldown);
    fixture.Depart(true);
    const auto loaded = bahamut::map::LoadCharacterCore(0x100);
    REQUIRE(loaded.Succeeded());
    CHECK(loaded.character->timers.GetValue(bahamut::map::CharacterTimerSlot::Behests) == 0);
}

TEST_CASE("Behest objective rows select the request target by the class's display ID", "[map][behest]")
{
    BehestHarness fixture;
    // Class and display IDs differ by more than a fixed offset: 2201413 shows as 3201412.
    // The fixture class maps to the camp's second request target.
    bahamut::map::AmbientMobSpawn species;
    species.spawn.actorClassId  = 2205702;
    species.spawn.displayNameId = 3203901;
    fixture.app.Runtime().SetMobSpeciesTemplates({ { 2205702, species } });
    REQUIRE(fixture.Join());
    fixture.Tick(1980);
    const auto frames = DirectorFrames(fixture.app.Runtime().DrainPendingSessionSends(0x100));
    const auto info   = std::find_if(frames.begin(), frames.end(), [](const auto& frame)
                                     {
                                       return !frame.roster && frame.target == std::string(bahamut::protocol::map::kGuildleveInfoTarget);
                                     });
    REQUIRE(info != frames.end());
    REQUIRE(info->values.size() == 12);
    CHECK(info->values[2] == PropertyValue{ bahamut::protocol::map::kGuildleveUiStateProperties[0], 2 });
    // The running clock goes under its own target, ahead of the signal.
    const auto clock = std::find_if(info, frames.end(), [](const auto& frame)
                                    {
                                        return !frame.roster && frame.target == std::string(bahamut::protocol::map::kGuildleveStartTarget);
                                    });
    REQUIRE(clock != frames.end());
    REQUIRE(clock->values.size() == 1);
    CHECK(clock->values[0].first == bahamut::protocol::map::kGuildleveStartTimeProperty);
    CHECK(clock->values[0].second > 0);
    REQUIRE(std::next(clock) != frames.end());
    CHECK(std::next(clock)->target == std::string(bahamut::protocol::map::kGuildleveSignalTarget));
    CHECK(std::next(clock)->values == PropertyValues{ { bahamut::protocol::map::kGuildleveSignalProperty, 1 } });
}

TEST_CASE("Behest warden binds Join operands and applies confirmation", "[map][behest]")
{
    BehestHarness fixture;
    const auto    args = WardenCall(fixture.Talk(), "eventTalkRequestJoin");
    REQUIRE(args.size() == 5);
    CHECK(args[0].numberValue == 180);
    CHECK(args[1].numberValue == 0);
    CHECK(args[2].numberValue == 1005);
    CHECK(args[3].numberValue == 10);
    CHECK(args[4].numberValue == 0);
    SECTION("accept")
    {
        WardenCall(fixture.Reply(1), "eventTalkStep01");
        CHECK(fixture.Visit().registered);
    }
    SECTION("boolean acceptance calibration")
    {
        WardenCall(fixture.ReplyBoolean(true), "eventTalkStep01");
        CHECK(fixture.Visit().registered);
    }
    SECTION("decline")
    {
        WardenCall(fixture.Reply(2), "eventTalkStep02");
        CHECK_FALSE(fixture.Visit().registered);
    }
    SECTION("widget cancel")
    {
        WardenCall(fixture.Reply(-3), "eventTalkCancel");
        CHECK_FALSE(fixture.Visit().registered);
    }
    SECTION("retry result cannot authorize admission")
    {
        WardenCall(fixture.Reply(3), "eventTalkCancel");
        CHECK_FALSE(fixture.Visit().registered);
    }
    SECTION("default answer")
    {
        WardenCall(fixture.Reply(0), "eventTalkCancel");
        CHECK_FALSE(fixture.Visit().registered);
    }
    SECTION("boolean refusal")
    {
        WardenCall(fixture.ReplyBoolean(false), "eventTalkCancel");
        CHECK_FALSE(fixture.Visit().registered);
    }
    SECTION("stale positive answer")
    {
        fixture.Tick(3600);
        WardenCall(fixture.Reply(1), "eventTalkCancel");
        CHECK_FALSE(fixture.Visit().registered);
    }
    REQUIRE(fixture.Reply(0).succeeded);
}

TEST_CASE("Behest warden refuses a roster filled during confirmation", "[map][behest]")
{
    BehestHarness fixture;
    WardenCall(fixture.Talk(), "eventTalkRequestJoin");
    for (std::uint32_t id = 0x101; id <= 0x120; ++id)
    {
        fixture.AddPlayer(id);
        REQUIRE(fixture.Join(id));
    }
    WardenCall(fixture.Reply(1), "eventTalkStep03");
    CHECK_FALSE(fixture.Visit().registered);
    REQUIRE(fixture.Reply(0).succeeded);
}

TEST_CASE("Behest Cancel and GiveUp use distinct confirmations", "[map][behest]")
{
    BehestHarness fixture;
    REQUIRE(fixture.Join());
    SECTION("Cancel No keeps registration")
    {
        WardenCall(fixture.Talk(), "eventTalkRequestCancel");
        WardenCall(fixture.Reply(1), "eventTalkCancel");
        CHECK(fixture.Visit().registered);
    }
    SECTION("Cancel Yes withdraws")
    {
        WardenCall(fixture.Talk(), "eventTalkRequestCancel");
        WardenCall(fixture.Reply(2), "eventTalkCancel");
        CHECK_FALSE(fixture.Visit().registered);
    }
    SECTION("late Cancel Yes cannot withdraw from battle")
    {
        WardenCall(fixture.Talk(), "eventTalkRequestCancel");
        fixture.Tick(1980);
        WardenCall(fixture.Reply(2), "eventTalkCancel");
        CHECK(fixture.Visit().registered);
        CHECK(fixture.Visit().phase == BehestPhase::Battle);
        CHECK(fixture.Areas() == 1);
    }
    SECTION("GiveUp No keeps the encounter")
    {
        fixture.Tick(1980);
        WardenCall(fixture.Talk(), "eventTalkRequestGiveUp");
        WardenCall(fixture.Reply(2), "eventTalkCancel");
        CHECK(fixture.Visit().registered);
    }
    SECTION("GiveUp Yes closes the encounter")
    {
        fixture.Tick(1980);
        WardenCall(fixture.Talk(), "eventTalkRequestGiveUp");
        WardenCall(fixture.Reply(1), "eventTalkCancel");
        // The warden handler leaves teardown to the map tick.
        fixture.Tick(fixture.now);
        CHECK(fixture.Areas() == 0);
    }
    SECTION("late GiveUp Yes cannot discard a newly earned reward")
    {
        fixture.Tick(1980);
        WardenCall(fixture.Talk(), "eventTalkRequestGiveUp");
        fixture.DefeatWave();
        fixture.DefeatWave();
        WardenCall(fixture.Reply(1), "eventTalkCancel");
        CHECK(fixture.Visit().reward);
    }
    REQUIRE(fixture.Reply(0).succeeded);
}

TEST_CASE("Behest End formats transport and preserves refused rewards", "[map][behest]")
{
    BehestHarness fixture;
    Win(fixture);
    const auto gil  = fixture.Gil();
    const auto args = WardenCall(fixture.Talk(), "eventTalkRequestEnd");
    REQUIRE(args.size() == 2);
    CHECK(args[0].numberValue == 1280002);
    CHECK(args[1].numberValue == 0);
    SECTION("remain collects once")
    {
        REQUIRE(fixture.Reply(2).succeeded);
        CHECK(fixture.Gil() == gil + kWardenGil);
        CHECK_FALSE(fixture.End(2));
        CHECK(fixture.Areas() == 1);
    }
    SECTION("cancel leaves the reward available")
    {
        REQUIRE(fixture.Reply(3).succeeded);
        CHECK(fixture.Gil() == gil);
        CHECK(fixture.Visit().reward);
    }
    SECTION("widget cancel leaves the reward available")
    {
        REQUIRE(fixture.Reply(-3).succeeded);
        CHECK(fixture.Gil() == gil);
        CHECK(fixture.Visit().reward);
    }
    SECTION("expired confirmation refuses the reward")
    {
        fixture.Tick(2280);
        REQUIRE(fixture.Reply(2).succeeded);
        CHECK(fixture.Gil() == gil);
    }
}

TEST_CASE("Behest End return uses the free content return owner", "[map][behest]")
{
    BehestHarness fixture;
    Win(fixture);
    const auto* player = fixture.app.Runtime().Sessions().GetSession(0x100);
    const auto  anima  = player->character->anima;
    const auto  gil    = fixture.Gil();
    WardenCall(fixture.Talk(), "eventTalkRequestEnd");
    WardenCall(fixture.Reply(1), "eventTalkCancel");
    REQUIRE(fixture.Reply(0).succeeded);
    CHECK(fixture.Gil() == gil + kWardenGil);
    CHECK(player->character->position.x == 10);
    CHECK(player->character->anima == anima);
    // The warden handler leaves teardown to the map tick.
    fixture.Tick(fixture.now);
    CHECK(fixture.Areas() == 0);
    CHECK_FALSE(fixture.End(1));
}

TEST_CASE("Behest timers preserve separate whole second endpoints", "[map][behest]")
{
    BehestHarness fixture;
    fixture.SetCompanyTimer(100000);
    static_cast<void>(fixture.Drain());
    fixture.Visit();
    auto       sends = fixture.app.Runtime().DrainPendingSessionSends(0x100);
    const auto check = [&](std::uint8_t subOp, std::uint32_t offset)
    {
        const auto packet = std::find_if(sends.begin(), sends.end(), [&](const auto& entry)
                                         {
                                             return entry.GameOpcode() == 0x193 && entry.payload[0] == subOp;
                                         });
        REQUIRE(packet != sends.end());
        REQUIRE(packet->gameMessage);
        CHECK(packet->gameMessage->timestamp == fixture.now);
        CHECK(Little32(packet->payload, 4) == offset);
    };
    check(0x10, 0);
    check(0x11, 98200);
    fixture.SetCompanyTimer(0);
    fixture.Visit();
    sends = fixture.app.Runtime().DrainPendingSessionSends(0x100);
    check(0x11, 0xffffffff);
    fixture.SetCompanyTimer(100000);
    REQUIRE(fixture.Join());
    static_cast<void>(fixture.Drain());
    fixture.Tick(1980);
    // The start publishes no timers. The next warden visit does.
    fixture.Visit();
    sends = fixture.app.Runtime().DrainPendingSessionSends(0x100);
    // The retry timer runs 25 minutes from registration at 1800, which is when early sign-up opens.
    check(0x10, 1320);
    check(0x11, 98020);
}

TEST_CASE("Behest saved cooldown is republished at zone-in", "[map][behest]")
{
    BehestHarness fixture;
    auto&         timers  = fixture.app.Runtime().Sessions().GetSession(0x100)->character->timers;
    const auto    setTime = [&](std::uint64_t endpoint)
    {
        timers.values[static_cast<std::size_t>(bahamut::map::CharacterTimerSlot::Behests)] = static_cast<std::uint32_t>(endpoint);
    };
    const auto zoneInTimers = [&]
    {
        static_cast<void>(fixture.Drain());
        const auto arrived = bahamut::test::TestPlayer(fixture.app, 0x100).CompleteZoneIn();
        REQUIRE(arrived.succeeded);
        auto       sends   = arrived.clientSends;
        const auto pending = fixture.Drain();
        sends.insert(sends.end(), pending.clientSends.begin(), pending.clientSends.end());
        std::erase_if(sends, [](const auto& send)
                      {
                          return send.opcode != 0x193 || send.payload.empty() || send.payload[0] != 0x10;
                      });
        return sends;
    };

    fixture.SetCompanyTimer(0);
    setTime(fixture.now + 100000);
    const auto running = zoneInTimers();
    REQUIRE(running.size() == 1);
    CHECK(Little32(running.front().payload, 4) == 100000);

    setTime(fixture.now);
    CHECK(zoneInTimers().empty());
}

TEST_CASE("Behest request Director projects to participants and closes", "[map][behest]")
{
    BehestHarness fixture;
    fixture.AddPlayer(0x101);
    REQUIRE(fixture.Join());
    REQUIRE(fixture.Join(0x101));
    fixture.Tick(1980);
    for (const auto id : { 0x100U, 0x101U })
    {
        const auto* session = fixture.app.Runtime().Sessions().GetSession(id);
        REQUIRE(session->currentContentGroupId != 0);
        const auto sends       = fixture.app.Runtime().DrainPendingSessionSends(id);
        const auto instantiate = std::find_if(sends.begin(), sends.end(), [](const auto& packet)
                                              {
                                                  return packet.GameOpcode() == 0xcc && packet.payload.size() > 0x44 && packet.payload[0x24] == 'R';
                                              });
        REQUIRE(instantiate != sends.end());
        const auto decoded = bahamut::map::DecodeLuaParams(std::span<const std::uint8_t>(instantiate->payload).subspan(0x44));
        REQUIRE(decoded.Succeeded());
        REQUIRE(decoded.arguments.size() == 13);
        CHECK(decoded.arguments[0].stringValue == "/Director/Guildleve/RequestDirector");
        CHECK(decoded.arguments[6].numberValue == 0x4e25);
        CHECK(decoded.arguments[7].numberValue == 1);
        CHECK(decoded.arguments[8].numberValue == 5);
        CHECK(decoded.arguments[12].numberValue == 1280002);
        CHECK(std::any_of(sends.begin(), sends.end(), [](const auto& packet)
                          {
                              return packet.GameOpcode() == 0x137;
                          }));
    }
    REQUIRE(fixture.Leave(0x101));
    CHECK(fixture.app.Runtime().Sessions().GetSession(0x101)->currentContentGroupId == 0);
    // The battle outlasts the rollover and closes at its own deadline.
    fixture.Tick(3780);
    const auto* owner = fixture.app.Runtime().Sessions().GetSession(0x100);
    CHECK(owner->currentContentGroupId == 0);
    CHECK(owner->contentGroups.empty());
}

TEST_CASE("Behest reward rights survive the owner's departure", "[map][behest]")
{
    BehestHarness fixture;
    fixture.AddPlayer(0x101);
    const auto directorCount = fixture.app.Runtime().Sessions().GetSession(0x101)->directors.size();
    REQUIRE(fixture.Join());
    REQUIRE(fixture.Join(0x101));
    fixture.Tick(1980);
    fixture.Assist(0x101);
    // Two entrants scale the three targets to four, in waves of two, one and one.
    fixture.DefeatWave();
    fixture.DefeatWave();
    fixture.DefeatWave();
    REQUIRE(fixture.Visit(0x101).reward);
    const auto targets = fixture.Targets();
    SECTION("End Yes")
    {
        WardenCall(fixture.Talk(), "eventTalkRequestEnd");
        WardenCall(fixture.Reply(1), "eventTalkCancel");
        REQUIRE(fixture.Reply(0).succeeded);
    }
    SECTION("disconnect before claiming")
    {
        fixture.Depart(true);
    }
    SECTION("zone departure before claiming")
    {
        fixture.Depart(false);
    }
    SECTION("GiveUp after claiming")
    {
        REQUIRE(fixture.Claim());
        WardenCall(fixture.Talk(), "eventTalkRequestGiveUp");
        WardenCall(fixture.Reply(1), "eventTalkCancel");
        REQUIRE(fixture.Reply(0).succeeded);
    }
    // The warden handler leaves teardown to the map tick.
    fixture.Tick(fixture.now);
    CHECK(fixture.Areas() == 0);
    for (const auto target : targets)
    {
        CHECK(fixture.app.Runtime().Mobs().Get(target) == nullptr);
    }
    const auto* remaining = fixture.app.Runtime().Sessions().GetSession(0x101);
    CHECK(remaining->currentContentGroupId == 0);
    CHECK(remaining->directors.size() == directorCount);
    fixture.Tick(1981);
    REQUIRE(fixture.Visit(0x101).reward);
    CHECK(fixture.Visit(0x101).participants == 1);
    CHECK(fixture.Claim(0x101));
    CHECK_FALSE(fixture.Claim(0x101));
    CHECK(fixture.Leave(0x101));
    CHECK(fixture.Visit(0x101).phase == BehestPhase::Closed);
}

TEST_CASE("Behest detached reward rights expire on schedule", "[map][behest]")
{
    BehestHarness fixture;
    fixture.AddPlayer(0x101);
    REQUIRE(fixture.Join());
    REQUIRE(fixture.Join(0x101));
    fixture.Tick(1980);
    fixture.Assist(0x101);
    fixture.DefeatWave();
    fixture.DefeatWave();
    fixture.DefeatWave();
    REQUIRE(fixture.End(1));
    REQUIRE(fixture.Visit(0x101).reward);
    fixture.Tick(2280);
    CHECK_FALSE(fixture.Claim(0x101));
    CHECK(fixture.Visit(0x101).phase == BehestPhase::Closed);
}

TEST_CASE("Behest failed starts do not consume cooldowns", "[map][behest]")
{
    BehestHarness fixture;
    fixture.AddPlayer(0x101);
    const auto directorCount = fixture.app.Runtime().Sessions().GetSession(0x100)->directors.size();
    REQUIRE(fixture.Join());
    REQUIRE(fixture.Join(0x101));
    SECTION("director projection fails")
    {
        fixture.app.Runtime().Sessions().GetSession(0x100)->nextDirectorId = std::numeric_limits<std::uint32_t>::max();
    }
    SECTION("first wave has no species to spawn")
    {
        fixture.RunLua("bahamut.behests.sites[1500013].pools[1].objectives[1].classId = 1");
    }
    fixture.Tick(1980);
    CHECK(fixture.Areas() == 0);
    for (const auto id : { 0x100U, 0x101U })
    {
        CHECK(fixture.Visit(id).phase == BehestPhase::Closed);
        CHECK_FALSE(fixture.Visit(id).cooldown);
        const auto* session = fixture.app.Runtime().Sessions().GetSession(id);
        CHECK(session->currentContentGroupId == 0);
        CHECK(session->directors.size() == directorCount);
    }
}

TEST_CASE("Behest expired cooldown permits the next recruitment", "[map][behest]")
{
    BehestHarness fixture;
    REQUIRE(fixture.Join());
    fixture.Tick(1980);
    REQUIRE(fixture.Visit().cooldown);
    fixture.Tick(3480);
    CHECK_FALSE(fixture.Visit().cooldown);
    // A battle still running holds its participant until they leave it.
    REQUIRE(fixture.Leave());
    fixture.Tick(3600);
    CHECK(fixture.Visit().eligible);
}

TEST_CASE("Behest fallback player exposes End through its handler", "[map][behest]")
{
    BehestHarness                       fixture;
    const auto&                         session = *fixture.app.Runtime().Sessions().GetSession(0x100);
    bahamut::map::MapLuaDispatchContext context{ session, session.zoneId, 1, 0, {}, {}, {}, {}, std::nullopt };
    bool                                called = false;
    context.behestHandler                      = [&](std::uint32_t sessionId, std::uint64_t generation, std::string_view name, std::span<const bahamut::lua::LuaHandleValue>)
        -> std::optional<bahamut::lua::LuaHandleValue>
    {
        called = sessionId == session.sessionId && generation == session.registrationGeneration && name == "endBehest";
        return bahamut::lua::LuaHandleValue(true);
    };
    bahamut::map::MapLuaHandleResolver resolver(std::move(context));
    const bahamut::lua::LuaEntityKey   key{ session.ActorId() };
    const auto                         player = resolver.ResolveEntity(key);
    REQUIRE(player);
    const auto* table = player->AsTable();
    REQUIRE(table);
    const auto method = table->fields.find("endBehest");
    REQUIRE(method != table->fields.end());
    const auto* binding = std::get_if<bahamut::lua::LuaHandleMethod>(&method->second.value);
    REQUIRE(binding);
    CHECK(binding->name == "endBehest");
    const auto outcome = resolver.CallEntityMethod(key, binding->name, {});
    REQUIRE(outcome);
    CHECK(std::get<bool>(outcome->value));
    CHECK(called);
}

TEST_CASE("Behest End reports a collected reward when return fails", "[map][behest]")
{
    BehestHarness fixture;
    Win(fixture);
    const auto gil      = fixture.Gil();
    auto*      player   = fixture.app.Runtime().Sessions().GetSession(0x100);
    const auto zoneId   = player->zoneId;
    const auto position = player->character->position;
    SECTION("native outcome")
    {
        // A stale session zone makes the existing same-zone move planner refuse.
        player->zoneId    = 132;
        const auto result = fixture.app.Runtime().EndBehest(0x100, fixture.wardenId, fixture.Visit().cycle, fixture.now, 1, fixture.reward);
        CHECK(result.rewarded);
        CHECK(result.returnFailed);
    }
    SECTION("warden message")
    {
        WardenCall(fixture.Talk(), "eventTalkRequestEnd");
        // Inject after coroutine ownership validation, inside the native End handler.
        fixture.app.Runtime().SetBehestClock([&fixture, player]
                                             {
                                                 player->zoneId = 132;
                                                 return fixture.now;
                                             });
        const auto reply = fixture.Reply(1);
        player->zoneId   = zoneId;
        fixture.app.Runtime().SetBehestClock([&fixture]
                                             {
                                                 return fixture.now;
                                             });
        WardenCall(reply, "eventTalkCancel");
        CHECK(HasText(reply, "Your reward was collected, but the return to camp failed."));
        CHECK_FALSE(HasText(reply, "The reward is no longer available."));
        REQUIRE(fixture.Reply(0).succeeded);
    }
    player->zoneId = zoneId;
    // The native call pays the harness amount. The warden pays the computed one.
    const auto paid = fixture.Gil() - gil;
    CHECK((paid == 100 || paid == kWardenGil));
    CHECK(player->character->position.x == position.x);
    CHECK_FALSE(fixture.Claim());
    CHECK_FALSE(fixture.End(1));
    CHECK(fixture.Gil() == gil + paid);
}

TEST_CASE("Behest continues after host leaves during battle", "[map][behest]")
{
    BehestHarness fixture;
    fixture.AddPlayer(0x101);
    REQUIRE(fixture.Join(0x100));
    REQUIRE(fixture.Join(0x101));
    fixture.Tick(1980);
    REQUIRE(fixture.Visit(0x101).phase == BehestPhase::Battle);
    const auto* original = BehestArea(fixture, 0x100);
    REQUIRE(original);
    const auto targets = original->spawnedActorIds;
    const auto slot    = original->instanceSlot;
    REQUIRE(targets.size() == 2);
    const auto* director = BehestDirector(fixture, 0x100);
    REQUIRE(director);
    const auto directorActorId = director->actorId;
    const auto directorId      = director->directorId;
    const bool completeFirst   = GENERATE(true, false);
    SECTION("host LeaveBehest")
    {
        REQUIRE(fixture.Leave(0x100));
    }
    SECTION("host session end")
    {
        static_cast<void>(fixture.app.Runtime().ProcessSessionEnd({ 0x100, {} }));
    }

    // The remaining participant owns the storage and the encounter is otherwise unchanged.
    const auto visit = fixture.Visit(0x101);
    REQUIRE(visit.registered);
    CHECK(visit.phase == BehestPhase::Battle);
    CHECK(visit.participants == 1);
    const auto* host = fixture.app.Runtime().Sessions().GetSession(0x101);
    REQUIRE(host);
    const auto* moved = BehestArea(fixture, 0x101);
    REQUIRE(moved);
    CHECK(moved->ownerSessionId == 0x101);
    CHECK(moved->starterActorId == host->ActorId());
    CHECK(moved->instanceSlot == slot);
    CHECK(moved->directorActorId == directorActorId);
    CHECK(moved->spawnedActorIds == targets);
    CHECK(BehestDirectorCount(fixture, 0x101) == 1);
    const auto* movedDirector = BehestDirector(fixture, 0x101);
    REQUIRE(movedDirector);
    CHECK(movedDirector->actorId == directorActorId);
    CHECK(movedDirector->directorId == directorId);
    CHECK_FALSE(movedDirector->isParticipantMirror);
    CHECK(movedDirector->memberActorIds == std::vector<std::uint32_t>{ 0x101 });
    CHECK(host->currentContentGroupId != 0);
    CHECK(std::any_of(host->contentGroups.begin(), host->contentGroups.end(), [&](const auto& group)
                      {
                          return group.groupId == host->currentContentGroupId && group.ownerSessionId == 0x101 && group.directorActorId == directorActorId;
                      }));
    for (const auto target : targets)
    {
        CHECK(fixture.app.Runtime().Mobs().Get(target) != nullptr);
    }
    if (const auto* departed = fixture.app.Runtime().Sessions().GetSession(0x100))
    {
        CHECK(BehestArea(fixture, 0x100) == nullptr);
        CHECK(BehestDirectorCount(fixture, 0x100) == 0);
        CHECK(departed->currentContentGroupId == 0);
        CHECK_FALSE(fixture.Visit(0x100).registered);
    }

    if (completeFirst)
    {
        // The roster of two frozen at the start keeps four targets, in waves of two, one and one.
        DefeatWaveOn(fixture, 0x101, 0x101);
        CHECK(fixture.Visit(0x101).phase == BehestPhase::Battle);
        REQUIRE(BehestArea(fixture, 0x101));
        CHECK(BehestArea(fixture, 0x101)->spawnedActorIds.size() == 3);
        DefeatWaveOn(fixture, 0x101, 0x101);
        CHECK(fixture.Visit(0x101).phase == BehestPhase::Battle);
        REQUIRE(BehestArea(fixture, 0x101));
        CHECK(BehestArea(fixture, 0x101)->spawnedActorIds.size() == 4);
        DefeatWaveOn(fixture, 0x101, 0x101);
        REQUIRE(fixture.Visit(0x101).reward);
        const auto gil = GilOf(fixture, 0x101);
        REQUIRE(fixture.Claim(0x101));
        CHECK(GilOf(fixture, 0x101) == gil + 100);
    }
    REQUIRE(BehestArea(fixture, 0x101));
    const auto spawned = BehestArea(fixture, 0x101)->spawnedActorIds;

    // The last departure closes the encounter and frees its slot, mobs, area and director.
    REQUIRE(fixture.Leave(0x101));
    CHECK(fixture.Visit(0x101).phase == BehestPhase::Closed);
    CHECK(BehestArea(fixture, 0x101) == nullptr);
    CHECK(BehestDirectorCount(fixture, 0x101) == 0);
    CHECK(fixture.app.Runtime().Sessions().GetSession(0x101)->currentContentGroupId == 0);
    for (const auto target : spawned)
    {
        CHECK(fixture.app.Runtime().Mobs().Get(target) == nullptr);
    }
    fixture.Tick(3600);
    REQUIRE(fixture.Join(0x101));
    fixture.Tick(3780);
    const auto* next = BehestArea(fixture, 0x101);
    REQUIRE(next);
    CHECK(next->instanceSlot == slot);
    CHECK(next->spawnedActorIds == targets);
}

TEST_CASE("Behest resolution closes presentation once", "[map][behest]")
{
    BehestHarness fixture;
    for (std::uint32_t id = 0x101; id <= 0x103; ++id)
    {
        fixture.AddPlayer(id);
    }
    for (std::uint32_t id = 0x100; id <= 0x103; ++id)
    {
        REQUIRE(fixture.Join(id));
    }
    fixture.Tick(1980);
    for (std::uint32_t id = 0x101; id <= 0x103; ++id)
    {
        fixture.Assist(id);
    }
    // Four entrants scale the three targets to five, in waves of two, one, one and one.
    for (int wave = 0; wave < 3; ++wave)
    {
        fixture.DefeatWave();
        for (std::uint32_t id = 0x100; id <= 0x103; ++id)
        {
            static_cast<void>(fixture.app.Runtime().DrainPendingSessionSends(id));
        }
    }
    fixture.DefeatWave();
    for (std::uint32_t id = 0x100; id <= 0x103; ++id)
    {
        const auto frames = DirectorFrames(fixture.app.Runtime().DrainPendingSessionSends(id));
        INFO(id);
        ExpectClosure(frames);
    }
    REQUIRE(fixture.Visit(0x101).reward);

    // Later ticks, a departure and a Return leave the remaining participants untouched.
    const auto expectSilent = [&](std::string_view step)
    {
        INFO(step);
        for (const auto id : { 0x100U, 0x101U })
        {
            CHECK(DirectorFrames(fixture.app.Runtime().DrainPendingSessionSends(id)).empty());
        }
    };
    fixture.Tick(2000);
    expectSilent("tick");
    REQUIRE(fixture.Leave(0x102));
    expectSilent("departure");
    REQUIRE(fixture.app.Runtime().EndBehest(0x103, fixture.wardenId, fixture.Visit(0x103).cycle, fixture.now, 1, fixture.reward).rewarded);
    expectSilent("return");
    CHECK(fixture.Visit(0x101).participants == 2);
    CHECK(fixture.Claim(0x101));
}

TEST_CASE("Behest Lua definitions own the waves and the reward", "[map][behest][lua]")
{
    BehestHarness fixture;
    // Four targets over stage areas of two points and one point: the second area reuses its point.
    RunLua(fixture, R"(
        local site = bahamut.behests.sites[1500013]
        site.pools[1].objectives[1].min = 4
        site.pools[1].objectives[1].max = 4
        site.circles[2].points[2] = nil
        site.gil = 7
        bahamut.behests.rules.exp[5] = { 11, 11 }
    )");
    REQUIRE(fixture.Join());
    fixture.Tick(1980);
    REQUIRE(BehestArea(fixture, 0x100));
    CHECK(BehestArea(fixture, 0x100)->spawnedActorIds.size() == 2);
    fixture.DefeatWave();
    CHECK(BehestArea(fixture, 0x100)->spawnedActorIds.size() == 3);
    fixture.DefeatWave();
    CHECK(fixture.Visit().phase == BehestPhase::Battle);
    CHECK(BehestArea(fixture, 0x100)->spawnedActorIds.size() == 4);
    fixture.DefeatWave();
    REQUIRE(fixture.Visit().reward);
    const auto gil        = fixture.Gil();
    const auto experience = fixture.Experience();
    // The warden pays the site and tier amounts, of which a lone entrant keeps 72 percent.
    WardenCall(fixture.Talk(), "eventTalkRequestEnd");
    REQUIRE(fixture.Reply(2).succeeded);
    CHECK(fixture.Gil() == gil + 5);
    CHECK(fixture.Experience() == experience + 8);
}

TEST_CASE("Behest onDestroy fires once when the encounter closes", "[map][behest][lua]")
{
    BehestHarness fixture;
    RunLua(fixture, R"(
        local original = Behest.onDestroy
        bahamut.testDestroyCount = 0
        function Behest.onDestroy(self, player, area, director)
            bahamut.testDestroyCount = bahamut.testDestroyCount + 1
            bahamut.testDestroyRunId = area.runId
            return original(self, player, area, director)
        end
    )");
    const auto* host = bahamut::map::MapEngineTestAccess::LuaHost(fixture.app.EngineForTest());
    REQUIRE(fixture.Join());
    fixture.Tick(1980);
    REQUIRE(BehestArea(fixture, 0x100));
    const auto runId = BehestArea(fixture, 0x100)->runId;
    REQUIRE(runId != 0);
    CHECK(RunField(fixture, runId, "wave") == 1.0);
    CHECK(host->GetGlobalNumber("bahamut.testDestroyCount") == 0.0);

    fixture.DefeatWave();
    fixture.DefeatWave();
    REQUIRE(fixture.Visit().reward);
    CHECK(host->GetGlobalNumber("bahamut.testDestroyCount") == 0.0);
    // The last departure tears the encounter down; later ticks find nothing left to close.
    REQUIRE(fixture.Leave());
    CHECK(host->GetGlobalNumber("bahamut.testDestroyCount") == 1.0);
    CHECK(host->GetGlobalNumber("bahamut.testDestroyRunId") == static_cast<double>(runId));
    CHECK_FALSE(RunField(fixture, runId, "wave").has_value());
    fixture.Tick(3600);
    CHECK(host->GetGlobalNumber("bahamut.testDestroyCount") == 1.0);
}

TEST_CASE("Behest onDestroy fires once for a failed encounter", "[map][behest][lua]")
{
    BehestHarness fixture;
    RunLua(fixture, R"(
        local original = Behest.onDestroy
        bahamut.testDestroyCount = 0
        function Behest.onDestroy(self, player, area, director)
            bahamut.testDestroyCount = bahamut.testDestroyCount + 1
            return original(self, player, area, director)
        end
    )");
    const auto* host = bahamut::map::MapEngineTestAccess::LuaHost(fixture.app.EngineForTest());
    REQUIRE(fixture.Join());
    fixture.Tick(1980);
    REQUIRE(BehestArea(fixture, 0x100));
    const auto runId = BehestArea(fixture, 0x100)->runId;
    fixture.Depart(false);
    CHECK(fixture.Areas() == 0);
    CHECK(host->GetGlobalNumber("bahamut.testDestroyCount") == 1.0);
    CHECK_FALSE(RunField(fixture, runId, "wave").has_value());
    fixture.Tick(3600);
    CHECK(host->GetGlobalNumber("bahamut.testDestroyCount") == 1.0);
}

TEST_CASE("Behest run state survives a host transfer", "[map][behest][lua]")
{
    BehestHarness fixture;
    fixture.AddPlayer(0x101);
    REQUIRE(fixture.Join(0x100));
    REQUIRE(fixture.Join(0x101));
    fixture.Tick(1980);
    REQUIRE(BehestArea(fixture, 0x100));
    const auto runId = BehestArea(fixture, 0x100)->runId;
    REQUIRE(runId != 0);
    CHECK(RunField(fixture, runId, "wave") == 1.0);

    REQUIRE(fixture.Leave(0x100));
    const auto* moved = BehestArea(fixture, 0x101);
    REQUIRE(moved);
    CHECK(moved->runId == runId);
    CHECK(RunField(fixture, runId, "wave") == 1.0);

    // The next hook runs on the new host and finds the run the first host began.
    DefeatWaveOn(fixture, 0x101, 0x101);
    CHECK(fixture.Visit(0x101).phase == BehestPhase::Battle);
    CHECK(RunField(fixture, runId, "wave") == 2.0);
}

TEST_CASE("Behest start fails closed without its content script", "[map][behest][lua]")
{
    BehestHarness fixture;
    RunLua(fixture, "Content.declare('Behest', { script = 'behests/absent' })");
    REQUIRE(fixture.Join());
    fixture.Tick(1980);
    CHECK(fixture.Areas() == 0);
    CHECK(fixture.Visit().phase == BehestPhase::Closed);
    CHECK_FALSE(fixture.Visit().cooldown);
}

TEST_CASE("Behest start fails closed when its hook raises", "[map][behest][lua]")
{
    BehestHarness fixture;
    RunLua(fixture, "Behest.roll = function() error('test raise') end");
    REQUIRE(fixture.Join());
    fixture.Tick(1980);
    CHECK(fixture.Areas() == 0);
    CHECK(fixture.Visit().phase == BehestPhase::Closed);
    CHECK_FALSE(fixture.Visit().cooldown);
}

TEST_CASE("Behest hooks wait for the map tick when a warden handler advances the clock", "[map][behest][lua]")
{
    BehestHarness fixture;
    RunLua(fixture, R"(
        local original = Behest.onDestroy
        bahamut.testDestroyCount = 0
        function Behest.onDestroy(self, player, area, director)
            bahamut.testDestroyCount = bahamut.testDestroyCount + 1
            return original(self, player, area, director)
        end
    )");
    const auto* host = bahamut::map::MapEngineTestAccess::LuaHost(fixture.app.EngineForTest());
    REQUIRE(host != nullptr);
    fixture.AddPlayer(0x101);
    REQUIRE(fixture.Join(0x100));
    REQUIRE(fixture.Join(0x101));

    SECTION("the entry deadline passes inside a warden call")
    {
        // The warden call is the first thing to see the closed entry window.
        fixture.now = 1980;
        WardenCall(fixture.Talk(), "eventTalkRequestCancel");
        CHECK(fixture.Areas() == 0);
        CHECK(fixture.Targets().empty());
        fixture.Tick(1980);
        CHECK(fixture.Areas() == 1);
        CHECK_FALSE(fixture.Targets().empty());
        REQUIRE(fixture.Reply(0).succeeded);
    }
    SECTION("the owner leaves a battle through the warden")
    {
        fixture.Tick(1980);
        REQUIRE(BehestArea(fixture, 0x100));
        const auto runId = BehestArea(fixture, 0x100)->runId;
        WardenCall(fixture.Talk(), "eventTalkRequestGiveUp");
        WardenCall(fixture.Reply(1), "eventTalkCancel");
        REQUIRE(fixture.Reply(0).succeeded);
        // The leave removed the owner, but the transfer waits for the map tick.
        CHECK_FALSE(fixture.app.Runtime().Sessions().GetSession(0x100)->contentAreas.empty());
        CHECK(BehestArea(fixture, 0x101) == nullptr);
        CHECK(host->GetGlobalNumber("bahamut.testDestroyCount") == 0.0);
        fixture.Tick(fixture.now);
        const auto* moved = BehestArea(fixture, 0x101);
        REQUIRE(moved);
        CHECK(moved->runId == runId);
        CHECK(moved->ownerSessionId == 0x101);
        CHECK(BehestArea(fixture, 0x100) == nullptr);
        CHECK(host->GetGlobalNumber("bahamut.testDestroyCount") == 0.0);
        CHECK(fixture.Visit(0x101).phase == BehestPhase::Battle);
    }
}

TEST_CASE("Behest warden methods still need the event owner on a player path", "[map][behest][lua]")
{
    BehestHarness fixture;
    const auto    wardenId = std::to_string(fixture.wardenId);
    const auto    cycle    = std::to_string(fixture.Visit().cycle);
    const auto*   host     = bahamut::map::MapEngineTestAccess::LuaHost(fixture.app.EngineForTest());
    REQUIRE(host != nullptr);
    // A GM command holds a live player with no event owner, so the probe stands in for
    // the player path: it calls the warden methods from there in place of the level check.
    RunLua(fixture, "local warden, cycle = " + wardenId + ", " + cycle + R"(
        bahamut.gmCommands.requireGmLevel = function(player, command, verb, level)
            bahamut.testVisitIsNil = player:visitBehest(warden) == nil and 1 or 0
            bahamut.testJoinIsNil = player:joinBehest(warden, cycle) == nil and 1 or 0
            return false
        end
    )");
    const auto result = GmBehest(fixture, "status");
    REQUIRE(result.succeeded);
    CHECK(fixture.app.Runtime().Sessions().GetSession(0x100)->currentEventOwner == 0);
    CHECK(host->GetGlobalNumber("bahamut.testVisitIsNil") == 1.0);
    CHECK(host->GetGlobalNumber("bahamut.testJoinIsNil") == 1.0);
    const auto visit = fixture.Visit();
    CHECK(visit.participants == 0);
    CHECK_FALSE(visit.registered);
    CHECK(visit.eligible);
}

TEST_CASE("Behest gmBehest outside a GM command records no action", "[map][behest][lua]")
{
    BehestHarness                                 fixture;
    bahamut::tests::harness::ProcessTempDirectory scriptsDirectory("behest_tests", "GmBehestOutsideGmCommand");
    const auto&                                   scriptsRoot = scriptsDirectory.Path();
    std::filesystem::create_directories(scriptsRoot / "globals");
    {
        std::ofstream playerScript(scriptsRoot / "globals" / "player.lua");
        playerScript << "function onLogin(player, target)\n"
                        "    getWorldManager():gmBehest('reset')\n"
                        "end\n";
        REQUIRE(playerScript.good());
    }
    bahamut::lua::LuaHost           host(scriptsRoot);
    bahamut::map::LuaHostMapRuntime runtime(
        host,
        std::vector<bahamut::map::MapLuaStaticActorEntry>{},
        std::vector<bahamut::map::MapLuaStaticActorEntry>{});
    auto* session = fixture.app.Runtime().Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);

    const auto status = runtime.CallPlayerHook(bahamut::map::MapLuaHookKind::OnLogin, *session, 23001, "sea0Field01");
    REQUIRE(status.Succeeded());
    CHECK(status.runtimeActions.empty());
}

TEST_CASE("Behest GM signup and start run the normal Behest without an event owner", "[map][behest]")
{
    BehestHarness fixture;
    CHECK(HasText(GmBehest(fixture, "status"), "Phase Entry, cycle 1800, 180 s remaining, 0 of 32 registered. You are registered: no, cooldown: no, eligible: yes."));
    CHECK(fixture.Visit().participants == 0);
    CHECK(HasText(GmBehest(fixture, "start"), "Start refused: you must be registered while the entry window is open."));
    CHECK(fixture.Areas() == 0);

    CHECK(HasText(GmBehest(fixture, "signup"), "Registered at "));
    CHECK(fixture.app.Runtime().Sessions().GetSession(0x100)->currentEventOwner == 0);
    CHECK(fixture.Visit().registered);
    CHECK(HasText(GmBehest(fixture, "signup"), "Sign-up refused: you are already registered."));
    CHECK(HasText(GmBehest(fixture, "start"), "Started the Behest at "));
    CHECK(fixture.Visit().phase == BehestPhase::Battle);
    CHECK(fixture.Areas() == 1);

    // The normal cooldown runs from the sign-up.
    fixture.Tick(3299);
    CHECK(fixture.Visit().cooldown);
    fixture.Tick(3300);
    CHECK_FALSE(fixture.Visit().cooldown);
}

TEST_CASE("Behest GM verbs refuse away from a warden and outside the entry window", "[map][behest]")
{
    BehestHarness fixture;
    fixture.AddPlayer(0x101);
    SECTION("far from a warden")
    {
        fixture.app.Runtime().Sessions().GetSession(0x100)->character->position.x += 500;
        CHECK(HasText(GmBehest(fixture, "signup"), "No Behest warden within 50 yalms."));
    }
    SECTION("outside the entry window")
    {
        fixture.now = 1980;
        CHECK(HasText(GmBehest(fixture, "signup"), "Sign-up refused: it is outside the entry window."));
    }
    // Session 0x101 stands at the warden and sees the roster.
    CHECK(fixture.Visit(0x101).participants == 0);
}

TEST_CASE("Behest pays once and keeps the cooldown for a normal and a GM-started run", "[map][behest]")
{
    BehestHarness fixture;
    RunLua(fixture, "bahamut.behests.rules.exp[5] = { 100, 100 }");
    SECTION("normal sign-up")
    {
        REQUIRE(fixture.Join());
        fixture.Tick(1980);
    }
    SECTION("GM sign-up and start")
    {
        REQUIRE(HasText(GmBehest(fixture, "signup"), "Registered at "));
        REQUIRE(HasText(GmBehest(fixture, "start"), "Started the Behest at "));
    }
    REQUIRE(fixture.Visit().phase == BehestPhase::Battle);
    fixture.DefeatWave();
    fixture.DefeatWave();
    REQUIRE(fixture.Visit().reward);
    const auto gil        = fixture.Gil();
    const auto experience = fixture.Experience();
    // The warden pays from its own definition: 72 percent of the tiers for a lone entrant.
    WardenCall(fixture.Talk(), "eventTalkRequestEnd");
    REQUIRE(fixture.Reply(2).succeeded);
    CHECK(fixture.Gil() == gil + kWardenGil);
    CHECK(fixture.Experience() == experience + 72);
    CHECK_FALSE(fixture.Claim());
    CHECK(fixture.Gil() == gil + kWardenGil);
    REQUIRE(fixture.Leave());
    CHECK_FALSE(fixture.Join());

    // Both runs signed up at 1800, where the 25-minute timer starts.
    fixture.Tick(3299);
    CHECK(fixture.Visit().cooldown);
    fixture.Tick(3300);
    CHECK_FALSE(fixture.Visit().cooldown);
}

TEST_CASE("Behest GM reset tears down the encounter and keeps the cooldown and schedule", "[map][behest]")
{
    BehestHarness fixture;
    REQUIRE(HasText(GmBehest(fixture, "signup"), "Registered at "));
    REQUIRE(HasText(GmBehest(fixture, "start"), "Started the Behest at "));
    REQUIRE(BehestArea(fixture, 0x100));
    const auto targets = fixture.Targets();
    REQUIRE_FALSE(targets.empty());
    const auto gil        = fixture.Gil();
    const auto experience = fixture.Experience();

    const auto reset = GmBehest(fixture, "reset");
    CHECK(HasText(reset, "Closed the Behest at "));
    CHECK(HasText(reset, "Its next recruitment opens with the next cycle."));
    CHECK(fixture.Areas() == 0);
    CHECK(BehestDirectorCount(fixture, 0x100) == 0);
    CHECK(fixture.app.Runtime().Sessions().GetSession(0x100)->currentContentGroupId == 0);
    for (const auto target : targets)
    {
        CHECK(fixture.app.Runtime().Mobs().Get(target) == nullptr);
    }
    const auto visit = fixture.Visit();
    CHECK(visit.phase == BehestPhase::Closed);
    CHECK(visit.participants == 0);
    CHECK_FALSE(visit.registered);
    CHECK_FALSE(visit.reward);
    CHECK(visit.cooldown);
    CHECK(fixture.Gil() == gil);
    CHECK(fixture.Experience() == experience);

    // The window stays shut for the rest of the cycle and the schedule reopens it.
    CHECK(HasText(GmBehest(fixture, "signup"), "Sign-up refused: it is outside the entry window."));
    fixture.Tick(3600);
    CHECK(fixture.Visit().eligible);
}

TEST_CASE("Behest GM reset refuses while another player is registered", "[map][behest]")
{
    BehestHarness fixture;
    fixture.AddPlayer(0x101);
    REQUIRE(HasText(GmBehest(fixture, "signup"), "Registered at "));
    REQUIRE(fixture.Join(0x101));
    REQUIRE(HasText(GmBehest(fixture, "start"), "Started the Behest at "));
    REQUIRE(fixture.Areas() == 1);

    CHECK(HasText(GmBehest(fixture, "reset"), "Reset refused: 1 other player is registered."));
    CHECK(fixture.Areas() == 1);
    const auto visit = fixture.Visit();
    CHECK(visit.phase == BehestPhase::Battle);
    CHECK(visit.participants == 2);
    CHECK(visit.registered);
    CHECK(visit.cooldown);
    CHECK(fixture.Visit(0x101).cooldown);
}

TEST_CASE("Behest completion raises a guildleve warp point that pays and returns to the camp", "[map][behest]")
{
    BehestHarness fixture;
    Win(fixture);
    const auto warp = fixture.WarpPoint();
    REQUIRE(warp != 0);
    const auto* player = fixture.app.Runtime().Sessions().GetSession(0x100);
    const auto  gil    = fixture.Gil();
    SECTION("an unclaimed reward pays at the point")
    {
        const auto reward = WardenCall(fixture.TalkTo(warp), "eventGuildleveReward");
        REQUIRE(reward.size() == 12);
        // Bearded Rock shows its fixed plate leve and the warden's payout.
        CHECK(reward[0].numberValue == 10823);
        CHECK(reward[2].numberValue == kWardenGil);
        CHECK(fixture.Gil() == gil + kWardenGil);
        CHECK_FALSE(fixture.Visit().reward);
        const auto menu = WardenCall(fixture.Reply(0), "eventTalkGuildleveWarp");
        REQUIRE(menu.size() == 2);
        CHECK(menu[0].numberValue == 1280002);
        REQUIRE(fixture.Reply(3).succeeded);
        CHECK(player->character->position.x == 10);
        CHECK(fixture.Gil() == gil + kWardenGil);
    }
    SECTION("after the warden claim the point only returns")
    {
        REQUIRE(fixture.Claim());
        const auto claimed = fixture.Gil();
        const auto menu    = WardenCall(fixture.TalkTo(warp), "eventTalkGuildleveWarp");
        CHECK(menu[0].numberValue == 1280002);
        const auto left = fixture.Reply(3);
        REQUIRE(left.succeeded);
        CHECK_FALSE(bahamut::test::HasGameMessage(left.clientSends, 50028));
        CHECK(player->character->position.x == 10);
        CHECK(fixture.Gil() == claimed);
    }
    SECTION("staying keeps the place")
    {
        WardenCall(fixture.TalkTo(warp), "eventGuildleveReward");
        WardenCall(fixture.Reply(0), "eventTalkGuildleveWarp");
        const auto stayed = fixture.Reply(4);
        REQUIRE(stayed.succeeded);
        CHECK_FALSE(bahamut::test::HasGameMessage(stayed.clientSends, 50028));
        CHECK(player->character->position.x != 10);
        CHECK(fixture.Visit().registered);
    }
    // The point stands until the reward window closes.
    fixture.Tick(fixture.now + bahamut::map::kBehestRewardSeconds);
    CHECK(fixture.WarpPoint() == 0);
}

TEST_CASE("Behest warp point offers nothing to a player off the roster", "[map][behest]")
{
    BehestHarness fixture;
    fixture.AddPlayer(0x101);
    Win(fixture);
    const auto warp = fixture.WarpPoint();
    REQUIRE(warp != 0);
    bahamut::test::TestPlayer outsider(fixture.app, 0x101);
    const auto                talk = outsider.StartEvent(warp, "talkDefault", 1);
    REQUIRE(talk.succeeded);
    CHECK(std::none_of(talk.clientSends.begin(), talk.clientSends.end(), [](const auto& send)
                       {
                           return send.opcode == 0x130;
                       }));
}

TEST_CASE("Behest warp point gives its actor number back for the next clear", "[map][behest]")
{
    BehestHarness fixture;
    fixture.AddPlayer(0x101);
    Win(fixture);
    const auto first = fixture.WarpPoint();
    REQUIRE(first != 0);
    auto* gm = fixture.app.Runtime().Sessions().GetSession(0x101);
    // A GM spawn by the second player, who has no talk open. True when it took the point's number.
    const auto spawnTakes = [&]
    {
        gm->character->gmLevel = 4;
        const auto streamed    = gm->streamedActorIds.size();
        REQUIRE(bahamut::test::TestPlayer(fixture.app, 0x101).SendChat("!spawnactor 2290001").succeeded);
        REQUIRE(gm->streamedActorIds.size() == streamed + 1);
        return std::find(gm->streamedActorIds.begin(), gm->streamedActorIds.end(), first) != gm->streamedActorIds.end();
    };
    SECTION("the next clear")
    {
        fixture.Tick(fixture.now + bahamut::map::kBehestRewardSeconds);
        REQUIRE(fixture.WarpPoint() == 0);
        // Another player clears the next cycle. The cooldown keeps the first one out.
        fixture.Tick(3600);
        REQUIRE(fixture.Join(0x101));
        fixture.Tick(3780);
        DefeatWaveOn(fixture, 0x101, 0x101);
        DefeatWaveOn(fixture, 0x101, 0x101);
        REQUIRE(fixture.Visit(0x101).reward);
        CHECK(fixture.WarpPoint() == first);
    }
    SECTION("not in the tick that queued the removal")
    {
        fixture.Tick(fixture.now + bahamut::map::kBehestRewardSeconds);
        REQUIRE(fixture.WarpPoint() == 0);
        CHECK_FALSE(spawnTakes());
        fixture.Tick(fixture.now + 1);
        CHECK(spawnTakes());
    }
    SECTION("only after an open talk on the point ends")
    {
        WardenCall(fixture.TalkTo(first), "eventGuildleveReward");
        WardenCall(fixture.Reply(0), "eventTalkGuildleveWarp");
        fixture.Tick(fixture.now + bahamut::map::kBehestRewardSeconds);
        REQUIRE(fixture.WarpPoint() == 0);
        REQUIRE(fixture.app.Runtime().Sessions().GetSession(0x100)->currentEventOwner == first);
        fixture.Tick(fixture.now + 1);
        CHECK_FALSE(spawnTakes());
        REQUIRE(fixture.Reply(4).succeeded);
        REQUIRE(fixture.app.Runtime().Sessions().GetSession(0x100)->currentEventOwner == 0);
        fixture.Tick(fixture.now + 1);
        CHECK(spawnTakes());
    }
}

TEST_CASE("Behest warp point serves only its own cycle's roster", "[map][behest]")
{
    BehestHarness fixture;
    fixture.AddPlayer(0x101);
    REQUIRE(fixture.Join());
    fixture.Tick(1980);
    // Cleared late, so the reward window runs past the next cycle's start.
    fixture.Tick(3400);
    fixture.DefeatWave();
    fixture.DefeatWave();
    REQUIRE(fixture.Visit().reward);
    const auto warp = fixture.WarpPoint();
    REQUIRE(warp != 0);
    fixture.Tick(3600);
    REQUIRE(fixture.Join(0x101));
    REQUIRE(fixture.Visit(0x101).registered);
    bahamut::test::TestPlayer entrant(fixture.app, 0x101);
    const auto                talk = entrant.StartEvent(warp, "talkDefault", 1);
    REQUIRE(talk.succeeded);
    CHECK(std::none_of(talk.clientSends.begin(), talk.clientSends.end(), [](const auto& send)
                       {
                           return send.opcode == 0x130;
                       }));
    // The point's own roster still claims there.
    const auto reward = WardenCall(fixture.TalkTo(warp), "eventGuildleveReward");
    CHECK(reward.size() == 12);
}

TEST_CASE("Behest Return takes a knocked-out roster member to the camp aetheryte", "[map][behest]")
{
    BehestHarness fixture;
    auto*         session         = fixture.app.Runtime().Sessions().GetSession(0x100);
    session->character->homepoint = 0;
    SECTION("a roster member")
    {
        REQUIRE(fixture.Join());
        fixture.Tick(1980);
        fixture.KnockOut();
        const auto revived = fixture.app.Runtime().RevivePlayer(0x100);
        REQUIRE(revived.Succeeded());
        CHECK(revived.warpAetheryteId == 1280002);
        CHECK(revived.warpKind == bahamut::map::MapPlayerReviveWarpKind::SameZone);
        CHECK(session->character->position.x == 10);
    }
    SECTION("a player off the roster keeps the home point")
    {
        fixture.KnockOut();
        const auto revived = fixture.app.Runtime().RevivePlayer(0x100);
        REQUIRE(revived.Succeeded());
        CHECK(revived.warpAetheryteId == 0);
    }
    SECTION("a roster past its deadline before the tick drops it keeps the home point")
    {
        REQUIRE(fixture.Join());
        fixture.Tick(1980);
        fixture.KnockOut();
        fixture.now        = 1980 + bahamut::map::kBehestBattleSeconds;
        const auto revived = fixture.app.Runtime().RevivePlayer(0x100);
        REQUIRE(revived.Succeeded());
        CHECK(revived.warpAetheryteId == 0);
    }
    SECTION("a member now in other content keeps the home point")
    {
        REQUIRE(fixture.Join());
        fixture.Tick(1980);
        fixture.KnockOut();
        session->currentContentGroupId = std::numeric_limits<std::uint64_t>::max();
        const auto revived             = fixture.app.Runtime().RevivePlayer(0x100);
        REQUIRE(revived.Succeeded());
        CHECK(revived.warpAetheryteId == 0);
    }
}

TEST_CASE("Behest credits a DoT pulse to the status's applier", "[map][behest]")
{
    BehestHarness           fixture;
    constexpr std::uint32_t kOther = 0x101;
    fixture.AddPlayer(kOther);
    REQUIRE(fixture.Join());
    REQUIRE(fixture.Join(kOther));
    fixture.Tick(1980);
    const auto targets = fixture.Targets();
    REQUIRE_FALSE(targets.empty());
    const auto target = targets.front();
    // The host strikes last. The second entrant's Poison carries the pulse.
    fixture.app.DamageMob(target, 0x100, 1);
    auto&                      mob = fixture.app.Runtime().Mobs().GetOrCreate(target);
    bahamut::map::StatusEffect poison;
    poison.id            = bahamut::map::ToEffectId(23011U);
    poison.magnitude     = 40;
    poison.sourceActorId = fixture.app.Runtime().Sessions().GetSession(kOther)->ActorId();
    static_cast<void>(mob.statusEffects.Add(poison));
    mob.mobModifiers[128] = 40;
    mob.lastRegenerationMillis.reset();
    static_cast<void>(fixture.app.AdvanceMobTickAt(target, fixture.now * 1000));
    // Two entrants scale the three targets to four, in waves of two, one and one.
    // The host fells them.
    fixture.DefeatWave();
    fixture.DefeatWave();
    fixture.DefeatWave();
    REQUIRE(fixture.Visit().reward);
    // Forty pulse damage passes the five-percent share of 4 x 105 HP.
    CHECK(fixture.Visit(kOther).reward);
}

TEST_CASE("Behest splits a lethal DoT pulse among statuses without losing damage", "[map][behest]")
{
    BehestHarness           fixture;
    constexpr std::uint32_t kOther = 0x101;
    fixture.AddPlayer(kOther);
    REQUIRE(fixture.Join());
    REQUIRE(fixture.Join(kOther));
    fixture.Tick(1980);
    const auto targets = fixture.Targets();
    REQUIRE_FALSE(targets.empty());
    const auto target = targets.front();
    // The host strikes last and leaves 21 HP for the pulse.
    const auto* struck = fixture.app.Runtime().Mobs().Get(target);
    REQUIRE(struck);
    REQUIRE(struck->Hp() > 21);
    fixture.app.DamageMob(target, 0x100, struck->Hp() - 21);
    auto& mob = fixture.app.Runtime().Mobs().GetOrCreate(target);
    REQUIRE(mob.Hp() == 21);
    const auto source = fixture.app.Runtime().Sessions().GetSession(kOther)->ActorId();
    // Poison and Aero halve a 60-point pulse that only 21 HP remain to take.
    for (const auto statusId : { 23011U, 23235U })
    {
        bahamut::map::StatusEffect effect;
        effect.id            = bahamut::map::ToEffectId(statusId);
        effect.magnitude     = 30;
        effect.sourceActorId = source;
        static_cast<void>(mob.statusEffects.Add(effect));
    }
    mob.mobModifiers[128] = 60;
    mob.lastRegenerationMillis.reset();
    static_cast<void>(fixture.app.AdvanceMobTickAt(target, fixture.now * 1000));
    fixture.DefeatWave();
    fixture.DefeatWave();
    fixture.DefeatWave();
    REQUIRE(fixture.Visit().reward);
    // Halves of 10 each would miss the 21-point share of 4 x 105 HP. 10 and 11 meet it.
    CHECK(fixture.Visit(kOther).reward);
}

TEST_CASE("Behest completion credit retries a failed save and counts once", "[map][behest][database]")
{
    BehestHarness fixture;
    fixture.app.Runtime().EnableAchievementLookup();
    const auto progress = [](std::uint32_t achievementId)
    {
        const auto read = bahamut::map::GetAchievementProgress(0x100, achievementId);
        REQUIRE(read.Succeeded());
        return read.progress->progress;
    };
    REQUIRE(fixture.Join());
    fixture.Tick(1980);
    fixture.DefeatWave();
    // The last target falls with its kill credit saved. Only the completion's saves then fail.
    const auto* area = BehestArea(fixture, 0x100);
    REQUIRE(area);
    std::vector<std::uint32_t> last;
    for (const auto& actor : area->spawnedActors)
    {
        if (!actor.isDefeated)
        {
            last.push_back(actor.actorId);
        }
    }
    REQUIRE_FALSE(last.empty());
    for (const auto id : last)
    {
        fixture.app.DamageMob(id, 0x100, 100000);
    }
    {
        bahamut::test::PlayerSpec anchor;
        anchor.sessionId = 0x102;
        anchor.name      = "Behest Interface Anchor";
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(bahamut::test::MakeTestCharacter(anchor));
        dbInterface.db.onFailure("SELECT achievement_points FROM chara WHERE id = ?", 1);
        fixture.app.Runtime().TickBehests(fixture.now);
        REQUIRE(fixture.Visit().reward);
        CHECK(progress(1032) == 0);
        CHECK(progress(1066) == 0);
    }
    fixture.Tick(fixture.now);
    CHECK(progress(1032) == 1);
    CHECK(progress(1066) == 1);
    // One camp of twenty-one visited. None served ten times.
    CHECK(progress(1065) == 1);
    fixture.Tick(fixture.now);
    CHECK(progress(1032) == 1);
    CHECK(progress(1066) == 1);
}

TEST_CASE("Behest completion grants a region meta when its last camp lands", "[map][behest][database]")
{
    BehestHarness fixture;
    fixture.app.Runtime().EnableAchievementLookup();
    bahamut::test::UnlockAchievementCategories(0x100, { 1000 });
    // Every other La Noscea camp served ten times, and Bearded Rock nine.
    std::vector<bahamut::map::AchievementProgressChange> seeded;
    for (std::uint32_t campId = 1066; campId <= 1072; ++campId)
    {
        seeded.push_back({ campId, campId == 1066 ? 9U : 10U, 0, 10, false });
    }
    REQUIRE(bahamut::map::SaveCharacterAchievementProgress(0x100, seeded).save.Succeeded());
    Win(fixture);
    const auto read = [](std::uint32_t achievementId)
    {
        const auto loaded = bahamut::map::GetAchievementProgress(0x100, achievementId);
        REQUIRE(loaded.Succeeded());
        return loaded.progress->progress;
    };
    CHECK(read(1066) == 10);
    CHECK(read(1073) == 7);
    CHECK(read(1065) == 7);
    CHECK(read(1090) == 7);
    const auto summary = bahamut::map::GetAchievementSummary(0x100);
    REQUIRE(summary.Succeeded());
    const auto& latest = summary.summary->latestAchievementIds;
    CHECK(std::find(latest.begin(), latest.end(), 1073U) != latest.end());
    CHECK(std::find(latest.begin(), latest.end(), 1090U) == latest.end());
}

TEST_CASE("Behest region metas count a completed camp that keeps no progress", "[map][behest][database]")
{
    BehestHarness fixture;
    fixture.app.Runtime().EnableAchievementLookup();
    // Every other La Noscea camp is complete with its progress left at zero.
    // Bearded Rock has nine.
    for (std::uint32_t campId = 1067; campId <= 1072; ++campId)
    {
        REQUIRE(bahamut::db::PreparedStmt("INSERT INTO chara_achievements (character_id, achievement_id, progress, progress_flags, completed_at) "
                                          "VALUES (?, ?, 0, 0, UNIX_TIMESTAMP())",
                                          0x100U,
                                          campId) != nullptr);
    }
    const std::vector<bahamut::map::AchievementProgressChange> seeded{ { 1066, 9, 0, 10, false } };
    REQUIRE(bahamut::map::SaveCharacterAchievementProgress(0x100, seeded).save.Succeeded());
    Win(fixture);
    const auto read = [](std::uint32_t achievementId)
    {
        const auto loaded = bahamut::map::GetAchievementProgress(0x100, achievementId);
        REQUIRE(loaded.Succeeded());
        return loaded.progress->progress;
    };
    CHECK(read(1066) == 10);
    CHECK(read(1073) == 7);
    CHECK(read(1065) == 7);
    CHECK(read(1090) == 7);
}

TEST_CASE("Behest cooldown restores that fail to save stay pending until saved", "[map][behest][database]")
{
    BehestHarness             fixture;
    bahamut::test::PlayerSpec anchor;
    anchor.sessionId = 0x102;
    anchor.name      = "Behest Interface Anchor";
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(bahamut::test::MakeTestCharacter(anchor));
    const auto                                                saved = []
    {
        const auto loaded = bahamut::map::LoadCharacterCore(0x100);
        REQUIRE(loaded.Succeeded());
        return loaded.character->timers.GetValue(bahamut::map::CharacterTimerSlot::Behests);
    };
    SECTION("a cancelled sign-up")
    {
        REQUIRE(fixture.Join());
        const auto lockout = saved();
        REQUIRE(lockout != 0);
        dbInterface.db.onFailureOnce(std::string(bahamut::map::kSaveCharacterBehestTimerSql), 1);
        REQUIRE(fixture.Leave());
        CHECK(saved() == lockout);
        fixture.Tick(fixture.now);
        CHECK(saved() == 0);
        CHECK_FALSE(fixture.Visit().cooldown);
        CHECK(fixture.Join());
    }
    SECTION("an early sign-up dropped by a disconnect")
    {
        fixture.Tick(3300);
        REQUIRE(fixture.Join());
        const auto lockout = saved();
        REQUIRE(lockout != 0);
        dbInterface.db.onFailureOnce(std::string(bahamut::map::kSaveCharacterBehestTimerSql), 1);
        fixture.Depart(true);
        CHECK(saved() == lockout);
        fixture.Tick(fixture.now);
        CHECK(saved() == 0);
    }
    SECTION("a newer sign-up saved elsewhere outlasts the pending restore")
    {
        REQUIRE(fixture.Join());
        const auto lockout = saved();
        REQUIRE(lockout != 0);
        dbInterface.db.onFailureOnce(std::string(bahamut::map::kSaveCharacterBehestTimerSql), 1);
        REQUIRE(fixture.Leave());
        // Another map registers the player again before this map's retry runs.
        REQUIRE(bahamut::map::SaveCharacterBehestTimer(0x100, lockout + 60).Succeeded());
        fixture.Tick(fixture.now);
        CHECK(saved() == lockout + 60);
        fixture.Tick(fixture.now);
        CHECK(saved() == lockout + 60);
    }
}
