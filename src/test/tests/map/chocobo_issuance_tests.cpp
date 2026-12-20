// Parse the wire enum before Windows headers can remap SendMessage.
#include "protocol/opcodes.h"

#include "harness/test_application.h"
#include "harness/test_player.h"
#include "map_lua_runtime_tests_common.h"
#include "map_runtime_tests_common.h"

#include "actor/script/script_actor_lookup.h"
#include "actor/script/script_actors.h"
#include "common/db/fake_database.h"
#include "inventory/item_operations.h"
#include "protocol/game/support/lua_params.h"

#include <array>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <mutex>

#ifdef SendMessage
#undef SendMessage
#endif

namespace
{

using namespace bahamut::map;
namespace fixtures = bahamut::test::map_lua_runtime;
using bahamut::protocol::MapServerOpcode;
using bahamut::test::EventCallResult;
using bahamut::test::TestApplication;
using bahamut::test::TestPlayer;

constexpr std::uint32_t kSessionId = 0x100;
constexpr std::uint32_t kLimsa     = 133U;
constexpr std::uint32_t kGridania  = 206U;
constexpr std::uint32_t kUldah     = 175U;

// bahamut.chocobo.LIMSA1, GRIDANIA1 and ULDAH1 in scripts/enum/chocobo.lua.
constexpr std::uint8_t kLimsaStart    = 0x01U;
constexpr std::uint8_t kGridaniaStart = 0x1FU;
constexpr std::uint8_t kUldahStart    = 0x3DU;

struct Lender
{
    std::uint32_t zoneId;
    const char*   name;
    std::uint32_t issuance;
    std::uint8_t  startAppearance;
};

constexpr Lender kIsleen   = { kLimsa, "Isleen", kStormChocoboIssuanceItemId, kLimsaStart };
constexpr Lender kFruhdhem = { kGridania, "Fruhdhem", kSerpentChocoboIssuanceItemId, kGridaniaStart };
constexpr Lender kRururaji = { kUldah, "Rururaji", kFlameChocoboIssuanceItemId, kUldahStart };

bahamut::map::ScriptActorSpawnDefinition PublicNpc(const Lender& lender)
{
    const auto actors = bahamut::test::ProductionActorSpawnDefinitions(lender.zoneId);
    const auto actor  = std::find_if(actors.begin(), actors.end(), [&lender](const auto& entry)
                                     {
                                        return entry.uniqueId == lender.name && entry.privateAreaName.empty();
                                     });
    REQUIRE(actor != actors.end());
    return *actor;
}

CharacterItemPackage& KeyItems(CharacterCore& core)
{
    auto* package = FindCharacterItemPackage(core, kCharacterItemPackageKeyItems);
    if (package == nullptr)
    {
        CharacterItemPackage created;
        created.packageId = kCharacterItemPackageKeyItems;
        core.itemPackages.push_back(std::move(created));
        package = FindCharacterItemPackage(core, kCharacterItemPackageKeyItems);
    }
    REQUIRE(package != nullptr);
    return *package;
}

struct Seed
{
    std::vector<std::uint32_t> keyItems;
    bool                       hasChocobo = false;
};

CharacterCore LenderCharacter(const Lender& lender, const Seed& seed)
{
    const auto actor = PublicNpc(lender);

    bahamut::test::PlayerSpec spec;
    spec.zoneId          = lender.zoneId;
    spec.position        = actor.position;
    spec.name            = "Chocobo Fixture";
    spec.mainSkillLevel  = 50U;
    spec.completedQuests = { 110005U };
    CharacterCore core   = bahamut::test::MakeTestCharacter(spec);
    core.playTime        = 3600U;
    for (const std::uint32_t itemId : seed.keyItems)
    {
        KeyItems(core).items.push_back(fixtures::MakeInventoryItem(0U, itemId, 1U));
    }
    if (seed.hasChocobo)
    {
        core.chocobo.hasChocobo        = true;
        core.chocobo.chocoboAppearance = 7;
        core.chocobo.chocoboName       = "Old";
    }
    return core;
}

MapSession& Session(TestApplication& app)
{
    auto* session = app.Runtime().Sessions().GetSession(kSessionId);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    return *session;
}

// The handler resolves the lender from the runtime's script actor lookup, so
// each test installs the production rows once and reuses them.
const ScriptActorLookup& ProductionLookup(TestApplication& app)
{
    static const ScriptActorLookup lookup = [&app]()
    {
        QueryScriptActors  query;
        ScriptActorsResult actors = query.GetScriptActors();
        REQUIRE(actors.Succeeded());
        ScriptActorLookupBuildResult built = BuildScriptActorLookup(actors.spawns, app.Runtime().Zones());
        REQUIRE(built.Succeeded());
        return std::move(built.lookup);
    }();
    return lookup;
}

void Login(TestApplication& app, CharacterCore character)
{
    app.Runtime().SetRetainerRuntime(ProductionLookup(app));
    app.RegisterCharacter(std::move(character));
    TestPlayer player(app, kSessionId);
    const auto login = player.Login();
    INFO(login.errorName);
    REQUIRE(login.succeeded);
    const auto packet = BuildZoneInCompletePacket(kSessionId, 0U, 0U);
    REQUIRE(packet.has_value());
    REQUIRE(fixtures::ProcessClientSubPacket(app.Runtime(), *packet).Succeeded());
    REQUIRE_FALSE(Session(app).eventCoroutineWait.has_value());
}

std::string FixedString(const std::vector<std::uint8_t>& payload, std::size_t offset)
{
    REQUIRE(payload.size() >= offset + 0x20U);
    const auto first = payload.begin() + static_cast<std::ptrdiff_t>(offset);
    const auto last  = std::find(first, first + 0x20U, std::uint8_t{ 0 });
    return std::string(first, last);
}

bool HasCall(const EventCallResult& result, std::string_view functionName)
{
    return std::any_of(result.clientSends.begin(), result.clientSends.end(), [functionName](const auto& packet)
                       {
                           return packet.opcode == static_cast<std::uint16_t>(MapServerOpcode::RunEventFunction) &&
                                  FixedString(packet.payload, 0x29U) == functionName;
                       });
}

std::vector<MapLuaRuntimeActionArgument> Call(const EventCallResult& result, std::string_view functionName)
{
    INFO(result.errorName);
    REQUIRE(result.succeeded);
    const auto packet = std::find_if(result.clientSends.begin(), result.clientSends.end(), [functionName](const auto& entry)
                                     {
                                         return entry.opcode == static_cast<std::uint16_t>(MapServerOpcode::RunEventFunction) &&
                                                FixedString(entry.payload, 0x29U) == functionName;
                                     });
    REQUIRE(packet != result.clientSends.end());
    const auto decoded = DecodeLuaParams(std::span<const std::uint8_t>(packet->payload).subspan(0x49U));
    REQUIRE(decoded.Succeeded());
    return decoded.arguments;
}

bool HasOpcode(const EventCallResult& result, MapServerOpcode opcode)
{
    return std::any_of(result.clientSends.begin(), result.clientSends.end(), [opcode](const auto& packet)
                       {
                           return packet.opcode == static_cast<std::uint16_t>(opcode);
                       });
}

bool HasOpcode(const std::vector<bahamut::protocol::SubPacket>& sends, MapServerOpcode opcode)
{
    return std::any_of(sends.begin(), sends.end(), [opcode](const bahamut::protocol::SubPacket& packet)
                       {
                           return packet.GameOpcode() == static_cast<std::uint16_t>(opcode);
                       });
}

EventCallResult StartTalk(TestPlayer& player, std::uint32_t actorId)
{
    return player.StartEvent(actorId, "talkDefault", 1U);
}

EventCallResult Reply(TestPlayer& player, std::initializer_list<std::int32_t> values = {})
{
    return player.UpdateEvent(0U, std::nullopt, fixtures::LuaNumberTail(values));
}

EventCallResult ReplyName(TestPlayer& player, std::string_view name)
{
    std::vector<std::uint8_t> bytes;
    bahamut::protocol::game::support::AppendLuaString(bytes, name);
    bahamut::protocol::game::support::AppendLuaEnd(bytes);
    return player.UpdateEvent(0U, std::nullopt, bytes);
}

EventCallResult ReplyNil(TestPlayer& player)
{
    std::vector<std::uint8_t> bytes;
    bahamut::protocol::game::support::AppendLuaNil(bytes);
    bahamut::protocol::game::support::AppendLuaEnd(bytes);
    return player.UpdateEvent(0U, std::nullopt, bytes);
}

std::uint32_t KeyItemCount(const CharacterCore& core, std::uint32_t itemId)
{
    const auto*   package = FindCharacterItemPackage(core, kCharacterItemPackageKeyItems);
    std::uint32_t count   = 0;
    if (package != nullptr)
    {
        for (const auto& item : package->items)
        {
            if (item.itemId == itemId)
            {
                count += item.quantity;
            }
        }
    }
    return count;
}

// Counts what the live session and the saved rows both say.
struct Observed
{
    std::uint32_t issuances[3] = { 0, 0, 0 };
    std::uint32_t whistles     = 0;
    bool          hasChocobo   = false;
    std::string   name;
    std::uint8_t  appearance = 0;
};

Observed Observe(const CharacterCore& core)
{
    Observed seen;
    seen.issuances[0] = KeyItemCount(core, kStormChocoboIssuanceItemId);
    seen.issuances[1] = KeyItemCount(core, kSerpentChocoboIssuanceItemId);
    seen.issuances[2] = KeyItemCount(core, kFlameChocoboIssuanceItemId);
    seen.whistles     = KeyItemCount(core, kChocoboWhistleItemId);
    seen.hasChocobo   = core.chocobo.hasChocobo;
    seen.name         = core.chocobo.chocoboName;
    seen.appearance   = core.chocobo.chocoboAppearance.value_or(0);
    return seen;
}

Observed Live(TestApplication& app)
{
    return Observe(*Session(app).character);
}

Observed Saved()
{
    const auto loaded = LoadCharacterCore(kSessionId);
    REQUIRE(loaded.Succeeded());
    return Observe(*loaded.character);
}

void CheckSame(const Observed& left, const Observed& right)
{
    for (int index = 0; index < 3; ++index)
    {
        CHECK(left.issuances[index] == right.issuances[index]);
    }
    CHECK(left.whistles == right.whistles);
    CHECK(left.hasChocobo == right.hasChocobo);
    CHECK(left.name == right.name);
    CHECK(left.appearance == right.appearance);
}

// Forwards every statement to the connector and records the write order.
// Faults are armed only after login so seeding stays normal.
class ChocoboDatabase final : public bahamut::db::Database
{
public:
    explicit ChocoboDatabase(bahamut::db::Database& production)
    : production_(production)
    {
    }

