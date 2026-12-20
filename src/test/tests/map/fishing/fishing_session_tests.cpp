#include <catch2/catch_test_macros.hpp>

#include "map/actor/static_actors.h"
#include "map/fishing/fishing_session.h"
#include "map/gathering/gathering_point.h"
#include "map/lua/fishing_catalog.h"
#include "map/lua/gathering_catalog.h"
#include "map/map_runtime_internal.h"

namespace
{

bahamut::map::fishing::FishingSessionStart RodStart()
{
    using namespace bahamut::map;
    fishing::FishingSessionStart start;
    start.sessionId               = 101;
    start.characterId             = 12;
    start.mode                    = fishing::FishingMode::Rod;
    start.area.id                 = 1;
    start.area.zoneId             = 100;
    start.area.placeId            = 200;
    start.area.fishingPoolId      = 9001;
    start.area.spearfishingPoolId = 9002;
    start.pool.id                 = 9001;
    start.pool.placeId            = 200;
    start.pool.gatheringType      = "fishing";
    start.pool.grade              = 1;
    start.sourceActorId           = 501;
    start.sourceCommandId         = gathering::kCommandFish;
    start.stats.rank              = 30;
    start.stats.gathering         = 100;
    return start;
}

bahamut::map::fishing::FishingPoolEntry RodFish()
{
    bahamut::map::fishing::FishingPoolEntry entry;
    entry.poolId     = 9001;
    entry.itemId     = 2001;
    entry.weight     = 1;
    entry.minDepth   = 0;
    entry.maxDepth   = 10;
    entry.difficulty = 1;
    entry.minRank    = 1;
    return entry;
}

constexpr std::uint32_t kSpearOffhandItemId = 7030600;

struct FishingBeginRuntime final : bahamut::map::IMapLuaRuntime
{
    std::shared_ptr<const bahamut::map::FishingCatalog>         catalog;
    std::shared_ptr<const bahamut::map::GatheringCatalog>       gatheringCatalog;
    std::vector<bahamut::map::MapLuaGatheringPointActorBinding> bindings;

    bahamut::map::MapLuaRuntimeStatus CallPlayerHook(
        bahamut::map::MapLuaHookKind, bahamut::map::MapSession&, std::uint32_t, std::string_view) override
    {
        return {};
    }

    std::shared_ptr<const bahamut::map::FishingCatalog> GetFishingCatalog() const override
    {
        return catalog;
    }

    std::shared_ptr<const bahamut::map::GatheringCatalog> GetGatheringCatalog() const override
    {
        return gatheringCatalog;
    }

    std::span<const bahamut::map::MapLuaGatheringPointActorBinding> GatheringPointActorBindings() const override
    {
        return bindings;
    }

    std::optional<bahamut::map::MapLuaItemEntry> FindItemData(std::uint32_t itemId) const override
    {
        bahamut::map::MapLuaItemEntry item;
        item.itemId   = itemId;
        item.maxStack = 99;
        if (itemId == kSpearOffhandItemId)
        {
            item.category  = "Normal/ToolItem";
            item.mainSkill = static_cast<std::int32_t>(bahamut::ClassIdValue(bahamut::ClassId::Fsh));
            item.kind      = 6108;
        }
        return item;
    }
};

struct FishingBeginFixture
{
    FishingBeginRuntime      runtime;
    bahamut::map::MapSession session;

    FishingBeginFixture()
    {
        using namespace bahamut::map;
        const auto start = RodStart();
        runtime.catalog  = std::make_shared<const FishingCatalog>(
            std::vector{ start.pool }, std::vector{ RodFish() }, std::vector{ start.area }, std::vector<fishing::FishingBaitRule>{});
        session.sessionId = 12;
        session.zoneId    = 100;
        session.character.emplace();
        auto& character                = *session.character;
        character.id                   = 12;
        character.currentZoneId        = 100;
        character.parameters.mainSkill = bahamut::ClassId::Fsh;
        character.parameters.hp        = 100;
        character.parameters.hpMax     = 100;
        REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassId::Fsh, 30));
        character.activeEquipment.entries = { { 0, 77, 7030500, 0 }, { 5, 78, 3940001, 1 } };
        CharacterInventoryItem rod;
        rod.itemId       = 7030500;
        rod.serverItemId = 77;
        rod.quantity     = 1;
        CharacterInventoryItem bait;
        bait.itemId       = 3940001;
        bait.serverItemId = 78;
        bait.quantity     = 1;
        character.itemPackages.push_back({ kCharacterItemPackageNormal, { rod, bait } });
        session.pendingFishingSource = MapSession::PendingGatheringSource{ 12, gathering::kCommandFish };
    }

    bahamut::lua::LuaHandleValue Call(
        std::string_view method, std::vector<bahamut::lua::LuaHandleValue> arguments, bool held = false)
    {
        const auto handler = bahamut::map::MakeDolMethodHandler(
            &runtime, session, bahamut::map::kStaticActorIdBase | 22004U, {}, {}, [held]
            {
                return held;
            },
            {},
            {});
        const auto result = handler(12, method, arguments);
        REQUIRE(result);
        REQUIRE(result->AsTable());
        return *result;
    }
};

