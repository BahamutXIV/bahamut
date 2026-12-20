#include <catch2/catch_test_macros.hpp>

#include "db/database.h"
#include "harness/test_application.h"
#include "harness/test_player.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

namespace
{

constexpr std::uint32_t kSessionId = 0x100U;
constexpr std::uint32_t kMobId     = 0x500U;
constexpr const char*   kProbe     = "NativeReuseProbe";

void CheckInitialState(bahamut::test::TestApplication& app)
{
    REQUIRE(app.Runtime().Sessions().GetSession(kSessionId) == nullptr);
    REQUIRE(app.Runtime().Mobs().Get(kMobId) == nullptr);
    REQUIRE(app.ActorSpawnCount() != 0U);
    bahamut::test::TestPlayer player(app, kSessionId);
    REQUIRE(player.Login().succeeded);
    REQUIRE(player.GetCharVar(kProbe) == 0);
    const auto* session = app.Runtime().Sessions().GetSession(kSessionId);
    REQUIRE(session != nullptr);
    CHECK_FALSE(session->localVars.contains(kProbe));
    CHECK(session->currentEventOwner == 0U);
    CHECK(session->currentEventName.empty());
    CHECK_FALSE(session->eventCoroutineWait.has_value());
}

void MutateState(bahamut::test::TestApplication& app)
{
    bahamut::test::TestPlayer player(app, kSessionId);
    player.SeedCharVar(kProbe, 7);
    player.SeedLocalVar(kProbe, 9U);
    player.SeedCurrentEvent(kMobId, "retainedEvent", 1U);
    bahamut::test::MobSpec mob;
    mob.actorId = kMobId;
    mob.hp      = 17U;
    mob.hpMax   = 23U;
    app.RegisterMob(mob);
    REQUIRE(player.GetCharVar(kProbe) == 7);
    REQUIRE(app.Runtime().Mobs().Get(kMobId) != nullptr);
    REQUIRE(app.Runtime().Sessions().GetSession(kSessionId)->currentEventOwner == kMobId);
}

void CheckCharacterRemoved()
{
    auto rows = bahamut::db::PreparedStmt("SELECT id FROM chara WHERE id = ?", kSessionId);
    REQUIRE(rows != nullptr);
    CHECK_FALSE(rows->Next());
}

class BrokenScriptsRoot
{
public:
    BrokenScriptsRoot()
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        root_            = std::filesystem::temp_directory_path() / ("bahamut-reuse-" + std::to_string(stamp));
        if (!std::filesystem::create_directory(root_))
        {
            throw std::runtime_error("could not create isolated script root");
        }
        std::filesystem::create_directory(root_ / "enum");
        std::ofstream output(root_ / "enum" / "broken.lua", std::ios::binary);
        output << ")))not valid lua(((\n";
        if (!output)
        {
            throw std::runtime_error("could not write broken startup script");
        }
    }

    ~BrokenScriptsRoot()
    {
        std::error_code error;
        std::filesystem::remove(root_ / "enum" / "broken.lua", error);
        std::filesystem::remove(root_ / "enum", error);
        std::filesystem::remove(root_, error);
    }

    std::string Path() const
    {
        return root_.string();
    }

private:
    std::filesystem::path root_;
};

void LoginGm(bahamut::test::TestApplication& app)
{
    bahamut::test::PlayerSpec spec;
    spec.gmLevel = 2U;
    app.RegisterPlayer(spec);
    bahamut::test::TestPlayer player(app, kSessionId);
    REQUIRE(player.Login().succeeded);
}

} // namespace

TEST_CASE("Test application native reuse keeps reset and later applications fresh", "[map][database][test_application][test-application-lifecycle]")
{
    const auto data = bahamut::test::ProductionMapStaticData();
    {
        bahamut::test::TestApplication first(data);
        CheckInitialState(first);
        MutateState(first);
        first.Reset();
        CheckInitialState(first);
        MutateState(first);
    }
    CheckCharacterRemoved();
    {
        bahamut::test::TestApplication second(data);
        CheckInitialState(second);
    }
    CheckCharacterRemoved();
}

TEST_CASE("Test application native reuse preserves script root changes and failure recovery", "[map][database][test_application][test-application-lifecycle]")
{
    const auto data = bahamut::test::ProductionMapStaticData();
    {
        bahamut::test::TestApplication app(data);
        app.UseScriptsRoot("src/test/tests/fixtures/lua/gm_dispatch");
        LoginGm(app);
        {
            bahamut::test::TestPlayer player(app, kSessionId);
            REQUIRE(player.SendChat("!good_cmd 7 target").succeeded);
        }
        REQUIRE(app.LuaGlobalNumber("gmDispatchArgc") == 7.0);
        REQUIRE(app.LuaGlobalString("gmDispatchSize") == "target");

        app.Reset();
        CHECK_FALSE(app.LuaGlobalNumber("gmDispatchArgc").has_value());
        LoginGm(app);
        {
            bahamut::test::TestPlayer player(app, kSessionId);
            REQUIRE(player.SendChat("!good_cmd 11 replacement").succeeded);
        }
        REQUIRE(app.LuaGlobalNumber("gmDispatchArgc") == 11.0);

        app.UseScriptsRoot("");
        CHECK_FALSE(app.LuaGlobalNumber("gmDispatchArgc").has_value());
        CHECK_FALSE(app.LuaGlobalString("gmDispatchSize").has_value());
        REQUIRE(app.ActorSpawnCount() != 0U);

        BrokenScriptsRoot broken;
        REQUIRE_THROWS_AS(app.UseScriptsRoot(broken.Path()), std::runtime_error);
        app.UseScriptsRoot("");
        CHECK_FALSE(app.LuaGlobalNumber("gmDispatchArgc").has_value());
        REQUIRE(app.ActorSpawnCount() != 0U);
        LoginGm(app);
    }
    CheckCharacterRemoved();
    bahamut::test::TestApplication subsequent(data);
    CheckInitialState(subsequent);
}