    std::atomic<bool>     lostAck{ false }, readUnavailable{ false };
    std::atomic<unsigned> writes{ 0 };
    std::string           failOnce;

    std::vector<std::string> Statements()
    {
        std::lock_guard lock(mutex_);
        return statements_;
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string&                          sql,
                                                    const std::vector<bahamut::db::BoundValue>& params) override
    {
        {
            std::lock_guard lock(mutex_);
            statements_.push_back(sql);
            if (!failOnce.empty() && sql == failOnce)
            {
                failOnce.clear();
                bahamut::db::detail::SetLastErrorNumber(1);
                return nullptr;
            }
        }
        if (sql == kLockCharacterRowSql && readUnavailable)
        {
            bahamut::db::detail::SetLastErrorNumber(2013);
            return nullptr;
        }
        if (sql.starts_with("UPDATE ") || sql.starts_with("DELETE ") || sql.starts_with("INSERT "))
        {
            ++writes;
        }
        auto actual = production_.Execute(sql, params);
        if (sql == "COMMIT" && actual && lostAck.exchange(false))
        {
            bahamut::db::detail::SetLastErrorNumber(2013);
            return nullptr;
        }
        return actual;
    }

    std::string GetVersion() override
    {
        return production_.GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return production_.GetDriverVersion();
    }

private:
    bahamut::db::Database&   production_;
    std::mutex               mutex_;
    std::vector<std::string> statements_;
};

// Walks the lender talk up to the name prompt.
void ReachNamePrompt(TestPlayer& player, std::uint32_t lenderActorId)
{
    REQUIRE(HasCall(StartTalk(player, lenderActorId), "eventTalkWelcome"));
    REQUIRE(HasCall(Reply(player), "eventAskMainMenu"));
    REQUIRE(HasCall(Reply(player, { 1 }), "eventTalkMyChocobo"));
    REQUIRE(HasCall(Reply(player), "eventSetChocoboName"));
}

// Every client call waits for its reply, so the talk ends only after the
// step-break call is acknowledged. Follows the replies until the event ends.
void CheckStepBreak(TestApplication& app, TestPlayer& player, EventCallResult result)
{
    INFO(result.errorName);
    REQUIRE(result.succeeded);
    EventCallResult whole = result;
    for (int step = 0; step < 4 && Session(app).currentEventOwner != 0U; ++step)
    {
        EventCallResult next = Reply(player);
        REQUIRE(next.succeeded);
        whole.clientSends.insert(whole.clientSends.end(), next.clientSends.begin(), next.clientSends.end());
    }
    CHECK(HasCall(whole, "eventTalkStepBreak"));
    CHECK_FALSE(HasCall(whole, "eventAfterChocoboName"));
    CHECK_FALSE(HasOpcode(whole, MapServerOpcode::SetHasChocobo));
    CHECK_FALSE(HasOpcode(whole, MapServerOpcode::SetChocoboName));
    CHECK(Session(app).currentEventOwner == 0U);
    CHECK(Session(app).character->chocobo.mountState == 0U);
}

constexpr std::uint32_t kRentalFee   = 800U;
constexpr std::uint32_t kStartingGil = 900U;

std::uint32_t GilCount(const CharacterCore& core)
{
    const auto*   package = FindCharacterItemPackage(core, kCharacterItemPackageCurrencyCrystals);
    std::uint32_t count   = 0;
    if (package != nullptr)
    {
        for (const auto& item : package->items)
        {
            if (item.itemId == kGilItemId)
            {
                count += item.quantity;
            }
        }
    }
    return count;
}

CharacterCore RentalCharacter(const Lender& lender)
{
    CharacterCore        core = LenderCharacter(lender, { {}, true });
    CharacterItemPackage currency;
    currency.packageId = kCharacterItemPackageCurrencyCrystals;
    currency.items.push_back(fixtures::MakeInventoryItem(0U, kGilItemId, kStartingGil));
    core.itemPackages.push_back(std::move(currency));
    return core;
}

std::uint32_t SavedRentalExpiry()
{
    const auto loaded = LoadCharacterCore(kSessionId);
    REQUIRE(loaded.Succeeded());
    return loaded.character->chocobo.rentalExpireTime;
}

} // namespace