// Casts, then waits without a bite until the session ends. Returns the last result.
bahamut::map::fishing::FishingStepResult WaitUntilFailed(
    bahamut::map::fishing::FishingSession&            session,
    bahamut::map::gathering::SessionClock::time_point now)
{
    using namespace bahamut::map;
    fishing::FishingActionInput cast;
    cast.action                       = fishing::FishingAction::SetDepth;
    cast.depthGauge                   = 50.0;
    fishing::FishingStepResult result = session.Advance(session.CurrentToken(), 501, cast, now);

    fishing::FishingActionInput noBite;
    noBite.action      = fishing::FishingAction::Wait;
    noBite.outcomeRoll = 0.99;
    noBite.candidate   = RodFish();
    for (int guard = 0; guard < 64 && !result.terminal; ++guard)
    {
        REQUIRE(result.error == gathering::StepError::None);
        REQUIRE(result.nextToken.has_value());
        result = session.Advance(*result.nextToken, 501, noBite, now);
    }
    return result;
}

// Casts, hooks a fish, then jigs far from the target angle until the session ends.
// The rank 30 fixture has tolerance 17, so a distance of 100 exceeds 3 * 17 and deals no damage.
bahamut::map::fishing::FishingStepResult JigUntilFailed(
    bahamut::map::fishing::FishingSession&            session,
    bahamut::map::gathering::SessionClock::time_point now)
{
    using namespace bahamut::map;
    fishing::FishingActionInput cast;
    cast.action     = fishing::FishingAction::SetDepth;
    cast.depthGauge = 50.0;
    auto result     = session.Advance(session.CurrentToken(), 501, cast, now);
    REQUIRE(result.nextToken.has_value());

    fishing::FishingActionInput bite;
    bite.action      = fishing::FishingAction::Wait;
    bite.outcomeRoll = 0.0;
    bite.targetAngle = 0;
    bite.candidate   = RodFish();
    result           = session.Advance(*result.nextToken, 501, bite, now);
    REQUIRE(result.bitten);
    REQUIRE(result.nextToken.has_value());

    fishing::FishingActionInput jig;
    jig.action = fishing::FishingAction::Jig;
    jig.angle  = 100;
    for (int guard = 0; guard < 64 && !result.terminal; ++guard)
    {
        REQUIRE(result.error == gathering::StepError::None);
        REQUIRE(result.nextToken.has_value());
        result = session.Advance(*result.nextToken, 501, jig, now);
    }
    return result;
}

// Drives the real spear commands against one authored point. The pick draw is first and the
// outcome draw second; every other draw is zero.
class SpearPointFixture
{
public:
    static constexpr std::uint32_t kActorId = 502;
    static constexpr std::uint32_t kPointId = 31;
    static constexpr std::uint32_t kZoneId  = 100;

    explicit SpearPointFixture(double outcomeRoll)
    : outcomeRoll_(outcomeRoll)
    {
        using namespace bahamut::map;
        const auto           start = RodStart();
        fishing::FishingPool spearPool;
        spearPool.id            = 9002;
        spearPool.placeId       = start.area.placeId;
        spearPool.gatheringType = "spearfishing";
        spearPool.grade         = 1;
        auto spearFish          = RodFish();
        spearFish.poolId        = spearPool.id;
        fixture.runtime.catalog = std::make_shared<const FishingCatalog>(
            std::vector{ start.pool, spearPool }, std::vector{ RodFish(), spearFish }, std::vector{ start.area }, std::vector<fishing::FishingBaitRule>{});
        gathering::GatheringPoint point;
        point.id            = kPointId;
        point.zoneId        = kZoneId;
        point.placeId       = start.area.placeId;
        point.gatheringType = "spearfishing";
        point.classId       = gathering::kClassFisher;
        point.commandId     = gathering::kCommandSpearfish;
        point.actorClassId  = gathering::kActorSpearfish;
        point.itemPoolId    = spearPool.id;
        gathering::NodeSelectionPolicy policy;
        policy.normalGroupLimit            = 1;
        policy.normalSpacing               = 1.0;
        policy.truthSelectionBucketSeconds = 600;
        fixture.runtime.gatheringCatalog   = std::make_shared<const GatheringCatalog>(
            std::vector{ point }, std::vector<gathering::LandGatheringPool>{}, std::vector<gathering::LandGatheringPoolEntry>{}, policy);
        fixture.runtime.bindings = { { kActorId, kPointId, kZoneId } };

        auto& session = fixture.session;
        auto& worn    = *session.character;
        worn.activeEquipment.entries.push_back({ 1, 79, kSpearOffhandItemId, 0 });
        CharacterInventoryItem offhand;
        offhand.itemId       = kSpearOffhandItemId;
        offhand.serverItemId = 79;
        offhand.quantity     = 1;
        worn.itemPackages.back().items.push_back(offhand);
        session.streamedActorIds     = { kActorId };
        session.pendingFishingSource = MapSession::PendingGatheringSource{ kActorId, gathering::kCommandSpearfish };

        handler_ = MakeDolMethodHandler(
            &fixture.runtime, session, kStaticActorIdBase | gathering::kCommandSpearfish, [this](std::span<const InventoryOperation>, DolExperience experience, std::uint32_t, gathering::StepToken)
            {
                ++awards;
                awardedExperience += experience.total;
                return std::string{};
            },
            {},
            {},
            [this](std::uint64_t)
            {
                ++completions;
                return true;
            },
            {},
            [this]
            {
                return draws_++ == 1 ? outcomeRoll_ : 0.0;
            });
    }

    bahamut::lua::LuaHandleValue Call(std::string_view method, std::vector<bahamut::lua::LuaHandleValue> arguments)
    {
        const auto result = handler_(12, method, arguments);
        REQUIRE(result);
        return *result;
    }