TEST_CASE("each lender issues a personal chocobo as one saved outcome", "[map][lua][npc][chocobo][inventory][database][chocobo-issuance]")
{
    for (const Lender& lender : { kIsleen, kFruhdhem, kRururaji })
    {
        CAPTURE(lender.name);
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        const auto      actor = PublicNpc(lender);
        Login(app, LenderCharacter(lender, { { lender.issuance }, false }));
        TestPlayer player(app, kSessionId);

        REQUIRE(HasCall(StartTalk(player, actor.actorId), "eventTalkWelcome"));
        const auto menu = Reply(player);
        const auto args = Call(menu, "eventAskMainMenu");
        REQUIRE(args.size() == 7U);
        CHECK(args[3].type == MapLuaRuntimeActionArgumentType::Boolean);
        CHECK(args[3].boolValue);
        REQUIRE(HasCall(Reply(player, { 1 }), "eventTalkMyChocobo"));
        REQUIRE(HasCall(Reply(player), "eventSetChocoboName"));

        ChocoboDatabase backend(bahamut::db::GetDatabase());
        EventCallResult named;
        {
            bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
            named = ReplyName(player, "Boko");
        }
        INFO(named.errorName);
        REQUIRE(named.succeeded);
        CHECK(HasCall(named, "eventAfterChocoboName"));
        CHECK(HasOpcode(named, MapServerOpcode::SetChocoboName));
        CHECK(HasOpcode(named, MapServerOpcode::SetHasChocobo));
        CHECK(HasOpcode(named, MapServerOpcode::InventoryBeginChange));

        for (const Observed& seen : { Live(app), Saved() })
        {
            for (const std::uint32_t count : seen.issuances)
            {
                CHECK(count == 0U);
            }
            CHECK(seen.whistles == 1U);
            CHECK(seen.hasChocobo);
            CHECK(seen.name == "Boko");
            CHECK(seen.appearance == lender.startAppearance);
        }

        // One transaction: the issuance removal and the ownership row share a
        // single COMMIT.
        const auto statements = backend.Statements();
        const auto removal    = std::find_if(statements.begin(), statements.end(), [](const auto& sql)
                                             {
                                              return sql == kDeleteCharacterInventoryItemSql;
                                             });
        const auto grant      = std::find(statements.begin(), statements.end(), std::string(kGrantChocoboSql));
        const auto commit     = std::find(statements.begin(), statements.end(), std::string("COMMIT"));
        REQUIRE(removal != statements.end());
        REQUIRE(grant != statements.end());
        REQUIRE(commit != statements.end());
        CHECK(removal < grant);
        CHECK(grant < commit);
        CHECK(std::count(statements.begin(), statements.end(), std::string("COMMIT")) == 1);
    }
}

TEST_CASE("a held whistle is kept once when the chocobo is issued", "[map][chocobo][inventory][database][chocobo-issuance]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, LenderCharacter(kIsleen, { { kStormChocoboIssuanceItemId, kChocoboWhistleItemId }, false }));

    const auto issued = app.Runtime().IssueChocobo(kSessionId, kSessionId, kStormChocoboIssuanceItemId, kLimsaStart, "Boko");
    REQUIRE(issued.Succeeded());
    for (const Observed& seen : { Live(app), Saved() })
    {
        CHECK(seen.issuances[0] == 0U);
        CHECK(seen.whistles == 1U);
        CHECK(seen.hasChocobo);
    }
}

TEST_CASE("cancelling the chocobo name leaves the issuance and ownership untouched", "[map][lua][npc][chocobo][inventory][database][chocobo-issuance]")
{
    for (const bool useNil : { false, true })
    {
        CAPTURE(useNil);
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        const auto      actor = PublicNpc(kIsleen);
        Login(app, LenderCharacter(kIsleen, { { kStormChocoboIssuanceItemId }, false }));
        TestPlayer     player(app, kSessionId);
        const Observed before = Live(app);
        ReachNamePrompt(player, actor.actorId);

        ChocoboDatabase backend(bahamut::db::GetDatabase());
        EventCallResult cancelled;
        {
            bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
            cancelled = useNil ? ReplyNil(player) : ReplyName(player, "");
        }
        REQUIRE(cancelled.succeeded);
        CHECK(HasCall(cancelled, "eventCancelChocoboName"));
        CheckStepBreak(app, player, cancelled);
        CHECK(backend.writes.load() == 0U);
        CheckSame(Live(app), before);
        CheckSame(Saved(), before);
    }
}

TEST_CASE("the issuance entry needs the lender's own issuance and no chocobo", "[map][lua][npc][chocobo][inventory][database][chocobo-issuance]")
{
    struct Case
    {
        Lender                     lender;
        std::vector<std::uint32_t> held;
        bool                       hasChocobo;
        const char*                why;
    };

    const Case cases[] = {
        { kIsleen, {}, false, "no issuance" },
        { kIsleen, { kSerpentChocoboIssuanceItemId }, false, "another company's issuance at the Storm lender" },
        { kFruhdhem, { kFlameChocoboIssuanceItemId, kStormChocoboIssuanceItemId }, false, "other companies' issuances at the Serpent lender" },
        { kRururaji, { kSerpentChocoboIssuanceItemId }, false, "another company's issuance at the Flame lender" },
        { kIsleen, { kStormChocoboIssuanceItemId }, true, "a chocobo is already owned" },
    };
    for (const Case& scenario : cases)
    {
        CAPTURE(scenario.why);
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        const auto      actor = PublicNpc(scenario.lender);
        Login(app, LenderCharacter(scenario.lender, { scenario.held, scenario.hasChocobo }));
        TestPlayer     player(app, kSessionId);
        const Observed before = Live(app);

        REQUIRE(HasCall(StartTalk(player, actor.actorId), "eventTalkWelcome"));
        const auto args = Call(Reply(player), "eventAskMainMenu");
        REQUIRE(args.size() == 7U);
        CHECK(args[3].type == MapLuaRuntimeActionArgumentType::Boolean);
        CHECK_FALSE(args[3].boolValue);

        // A client that picks the entry anyway is refused before any prompt.
        ChocoboDatabase backend(bahamut::db::GetDatabase());
        EventCallResult refused;
        {
            bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
            refused = Reply(player, { 1 });
        }
        CHECK_FALSE(HasCall(refused, "eventTalkMyChocobo"));
        CHECK_FALSE(HasCall(refused, "eventSetChocoboName"));
        CheckStepBreak(app, player, refused);
        CHECK(backend.writes.load() == 0U);
        CheckSame(Live(app), before);
        CheckSame(Saved(), before);
    }
}