    void Begin()
    {
        const auto begin = Call("beginFishingSession", { static_cast<double>(bahamut::map::gathering::kCommandSpearfish), static_cast<double>(kActorId) });
        REQUIRE_FALSE(std::get<bool>(begin.AsTable()->fields.at("terminal").value));
        REQUIRE(fixture.session.activeFishingSession);
        REQUIRE(fixture.session.activeFishingPointId == kPointId);
    }

    bahamut::lua::LuaHandleValue Spear()
    {
        REQUIRE(fixture.session.activeFishingSession);
        const auto token = fixture.session.activeFishingSession->CurrentToken();
        return Call("advanceFishingSession", { static_cast<double>(token.sessionId), static_cast<double>(bahamut::map::gathering::kCommandSpearfish), 0.0, static_cast<double>(token.sequence) });
    }

    [[nodiscard]] bool PointRetired() const
    {
        const auto& retired = fixture.session.depletedGatheringPoints;
        return retired.size() == 1 && retired.front().zoneId == kZoneId && retired.front().pointId == kPointId;
    }

    FishingBeginFixture fixture;
    int                 awards            = 0;
    std::uint32_t       awardedExperience = 0;
    int                 completions       = 0;

private:
    double                               outcomeRoll_;
    int                                  draws_ = 0;
    bahamut::map::MapLuaDolMethodHandler handler_;
};

} // namespace

TEST_CASE("Fishing begin accepts a rod and bait without a pool rule", "[map][fishing][fishing-session]")
{
    FishingBeginFixture fixture;
    const auto          result = fixture.Call("beginFishingSession", { 22004.0, 12.0 });
    CHECK_FALSE(std::get<bool>(result.AsTable()->fields.at("terminal").value));
    REQUIRE(fixture.session.activeFishingSession);
    CHECK(fixture.session.activeFishingSession->SourceActorId() == 12);
    REQUIRE(fixture.session.activeFishingBait);
    CHECK(fixture.session.activeFishingBait->biteBonus == 0.0);
    CHECK(fixture.session.activeFishingBait->weightMultiplier == 1.0);
    CHECK(fixture.session.activeFishingBait->lureLossChance == 0.0);
}

TEST_CASE("A zero-loss fishing lure is retained and revalidated after depth", "[map][fishing][fishing-session]")
{
    using namespace bahamut::map;
    constexpr std::uint32_t  kLureItemId = 3940101;
    FishingBeginFixture      fixture;
    const auto               start = RodStart();
    fishing::FishingBaitRule rule;
    rule.itemId             = kLureItemId;
    rule.poolId             = 0;
    rule.lureLossChance     = 0.0;
    fixture.runtime.catalog = std::make_shared<const FishingCatalog>(
        std::vector{ start.pool }, std::vector{ RodFish() }, std::vector{ start.area }, std::vector{ rule });
    auto& character                                 = *fixture.session.character;
    character.activeEquipment.entries.back().itemId = kLureItemId;
    for (auto& package : character.itemPackages)
    {
        package.items.back().itemId = kLureItemId;
    }
    const auto quantity = [&character]
    {
        const auto* package = FindCharacterItemPackage(character, kCharacterItemPackageNormal);
        return package != nullptr ? package->items.back().quantity : 0U;
    };

    const auto begin = fixture.Call("beginFishingSession", { 22004.0, 12.0 });
    CHECK_FALSE(std::get<bool>(begin.AsTable()->fields.at("terminal").value));
    REQUIRE(fixture.session.activeFishingBait);
    CHECK(fixture.session.activeFishingBait->itemId == kLureItemId);
    CHECK(fixture.session.activeFishingBait->lureLossChance == 0.0);

    // Identity comes from the item range, so accepting depth does not consume the lure.
    auto token = fixture.session.activeFishingSession->CurrentToken();
    auto depth = fixture.Call("advanceFishingSession",
                              { static_cast<double>(token.sessionId), 22711.0, 50.0, static_cast<double>(token.sequence) });
    CHECK_FALSE(std::get<bool>(depth.AsTable()->fields.at("terminal").value));
    CHECK(quantity() == 1);

    // Later steps still reselect the lure, so removing it ends the cast.
    REQUIRE(fixture.session.activeFishingSession);
    token = fixture.session.activeFishingSession->CurrentToken();
    character.activeEquipment.entries.pop_back();
    const auto wait = fixture.Call("advanceFishingSession",
                                   { static_cast<double>(token.sessionId), 22711.0, 50.0, static_cast<double>(token.sequence) });
    CHECK(std::get<std::string>(wait.AsTable()->fields.at("error").value) == "staleBait");
}

TEST_CASE("Fishing nonterminal jigs report direction and keep damage and the catch", "[map][fishing][fishing-session]")
{
    using namespace bahamut::map;
    constexpr std::uint32_t kLureItemId = 3940101;
    FishingBeginFixture     fixture;
    const auto              start = RodStart();
    // Difficulty 100 gives the fish full HP and the minimum jig tolerance of 8; the sweet spot
    // sets the target angle to 50.
    auto fish       = RodFish();
    fish.difficulty = 100;
    fish.sweetSpot  = 0;
    fishing::FishingBaitRule rule;
    rule.itemId             = kLureItemId;
    rule.lureLossChance     = 0.0;
    fixture.runtime.catalog = std::make_shared<const FishingCatalog>(
        std::vector{ start.pool }, std::vector{ fish }, std::vector{ start.area }, std::vector{ rule });
    auto& character                                 = *fixture.session.character;
    character.activeEquipment.entries.back().itemId = kLureItemId;
    for (auto& package : character.itemPackages)
    {
        package.items.back().itemId = kLureItemId;
    }
    static_cast<void>(fixture.Call("beginFishingSession", { 22004.0, 12.0 }));
    REQUIRE(fixture.session.activeFishingSession);

    int  awards  = 0;
    auto handler = MakeDolMethodHandler(
        &fixture.runtime, fixture.session, kStaticActorIdBase | 22004U, [&awards](std::span<const InventoryOperation>, DolExperience, std::uint32_t, gathering::StepToken)
        {
            ++awards;
            return std::string{};
        },
        {},
        {},
        {},
        {},
        []
        {
            return 0.0;
        });
    const auto advance = [&](double actionId, double value)
    {
        REQUIRE(fixture.session.activeFishingSession);
        const auto token  = fixture.session.activeFishingSession->CurrentToken();
        const auto result = handler(12, "advanceFishingSession", std::vector<bahamut::lua::LuaHandleValue>{ static_cast<double>(token.sessionId), actionId, value, static_cast<double>(token.sequence) });
        REQUIRE(result);
        REQUIRE(result->AsTable());
        return *result;
    };
    const auto number = [](const bahamut::lua::LuaHandleValue& result, const char* name)
    {
        return std::get<double>(result.AsTable()->fields.at(name).value);
    };

    // The draw of 0 always bites. Depth is accepted, then one Wait hooks the fish.
    static_cast<void>(advance(22711.0, 50.0));
    const auto bite = advance(22711.0, 50.0);
    CHECK(number(bite, "messageId") == 41.0);
    CHECK(number(bite, "hp") == 100.0);

    struct Jig
    {
        double angle;
        double messageId;
        double hp;
    };

    // Target 50, tolerance 8: angle 62 hits for 24 with no earlier distance, 100 and 90 miss
    // (farther, closer), a repeated 90 misses at the same distance, and 50 is the sweet spot for 35.
    const Jig jigs[] = {
        { 62.0, 50.0, 76.0 },
        { 100.0, 43.0, 76.0 },
        { 90.0, 44.0, 76.0 },
        { 90.0, 49.0, 76.0 },
        { 50.0, 51.0, 41.0 },
        { 50.0, 51.0, 6.0 },
    };
    for (const Jig& jig : jigs)
    {
        CAPTURE(jig.angle);
        const auto step = advance(22708.0, jig.angle);
        CHECK_FALSE(std::get<bool>(step.AsTable()->fields.at("terminal").value));
        CHECK(number(step, "messageId") == jig.messageId);
        CHECK(number(step, "hp") == jig.hp);
        CHECK(number(step, "itemId") == 0.0);
        CHECK(number(step, "quantity") == 0.0);
    }
    CHECK(awards == 0);

    const auto caught = advance(22708.0, 50.0);
    CHECK(std::get<bool>(caught.AsTable()->fields.at("terminal").value));
    CHECK(number(caught, "messageId") == 25.0);
    CHECK(number(caught, "itemId") == 2001.0);
    CHECK(number(caught, "quantity") == 1.0);
    CHECK(number(caught, "hp") == 0.0);
    CHECK(awards == 1);
}

TEST_CASE("Fishing refusals return player text", "[map][fishing][fishing-session]")
{
    for (const std::string_view reason : { "persistenceFailed", "invalidArguments", "unsupportedCommand", "sourceMismatch", "wrongClass", "missingRod", "invalidState", "invalidArea", "sessionLimit", "missingEquippedBait", "alreadyActive", "invalidSession", "invalidAction", "staleBait" })
    {
        CAPTURE(reason);
        FishingBeginFixture                       fixture;
        auto&                                     character = *fixture.session.character;
        std::string_view                          method    = "beginFishingSession";
        std::vector<bahamut::lua::LuaHandleValue> arguments{ 22004.0, 12.0 };
        if (reason == "invalidArguments")
        {
            arguments.clear();
        }
        if (reason == "sourceMismatch")
        {
            arguments[1] = 20006.0;
        }
        if (reason == "unsupportedCommand")
        {
            arguments[0] = 1.0;
        }
        if (reason == "alreadyActive")
        {
            fixture.session.activeFishingSession = bahamut::map::fishing::FishingSession::Begin(RodStart());
        }
        if (reason == "wrongClass")
        {
            character.parameters.mainSkill = bahamut::ClassIdFromValue(1U);
        }
        if (reason == "missingRod")
        {
            character.activeEquipment.entries.erase(character.activeEquipment.entries.begin());
        }
        if (reason == "invalidState")
        {
            character.parameters.hp = 0;
        }
        if (reason == "invalidArea")
        {
            fixture.runtime.catalog.reset();
        }
        if (reason == "sessionLimit")
        {
            fixture.session.nextDolSessionSequence = 0;
        }
        if (reason == "missingEquippedBait")
        {
            character.activeEquipment.entries.pop_back();
        }
        if (reason == "invalidSession")
        {
            method = "advanceFishingSession";
        }
        if (reason == "invalidAction" || reason == "staleBait")
        {
            static_cast<void>(fixture.Call("beginFishingSession", arguments));
            REQUIRE(fixture.session.activeFishingSession);
            const auto token = fixture.session.activeFishingSession->CurrentToken();
            method           = "advanceFishingSession";
            arguments        = { static_cast<double>(token.sessionId), reason == "invalidAction" ? 1.0 : 22711.0, 50.0, static_cast<double>(token.sequence) };
            if (reason == "staleBait")
            {
                character.activeEquipment.entries.pop_back();
            }
        }
        const auto result = fixture.Call(method, arguments, reason == "persistenceFailed");
        CHECK(std::get<bool>(result.AsTable()->fields.at("terminal").value));
        CHECK(std::get<std::string>(result.AsTable()->fields.at("error").value) == reason);
        CHECK_FALSE(std::get<std::string>(result.AsTable()->fields.at("failureText").value).empty());
    }
}