TEST_CASE("a name outside the server limits is refused without any change", "[map][lua][npc][chocobo][inventory][database][chocobo-issuance]")
{
    const std::string names[] = {
        "ABCDEFGHIJKLMNOP",
        std::string("Bo\nko"),
        std::string("Bo\x01ko"),
        std::string("\xC3\x28"),
    };
    for (const std::string& name : names)
    {
        CAPTURE(name.size());
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        const auto      actor = PublicNpc(kIsleen);
        Login(app, LenderCharacter(kIsleen, { { kStormChocoboIssuanceItemId }, false }));
        TestPlayer     player(app, kSessionId);
        const Observed before = Live(app);
        ReachNamePrompt(player, actor.actorId);

        ChocoboDatabase backend(bahamut::db::GetDatabase());
        EventCallResult refused;
        {
            bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
            refused = ReplyName(player, name);
        }
        CheckStepBreak(app, player, refused);
        CHECK(backend.writes.load() == 0U);
        CheckSame(Live(app), before);
        CheckSame(Saved(), before);
    }
}

TEST_CASE("a name that is not a string is refused without any change", "[map][lua][npc][chocobo][inventory][database][chocobo-issuance]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    const auto      actor = PublicNpc(kIsleen);
    Login(app, LenderCharacter(kIsleen, { { kStormChocoboIssuanceItemId }, false }));
    TestPlayer     player(app, kSessionId);
    const Observed before = Live(app);
    ReachNamePrompt(player, actor.actorId);

    ChocoboDatabase backend(bahamut::db::GetDatabase());
    EventCallResult refused;
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        refused = Reply(player, { 7 });
    }
    CheckStepBreak(app, player, refused);
    CHECK(backend.writes.load() == 0U);
    CheckSame(Live(app), before);
    CheckSame(Saved(), before);
}

TEST_CASE("a name at the longest storable length is issued", "[map][chocobo][inventory][database][chocobo-issuance]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, LenderCharacter(kIsleen, { { kStormChocoboIssuanceItemId }, false }));

    const auto issued =
        app.Runtime().IssueChocobo(kSessionId, kSessionId, kStormChocoboIssuanceItemId, kLimsaStart, "ABCDEFGHIJKLMNO");
    REQUIRE(issued.Succeeded());
    CHECK(Live(app).name == "ABCDEFGHIJKLMNO");
    CHECK(Saved().name == "ABCDEFGHIJKLMNO");
}

TEST_CASE("the native issue refuses what the lender must not consume", "[map][chocobo][inventory][database][chocobo-issuance]")
{
    using bahamut::map::ChocoboIssuanceError;
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, LenderCharacter(kIsleen, { { kSerpentChocoboIssuanceItemId } }));
    const Observed before = Live(app);

    ChocoboDatabase                             backend(bahamut::db::GetDatabase());
    bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
    // The lender's own company issuance is not held; another company's is.
    CHECK(app.Runtime().IssueChocobo(kSessionId, kSessionId, kStormChocoboIssuanceItemId, kLimsaStart, "Boko").error ==
          ChocoboIssuanceError::MissingIssuance);
    // Only the three issuances can be consumed.
    CHECK(app.Runtime().IssueChocobo(kSessionId, kSessionId, kChocoboWhistleItemId, kLimsaStart, "Boko").error ==
          ChocoboIssuanceError::InvalidIssuance);
    CHECK(app.Runtime().IssueChocobo(kSessionId, kSessionId, 1000001U, kLimsaStart, "Boko").error ==
          ChocoboIssuanceError::InvalidIssuance);
    // Another actor's session cannot be settled through this one.
    CHECK(app.Runtime().IssueChocobo(kSessionId, kSessionId + 1U, kSerpentChocoboIssuanceItemId, kLimsaStart, "Boko").error ==
          ChocoboIssuanceError::Unavailable);
    CHECK(backend.writes.load() == 0U);
    CheckSame(Live(app), before);
    CheckSame(Saved(), before);
}