TEST_CASE("An authored fishing point retains its explicit pool", "[map][fishing][fishing-session]")
{
    using namespace bahamut::map;
    FishingBeginFixture fixture;
    const auto          start = RodStart();
    auto                pool  = start.pool;
    pool.id                   = 9003;
    auto fish                 = RodFish();
    fish.poolId               = pool.id;
    // Point selection requires an area whose pool is the point's pool; the nearest area
    // at the same place keeps its different default pool.
    auto pointArea          = start.area;
    pointArea.id            = 2;
    pointArea.fishingPoolId = pool.id;
    fixture.runtime.catalog = std::make_shared<const FishingCatalog>(
        std::vector{ start.pool, pool }, std::vector{ RodFish(), fish }, std::vector{ start.area, pointArea }, std::vector<fishing::FishingBaitRule>{});
    gathering::GatheringPoint point;
    point.id            = 17;
    point.zoneId        = 100;
    point.placeId       = 200;
    point.gatheringType = "fishing";
    point.classId       = gathering::kClassFisher;
    point.commandId     = gathering::kCommandFish;
    point.actorClassId  = gathering::kActorFish;
    point.itemPoolId    = pool.id;
    gathering::NodeSelectionPolicy policy;
    policy.normalGroupLimit            = 1;
    policy.normalSpacing               = 1.0;
    policy.truthSelectionBucketSeconds = 600;
    fixture.runtime.gatheringCatalog   = std::make_shared<const GatheringCatalog>(
        std::vector{ point }, std::vector<gathering::LandGatheringPool>{}, std::vector<gathering::LandGatheringPoolEntry>{}, policy);
    fixture.runtime.bindings             = { { 501, point.id, point.zoneId } };
    fixture.session.streamedActorIds     = { 501 };
    fixture.session.pendingFishingSource = MapSession::PendingGatheringSource{ 501, gathering::kCommandFish };
    const auto result                    = fixture.Call("beginFishingSession", { 22004.0, 501.0 });
    CHECK_FALSE(std::get<bool>(result.AsTable()->fields.at("terminal").value));
    REQUIRE(fixture.session.activeFishingSession);
    CHECK(fixture.session.activeFishingPoolId == pool.id);
    const auto token = fixture.session.activeFishingSession->CurrentToken();
    const auto next  = fixture.Call("advanceFishingSession",
                                    { static_cast<double>(token.sessionId), 22709.0, 0.0, static_cast<double>(token.sequence) });
    CHECK(std::get<std::string>(next.AsTable()->fields.at("error").value) == "cancelled");
}

TEST_CASE("A fishing bite offers another wait before the first jig", "[map][fishing][fishing-session]")
{
    using namespace bahamut::map;
    auto session = fishing::FishingSession::Begin(RodStart());
    REQUIRE(session);
    fishing::FishingActionInput input;
    input.action = fishing::FishingAction::SetDepth;
    auto step    = session->Advance(session->CurrentToken(), 501, input);
    REQUIRE(step.nextToken);
    input.action    = fishing::FishingAction::Wait;
    input.candidate = RodFish();
    step            = session->Advance(*step.nextToken, 501, input);
    REQUIRE(step.bitten);
    REQUIRE(step.nextToken);
    input.outcomeRoll = 0.99;
    step              = session->Advance(*step.nextToken, 501, input);
    CHECK(step.error == gathering::StepError::None);
    CHECK(step.phase == fishing::FishingPhase::Waiting);
    CHECK_FALSE(step.bitten);
    REQUIRE(step.nextToken);
    input.action = fishing::FishingAction::Jig;
    CHECK(session->Advance(*step.nextToken, 501, input).error == gathering::StepError::InvalidAction);
}

TEST_CASE("A jig prices its damage from the stats of its own step", "[map][fishing][fishing-session]")
{
    using namespace bahamut::map;
    const auto now = gathering::SessionClock::time_point{} + std::chrono::seconds(500);
    // Difficulty 100 starts the fish at full HP; a jig on the target angle then deals 35 plus
    // gathering / 50 (2 here) plus the strike bonus.
    auto fish          = RodFish();
    fish.difficulty    = 100;
    const auto jigStep = [&](const std::optional<fishing::FishingStats>& current, int angle)
    {
        auto start              = RodStart();
        start.stats.strikeBonus = 20;
        auto session            = fishing::FishingSession::Begin(start, now);
        REQUIRE(session);
        fishing::FishingActionInput input;
        input.action = fishing::FishingAction::SetDepth;
        auto step    = session->Advance(session->CurrentToken(), 501, input, now);
        REQUIRE(step.nextToken);
        input.action      = fishing::FishingAction::Wait;
        input.outcomeRoll = 0.0;
        input.targetAngle = 50;
        input.candidate   = fish;
        step              = session->Advance(*step.nextToken, 501, input, now);
        REQUIRE(step.bitten);
        REQUIRE(step.nextToken);
        fishing::FishingActionInput jig;
        jig.action       = fishing::FishingAction::Jig;
        jig.angle        = angle;
        jig.currentStats = current;
        step             = session->Advance(*step.nextToken, 501, jig, now);
        REQUIRE(step.error == gathering::StepError::None);
        REQUIRE_FALSE(step.terminal);
        return step;
    };
    // The begin snapshot carries the strike bonus; a step that reports stats without it deals less.
    CHECK(jigStep(std::nullopt, 50).fishHp == 100 - 57);
    CHECK(jigStep(RodStart().stats, 50).fishHp == 100 - 37);

    // Distance 15 from the target: the begin snapshot (strike 20) has tolerance 8 + (-6) + 1 + 20 = 23, so
    // the jig is a sweet-spot hit for 57. Current stats have the minimum tolerance 8, so distance 15 is
    // within twice the tolerance and deals 24 plus 2, with no sweet-spot guidance.
    const auto snapshot = jigStep(std::nullopt, 65);
    CHECK(snapshot.jigGuidance == fishing::FishingJigGuidance::SweetSpot);
    CHECK(snapshot.fishHp == 100 - 57);
    const auto current = jigStep(RodStart().stats, 65);
    CHECK(current.jigGuidance != fishing::FishingJigGuidance::SweetSpot);
    CHECK(current.fishHp == 100 - 26);
}