TEST_CASE("a second confirmation in one dispatch grants nothing more", "[map][chocobo][inventory][database][chocobo-issuance]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    const auto      actor = PublicNpc(kIsleen);
    Login(app, LenderCharacter(kIsleen, { { kStormChocoboIssuanceItemId } }));
    TestPlayer player(app, kSessionId);
    player.SeedCurrentEvent(actor.actorId, "talkDefault", 1U);

    MapRuntimeResult result;
    const auto       handler =
        app.Runtime().MakeChocoboIssuanceHandlerForSession(result, Session(app), actor.actorId);
    const MapLuaChocoboIssuanceRequest request{ kSessionId, kStormChocoboIssuanceItemId, kLimsaStart, "Boko" };

    ChocoboDatabase                             backend(bahamut::db::GetDatabase());
    bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
    const auto                                  first = handler(request);
    REQUIRE(first.applied);
    CHECK(first.error.empty());
    const auto writes = backend.writes.load();
    const auto sends  = result.clientSends.size();
    CHECK(HasOpcode(result.clientSends, MapServerOpcode::SetHasChocobo));

    const auto second = handler(request);
    CHECK_FALSE(second.applied);
    CHECK(second.error == "already_owned");
    CHECK(backend.writes.load() == writes);
    CHECK(result.clientSends.size() == sends);
    for (const Observed& seen : { Live(app), Saved() })
    {
        CHECK(seen.issuances[0] == 0U);
        CHECK(seen.whistles == 1U);
        CHECK(seen.name == "Boko");
    }
}

TEST_CASE("the issue handler refuses a different event owner or a replaced session", "[map][chocobo][inventory][database][chocobo-issuance]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    const auto      actor = PublicNpc(kIsleen);
    Login(app, LenderCharacter(kIsleen, { { kStormChocoboIssuanceItemId } }));
    TestPlayer player(app, kSessionId);
    player.SeedCurrentEvent(actor.actorId, "talkDefault", 1U);
    const Observed before = Live(app);

    MapRuntimeResult                   result;
    const MapLuaChocoboIssuanceRequest request{ kSessionId, kStormChocoboIssuanceItemId, kLimsaStart, "Boko" };
    const auto                         wrongOwner =
        app.Runtime().MakeChocoboIssuanceHandlerForSession(result, Session(app), actor.actorId + 1U);
    const auto matching =
        app.Runtime().MakeChocoboIssuanceHandlerForSession(result, Session(app), actor.actorId);
    player.SeedCurrentEvent(actor.actorId, "otherEvent", 1U);

    ChocoboDatabase                             backend(bahamut::db::GetDatabase());
    bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
    CHECK(wrongOwner(request).error == "unavailable");
    // The event changed after the handler was built.
    CHECK(matching(request).error == "unavailable");
    CHECK(backend.writes.load() == 0U);
    CHECK(result.clientSends.empty());
    CheckSame(Live(app), before);
    CheckSame(Saved(), before);
}

TEST_CASE("a failed chocobo write rolls back the issuance with it", "[map][lua][npc][chocobo][inventory][database][chocobo-issuance]")
{
    const std::string failures[] = {
        std::string(kGrantChocoboSql),
        std::string(kDeleteCharacterInventoryItemSql),
    };
    for (const std::string& failure : failures)
    {
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        const auto      actor = PublicNpc(kIsleen);
        Login(app, LenderCharacter(kIsleen, { { kStormChocoboIssuanceItemId }, false }));
        TestPlayer     player(app, kSessionId);
        const Observed before = Live(app);
        ReachNamePrompt(player, actor.actorId);

        ChocoboDatabase backend(bahamut::db::GetDatabase());
        backend.failOnce = failure;
        EventCallResult failed;
        {
            bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
            failed = ReplyName(player, "Boko");
        }
        CHECK(backend.failOnce.empty());
        CheckStepBreak(app, player, failed);
        CHECK_FALSE(HasOpcode(failed, MapServerOpcode::InventoryBeginChange));
        CheckSame(Live(app), before);
        CheckSame(Saved(), before);
        CHECK(Session(app).airshipInventoryStatus == AirshipInventoryStatus::Current);
        const auto statements = backend.Statements();
        CHECK(std::count(statements.begin(), statements.end(), std::string("COMMIT")) == 0);
    }
}

TEST_CASE("a lost save reply holds the session until the saved issuance is applied", "[map][chocobo][inventory][database][chocobo-issuance]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    Login(app, LenderCharacter(kIsleen, { { kStormChocoboIssuanceItemId } }));
    TestPlayer     player(app, kSessionId);
    const Observed before = Live(app);
    const auto     floor  = Session(app).character->nextGeneratedServerItemIdFloor;

    ChocoboDatabase backend(bahamut::db::GetDatabase());
    backend.lostAck = true;
    bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
    const auto                                  uncertain =
        app.Runtime().IssueChocobo(kSessionId, kSessionId, kStormChocoboIssuanceItemId, kLimsaStart, "Boko");
    CHECK(uncertain.error == ChocoboIssuanceError::Unknown);
    CHECK(uncertain.clientSends.empty());
    CHECK_FALSE(backend.lostAck);
    // Live state keeps the old rows while the saved rows hold the save.
    CheckSame(Live(app), before);
    const Observed saved = Saved();
    CHECK(saved.hasChocobo);
    CHECK(saved.whistles == 1U);
    CHECK(saved.issuances[0] == 0U);
    CHECK(Session(app).airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired);
    // The held session reserves the whistle's generated id.
    CHECK(Session(app).character->nextGeneratedServerItemIdFloor > floor);

    // A held session cannot issue again.
    const auto writes = backend.writes.load();
    CHECK(app.Runtime().IssueChocobo(kSessionId, kSessionId, kStormChocoboIssuanceItemId, kLimsaStart, "Boko").error ==
          ChocoboIssuanceError::Unavailable);
    CHECK(backend.writes.load() == writes);

    // The retry keeps the hold while the database is unreachable and applies
    // the saved rows on the first update after it returns.
    backend.readUnavailable = true;
    app.Runtime().TickInventoryReload();
    CHECK(Session(app).airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired);
    CHECK_FALSE(Session(app).character->chocobo.hasChocobo);
    backend.readUnavailable = false;
    app.Runtime().TickInventoryReload();
    REQUIRE(Session(app).airshipInventoryStatus == AirshipInventoryStatus::Current);
    CheckSame(Live(app), saved);
    const auto published = player.DrainPendingSessionSends();
    CHECK(HasOpcode(published, MapServerOpcode::SetHasChocobo));
    CHECK(HasOpcode(published, MapServerOpcode::SetChocoboName));
    CHECK(app.Runtime().IssueChocobo(kSessionId, kSessionId, kStormChocoboIssuanceItemId, kLimsaStart, "Boko").error ==
          ChocoboIssuanceError::AlreadyOwned);
}

TEST_CASE("the issue handler accepts only the issuance of the lender that owns the event", "[map][chocobo][inventory][database][chocobo-issuance]")
{
    struct Case
    {
        const Lender* owner;
        std::uint32_t issuance;
        const char*   description;
    };

    const Case cases[] = {
        { &kIsleen, kSerpentChocoboIssuanceItemId, "another company's issuance" },
        { &kFruhdhem, kFlameChocoboIssuanceItemId, "another company's issuance" },
        { &kRururaji, kStormChocoboIssuanceItemId, "another company's issuance" },
    };
    for (const Case& entry : cases)
    {
        CAPTURE(entry.owner->name, entry.description);
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        const auto      actor = PublicNpc(*entry.owner);
        Login(app, LenderCharacter(*entry.owner, { { kStormChocoboIssuanceItemId, kSerpentChocoboIssuanceItemId, kFlameChocoboIssuanceItemId } }));
        TestPlayer player(app, kSessionId);
        player.SeedCurrentEvent(actor.actorId, "talkDefault", 1U);
        const Observed before = Live(app);

        MapRuntimeResult                   result;
        const MapLuaChocoboIssuanceRequest request{ kSessionId, entry.issuance, entry.owner->startAppearance, "Boko" };
        const auto                         handler =
            app.Runtime().MakeChocoboIssuanceHandlerForSession(result, Session(app), actor.actorId);

        ChocoboDatabase                             backend(bahamut::db::GetDatabase());
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        const MapLuaChocoboIssuanceResult           refused = handler(request);
        CHECK_FALSE(refused.applied);
        CHECK(refused.error == "wrong_lender");
        CHECK(backend.writes.load() == 0U);
        CHECK(result.clientSends.empty());
        CheckSame(Live(app), before);
        CheckSame(Saved(), before);
    }
}

TEST_CASE("the issue handler refuses an event owner that is not a lender", "[map][chocobo][inventory][database][chocobo-issuance]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    const auto      lenderActor = PublicNpc(kIsleen);
    const auto      actors      = bahamut::test::ProductionActorSpawnDefinitions(kLimsa);
    const auto      other       = std::find_if(actors.begin(), actors.end(), [&lenderActor](const auto& entry)
                                               {
                                        return entry.privateAreaName.empty() && entry.actorId != lenderActor.actorId &&
                                               entry.actorClassId != lenderActor.actorClassId;
                                               });
    REQUIRE(other != actors.end());
    Login(app, LenderCharacter(kIsleen, { { kStormChocoboIssuanceItemId } }));
    TestPlayer player(app, kSessionId);
    player.SeedCurrentEvent(other->actorId, "talkDefault", 1U);
    const Observed before = Live(app);

    MapRuntimeResult                   result;
    const MapLuaChocoboIssuanceRequest request{ kSessionId, kStormChocoboIssuanceItemId, kLimsaStart, "Boko" };
    const auto                         handler =
        app.Runtime().MakeChocoboIssuanceHandlerForSession(result, Session(app), other->actorId);

    ChocoboDatabase                             backend(bahamut::db::GetDatabase());
    bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
    const MapLuaChocoboIssuanceResult           refused = handler(request);
    CHECK_FALSE(refused.applied);
    CHECK(refused.error == "wrong_lender");
    CHECK(backend.writes.load() == 0U);
    CheckSame(Live(app), before);
    CheckSame(Saved(), before);
}