TEST_CASE("A second biting fishing wait keeps the first hooked fish", "[map][fishing][fishing-session]")
{
    using namespace bahamut::map;
    const auto now     = gathering::SessionClock::time_point{} + std::chrono::seconds(500);
    auto       session = fishing::FishingSession::Begin(RodStart(), now);
    REQUIRE(session);
    fishing::FishingActionInput input;
    input.action = fishing::FishingAction::SetDepth;
    auto step    = session->Advance(session->CurrentToken(), 501, input, now);
    REQUIRE(step.nextToken);

    input.action      = fishing::FishingAction::Wait;
    input.outcomeRoll = 0.0;
    input.targetAngle = 0;
    input.candidate   = RodFish();
    step              = session->Advance(*step.nextToken, 501, input, now);
    REQUIRE(step.bitten);
    REQUIRE(step.nextToken);

    auto other        = RodFish();
    other.itemId      = 2002;
    input.candidate   = other;
    input.targetAngle = 100;
    step              = session->Advance(*step.nextToken, 501, input, now);
    REQUIRE(step.bitten);
    REQUIRE(step.nextToken);

    fishing::FishingActionInput jig;
    jig.action   = fishing::FishingAction::Jig;
    jig.angle    = 0;
    jig.quantity = 1;
    jig.quality  = 1;
    for (int guard = 0; guard < 64 && !step.terminal; ++guard)
    {
        REQUIRE(step.error == gathering::StepError::None);
        REQUIRE(step.nextToken);
        step = session->Advance(*step.nextToken, 501, jig, now);
    }
    CHECK(step.success);
    CHECK(step.rewardReady);
    CHECK(step.itemId == 2001);
}

TEST_CASE("Fishing spear candidates do not use the rod depth slider", "[map][fishing][fishing-session]")
{
    using namespace bahamut::map;
    auto start               = RodStart();
    start.mode               = fishing::FishingMode::Spearfishing;
    start.pool.id            = start.area.spearfishingPoolId;
    start.pool.gatheringType = "spearfishing";
    start.sourceCommandId    = gathering::kCommandSpearfish;
    auto session             = fishing::FishingSession::Begin(start);
    REQUIRE(session);
    auto fish     = RodFish();
    fish.poolId   = start.pool.id;
    fish.minDepth = fish.maxDepth = 1;
    fishing::FishingActionInput input;
    input.action    = fishing::FishingAction::Spear;
    input.candidate = fish;
    const auto step = session->Advance(session->CurrentToken(), 501, input);
    CHECK(step.error == gathering::StepError::None);
    CHECK(step.rewardReady);
}

TEST_CASE("Fishing rod session consumes each token and exposes one award", "[map][fishing][fishing-session]")
{
    using namespace bahamut::map;
    const auto now     = gathering::SessionClock::time_point{} + std::chrono::seconds(500);
    auto       session = fishing::FishingSession::Begin(RodStart(), now);
    REQUIRE(session.has_value());

    fishing::FishingActionInput cast;
    cast.action           = fishing::FishingAction::SetDepth;
    cast.depthGauge       = 50.0;
    const auto castResult = session->Advance(session->CurrentToken(), 501, cast, now);
    REQUIRE(castResult.error == gathering::StepError::None);
    REQUIRE(castResult.nextToken.has_value());
    CHECK(castResult.depth == 5);
    CHECK(castResult.phase == fishing::FishingPhase::Waiting);

    fishing::FishingActionInput noBite;
    noBite.action         = fishing::FishingAction::Wait;
    noBite.outcomeRoll    = 0.99;
    noBite.candidate      = RodFish();
    const auto waitResult = session->Advance(*castResult.nextToken, 501, noBite, now);
    REQUIRE(waitResult.nextToken.has_value());
    CHECK_FALSE(waitResult.bitten);
    CHECK_FALSE(waitResult.rewardReady);
    CHECK(session->Advance(*castResult.nextToken, 501, noBite, now).error == gathering::StepError::StaleToken);

    fishing::FishingActionInput bite = noBite;
    bite.outcomeRoll                 = 0.0;
    bite.targetAngle                 = 50;
    const auto biteResult            = session->Advance(*waitResult.nextToken, 501, bite, now);
    REQUIRE(biteResult.nextToken.has_value());
    CHECK(biteResult.bitten);
    CHECK_FALSE(biteResult.rewardReady);
    CHECK(biteResult.phase == fishing::FishingPhase::Jig);

    fishing::FishingActionInput jig;
    jig.action      = fishing::FishingAction::Jig;
    jig.angle       = 50;
    jig.quantity    = 2;
    jig.quality     = 4;
    const auto jig1 = session->Advance(*biteResult.nextToken, 501, jig, now);
    REQUIRE(jig1.nextToken.has_value());
    CHECK_FALSE(jig1.rewardReady);
    const auto jig2 = session->Advance(*jig1.nextToken, 501, jig, now);
    CHECK(jig2.error == gathering::StepError::None);
    CHECK(jig2.terminal);
    CHECK(jig2.success);
    CHECK(jig2.rewardReady);
    CHECK(jig2.depleted);
    CHECK(jig2.itemId == 2001);
    CHECK(jig2.quantity == 2);
    CHECK(jig2.quality == 4);
    CHECK(jig2.awardToken == jig1.nextToken);
    CHECK_FALSE(session->Advance(*jig1.nextToken, 501, jig, now).rewardReady);
}