TEST_CASE("a failed rental save leaves the 800 gil fee uncharged and retry charges once", "[map][lua][npc][chocobo][inventory][database][chocobo-issuance]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    const auto      actor = PublicNpc(kIsleen);
    Login(app, RentalCharacter(kIsleen));
    TestPlayer player(app, kSessionId);
    REQUIRE(GilCount(*Session(app).character) == kStartingGil);
    REQUIRE(Session(app).character->chocobo.rentalExpireTime == 0U);

    REQUIRE(HasCall(StartTalk(player, actor.actorId), "eventTalkWelcome"));
    REQUIRE(HasCall(Reply(player), "eventAskMainMenu"));

    ChocoboDatabase backend(bahamut::db::GetDatabase());
    backend.failOnce = std::string(kSaveChocoboRentalSql);
    EventCallResult failed;
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        failed = Reply(player, { 5 });
    }
    CHECK(backend.failOnce.empty());
    CHECK_FALSE(HasOpcode(failed, MapServerOpcode::ChocoboGrade));
    CHECK(GilCount(*Session(app).character) == kStartingGil);
    CHECK(GilCount(*LoadCharacterCore(kSessionId).character) == kStartingGil);
    CHECK(Session(app).character->chocobo.rentalExpireTime == 0U);
    CHECK(SavedRentalExpiry() == 0U);
    CHECK(Session(app).character->chocobo.mountState == 0U);

    // Retry after the fault clears: one 800 gil charge and one saved rental.
    for (int step = 0; step < 4 && Session(app).currentEventOwner != 0U; ++step)
    {
        REQUIRE(Reply(player).succeeded);
    }
    REQUIRE(HasCall(StartTalk(player, actor.actorId), "eventTalkWelcome"));
    REQUIRE(HasCall(Reply(player), "eventAskMainMenu"));
    static_cast<void>(Reply(player, { 5 }));
    CHECK(GilCount(*Session(app).character) == kStartingGil - kRentalFee);
    CHECK(GilCount(*LoadCharacterCore(kSessionId).character) == kStartingGil - kRentalFee);
    CHECK(Session(app).character->chocobo.rentalExpireTime != 0U);
    CHECK(SavedRentalExpiry() == Session(app).character->chocobo.rentalExpireTime);
}

TEST_CASE("the lender sends only an appearance in the company barding set", "[map][lua][npc][chocobo][database][chocobo-barding]")
{
    // Stored code, company and the code the menu may carry.
    constexpr std::array<std::array<std::uint8_t, 3>, 6> cases{ {
        { 1U, 2U, 31U },
        { 31U, 0U, 1U },
        { 31U, 3U, 61U },
        { 33U, 2U, 33U },
        { 35U, 2U, 31U },
        { 2U, 1U, 2U },
    } };
    for (const auto& [stored, company, sent] : cases)
    {
        CAPTURE(stored, company);
        TestApplication app{ bahamut::test::ProductionMapStaticData() };
        const auto      actor          = PublicNpc(kFruhdhem);
        CharacterCore   core           = LenderCharacter(kFruhdhem, { {}, true });
        core.gcCurrent                 = company;
        core.chocobo.chocoboAppearance = stored;
        Login(app, std::move(core));
        TestPlayer player(app, kSessionId);

        REQUIRE(HasCall(StartTalk(player, actor.actorId), "eventTalkWelcome"));
        const auto args = Call(Reply(player), "eventAskMainMenu");
        REQUIRE(args.size() == 7U);
        CHECK(args[6].numberValue == static_cast<double>(sent));
        CHECK(Session(app).character->chocobo.chocoboAppearance == stored);
    }
}

TEST_CASE("a barding change on a mounted chocobo mounts the client again", "[map][lua][npc][chocobo][database][chocobo-barding]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    const auto      actor          = PublicNpc(kFruhdhem);
    CharacterCore   core           = LenderCharacter(kFruhdhem, { { 2001020U }, true });
    core.gcCurrent                 = 2U;
    core.chocobo.chocoboAppearance = kGridaniaStart;
    Login(app, std::move(core));
    REQUIRE(app.Runtime().SetPlayerMountState(kSessionId, kCharacterMountStateChocobo).Succeeded());
    REQUIRE(app.Runtime().ChangePlayerState(kSessionId, bahamut::protocol::map::kSetActorStateMounted).Succeeded());
    TestPlayer player(app, kSessionId);

    REQUIRE(HasCall(StartTalk(player, actor.actorId), "eventTalkWelcome"));
    REQUIRE(HasCall(Reply(player), "eventAskMainMenu"));
    const std::uint8_t halfBarding = kGridaniaStart + 1U;
    const auto         changed     = Reply(player, { 3, halfBarding });
    INFO(changed.errorName);
    REQUIRE(changed.succeeded);

    // The mount packets in wire order: each state byte, and the grade's appearance.
    std::vector<std::pair<MapServerOpcode, std::uint8_t>> sent;
    for (const auto& packet : changed.clientSends)
    {
        if (packet.opcode == static_cast<std::uint16_t>(MapServerOpcode::SetActorState))
        {
            sent.emplace_back(MapServerOpcode::SetActorState, packet.payload.at(0));
        }
        else if (packet.opcode == static_cast<std::uint16_t>(MapServerOpcode::ChocoboGrade))
        {
            sent.emplace_back(MapServerOpcode::ChocoboGrade, packet.payload.at(5));
        }
    }
    const std::vector<std::pair<MapServerOpcode, std::uint8_t>> expected{
        { MapServerOpcode::SetActorState, static_cast<std::uint8_t>(bahamut::protocol::map::kSetActorStatePassive) },
        { MapServerOpcode::ChocoboGrade, halfBarding },
        { MapServerOpcode::SetActorState, static_cast<std::uint8_t>(bahamut::protocol::map::kSetActorStateMounted) },
    };
    CHECK(sent == expected);
    CHECK(Session(app).character->chocobo.chocoboAppearance == halfBarding);
    CHECK(Session(app).character->chocobo.mountState == kCharacterMountStateChocobo);
    CHECK(Session(app).character->actorState == bahamut::protocol::map::kSetActorStateMounted);
}