TEST_CASE("Fishing rod session keeps the default wait and jig limits", "[map][fishing][fishing-session]")
{
    using namespace bahamut::map;
    const auto                         now   = gathering::SessionClock::time_point{} + std::chrono::seconds(520);
    const fishing::FishingSessionStart start = RodStart();
    CHECK(start.maximumWaits == fishing::kMaximumWaits);
    CHECK(start.maximumJigs == fishing::kMaximumJigs);

    auto waits = fishing::FishingSession::Begin(start, now);
    REQUIRE(waits.has_value());
    const auto waitEnd = WaitUntilFailed(*waits, now);
    CHECK(waitEnd.terminal);
    CHECK(waitEnd.phase == fishing::FishingPhase::Failed);
    CHECK(waitEnd.waits == 5);

    auto jigs = fishing::FishingSession::Begin(start, now);
    REQUIRE(jigs.has_value());
    const auto jigEnd = JigUntilFailed(*jigs, now);
    CHECK(jigEnd.terminal);
    CHECK(jigEnd.phase == fishing::FishingPhase::Failed);
    CHECK_FALSE(jigEnd.rewardReady);
    CHECK(jigEnd.jigs == 8);
}

TEST_CASE("Fishing rod session honors raised wait and jig limits", "[map][fishing][fishing-session]")
{
    using namespace bahamut::map;
    const auto                   now   = gathering::SessionClock::time_point{} + std::chrono::seconds(540);
    fishing::FishingSessionStart start = RodStart();
    start.maximumWaits                 = 7;
    start.maximumJigs                  = 10;

    auto waits = fishing::FishingSession::Begin(start, now);
    REQUIRE(waits.has_value());
    const auto waitEnd = WaitUntilFailed(*waits, now);
    CHECK(waitEnd.terminal);
    CHECK(waitEnd.phase == fishing::FishingPhase::Failed);
    CHECK(waitEnd.waits == 7);

    auto jigs = fishing::FishingSession::Begin(start, now);
    REQUIRE(jigs.has_value());
    const auto jigEnd = JigUntilFailed(*jigs, now);
    CHECK(jigEnd.terminal);
    CHECK(jigEnd.phase == fishing::FishingPhase::Failed);
    CHECK_FALSE(jigEnd.rewardReady);
    CHECK(jigEnd.jigs == 10);
}

TEST_CASE("Fishing rod session rejects non-positive wait and jig limits", "[map][fishing][fishing-session]")
{
    using namespace bahamut::map;
    fishing::FishingSessionStart start = RodStart();
    CHECK(fishing::FishingSession::Begin(start).has_value());

    start.maximumWaits = 0;
    CHECK_FALSE(fishing::FishingSession::Begin(start).has_value());
    start.maximumWaits = -1;
    CHECK_FALSE(fishing::FishingSession::Begin(start).has_value());

    start             = RodStart();
    start.maximumJigs = 0;
    CHECK_FALSE(fishing::FishingSession::Begin(start).has_value());
}

TEST_CASE("Fishing spear binds its actor and expires without reward", "[map][fishing][fishing-session]")
{
    using namespace bahamut::map;
    fishing::FishingSessionStart start = RodStart();
    start.sessionId                    = 102;
    start.mode                         = fishing::FishingMode::Spearfishing;
    start.sourceCommandId              = gathering::kCommandSpearfish;
    start.pool.id                      = 9002;
    start.pool.gatheringType           = "spearfishing";
    start.area.fishingPoolId           = 9001;
    start.area.spearfishingPoolId      = 9002;
    const auto now                     = gathering::SessionClock::time_point{} + std::chrono::seconds(600);
    auto       session                 = fishing::FishingSession::Begin(start, now);
    REQUIRE(session.has_value());

    fishing::FishingActionInput spear;
    spear.action            = fishing::FishingAction::Spear;
    spear.candidate         = RodFish();
    spear.candidate->poolId = 9002;
    spear.outcomeRoll       = 0.0;
    spear.quantity          = 1;
    spear.quality           = 1;
    const auto wrongActor   = session->Advance(session->CurrentToken(), 502, spear, now);
    CHECK(wrongActor.error == gathering::StepError::ActorMismatch);
    const auto caught = session->Advance(session->CurrentToken(), 501, spear, now);
    CHECK(caught.error == gathering::StepError::None);
    CHECK(caught.terminal);
    CHECK(caught.rewardReady);
    CHECK(caught.depleted);
    CHECK(caught.itemId == 2001);
    CHECK(caught.awardToken == caught.consumedToken);

    start.sessionId = 104;
    auto missed     = fishing::FishingSession::Begin(start, now);
    REQUIRE(missed.has_value());
    spear.outcomeRoll = 0.99;
    const auto miss   = missed->Advance(missed->CurrentToken(), 501, spear, now);
    CHECK(miss.error == gathering::StepError::None);
    CHECK(miss.terminal);
    CHECK_FALSE(miss.rewardReady);
    CHECK_FALSE(miss.success);
    CHECK(miss.depleted);
    CHECK(miss.depletionToken == miss.consumedToken);
    spear.outcomeRoll = 0.0;

    start.sessionId = 103;
    auto expired    = fishing::FishingSession::Begin(start, now);
    REQUIRE(expired.has_value());
    const auto expiry = expired->Advance(
        expired->CurrentToken(), 501, spear, now + fishing::kFishingSessionTtl);
    CHECK(expiry.error == gathering::StepError::Expired);
    CHECK(expiry.terminal);
    CHECK(expiry.phase == fishing::FishingPhase::Expired);
    CHECK_FALSE(expiry.rewardReady);
}

TEST_CASE("Fishing catalog resolves mode pools and specific bait rules", "[map][fishing][fishing-session]")
{
    using namespace bahamut::map;
    fishing::FishingPool      rodPool{ 1, 20, "fishing", 1, "river", "rod" };
    fishing::FishingPool      spearPool{ 2, 20, "spearfishing", 1, "river", "spear" };
    fishing::FishingPoolEntry rodEntry{ 1, 100, 2, 0, 10, std::nullopt, 1, 1 };
    fishing::FishingPoolEntry spearEntry{ 2, 101, 1, 0, 10, std::nullopt, 1, 1 };
    fishing::FishingArea      area{ 3, 4, 20, "Test River", 1, 1, 5.0F, 6.0F, 1, 2, "river" };
    fishing::FishingBaitRule  broad{ 55, "neutral", 0, 0.05, 1.0, 0.10 };
    fishing::FishingBaitRule  exact{ 55, "river", 1, 0.10, 1.2, 0.05 };
    FishingCatalog            catalog({ rodPool, spearPool }, { rodEntry, spearEntry }, { area }, { broad, exact });

    CHECK(catalog.IsAreaUsable(area, fishing::FishingMode::Rod));
    CHECK(catalog.IsAreaUsable(area, fishing::FishingMode::Spearfishing));
    CHECK(catalog.EntriesForPool(2).size() == 1);
    const auto* rule = catalog.BaitRuleFor(55, "river", 1);
    REQUIRE(rule != nullptr);
    CHECK(rule->biteBonus == 0.10);
    CHECK(catalog.AreaById(3) != nullptr);
}

// A missed ordinary spear attempt retires its authored point without a reward.
TEST_CASE("A missed spear attempt retires its authored point without a reward", "[map][fishing][fishing-session][spear]")
{
    SpearPointFixture run(0.99);
    run.Begin();
    const auto step = run.Spear();
    CHECK(std::get<bool>(step.AsTable()->fields.at("terminal").value));
    CHECK(std::get<bool>(step.AsTable()->fields.at("depleted").value));
    CHECK(std::get<double>(step.AsTable()->fields.at("itemId").value) == 0.0);
    CHECK(std::get<double>(step.AsTable()->fields.at("quantity").value) == 0.0);
    CHECK(run.awards == 0);
    CHECK(run.awardedExperience == 0);
    CHECK(run.PointRetired());
    REQUIRE(run.fixture.session.pendingGatheringNodeCompletions.size() == 1);
    CHECK(run.fixture.session.pendingGatheringNodeCompletions.front().pointId == SpearPointFixture::kPointId);

    const auto token    = run.fixture.session.activeFishingSession->CurrentToken();
    const auto complete = run.Call("completeFishingGatheringNode", { static_cast<double>(token.sessionId) });
    CHECK(std::get<bool>(complete.value));
    CHECK(run.completions == 1);
    CHECK_FALSE(run.fixture.session.activeFishingSession);
}

TEST_CASE("A caught spear attempt retires its authored point and pays", "[map][fishing][fishing-session][spear]")
{
    SpearPointFixture run(0.0);
    run.Begin();
    const auto step = run.Spear();
    CHECK(std::get<bool>(step.AsTable()->fields.at("terminal").value));
    CHECK(std::get<bool>(step.AsTable()->fields.at("depleted").value));
    CHECK(std::get<double>(step.AsTable()->fields.at("itemId").value) == 2001.0);
    CHECK(run.awards == 1);
    CHECK(run.awardedExperience > 0);
    CHECK(run.PointRetired());
}

TEST_CASE("A cancelled spear attempt keeps its authored point", "[map][fishing][fishing-session][spear]")
{
    SpearPointFixture run(0.0);
    run.Begin();
    const auto token     = run.fixture.session.activeFishingSession->CurrentToken();
    const auto cancelled = run.Call("cancelFishingSession", { static_cast<double>(token.sessionId), 0.0, static_cast<double>(token.sequence) });
    CHECK(std::get<bool>(cancelled.value));
    CHECK_FALSE(run.fixture.session.activeFishingSession);
    CHECK(run.fixture.session.depletedGatheringPoints.empty());
    CHECK(run.fixture.session.pendingGatheringNodeCompletions.empty());
    CHECK(run.awards == 0);
}
