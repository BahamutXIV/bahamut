#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "harness/starter_actions.h"
#include "map/map_runtime_tests_common.h"

namespace
{

class GigantoadResultsRuntime final : public bahamut::map::IMapLuaRuntime
{
public:
    bool immunityDuringPublication = false;

    std::shared_ptr<const bahamut::map::MobBehaviorCatalog> GetMobBehaviorCatalog() const override
    {
        return ProductionMobBehaviors();
    }

    bahamut::map::MapLuaRuntimeStatus CallPlayerHook(
        bahamut::map::MapLuaHookKind hook, bahamut::map::MapSession& session, std::uint32_t zone, std::string_view) override
    {
        bahamut::map::MapLuaRuntimeStatus status;
        status.hook        = hook;
        status.sessionId   = session.sessionId;
        status.characterId = session.ActorId();
        status.zoneId      = zone;
        status.executed    = true;
        return status;
    }

    bahamut::map::MapLuaRuntimeStatus FireMobBattleCommand(
        const bahamut::map::MobState& source, std::uint32_t zone, std::string_view, const bahamut::map::BattleCommandRequest& request, const bahamut::map::BattleCommandDispatchStats&) override
    {
        using namespace bahamut::map;
        MapLuaRuntimeStatus status;
        status.hook        = immunityDuringPublication ? MapLuaHookKind::GmCommand : MapLuaHookKind::BattleCommand;
        status.characterId = source.actorId;
        status.zoneId      = zone;
        status.executed    = true;
        // Two copies of the first-hit row reproduce a repeated script result.
        // The source-owned queue must publish/apply only one draw-in.
        for (unsigned i = 0; i < 2; ++i)
        {
            MapLuaRuntimeAction action;
            action.kind                  = MapLuaRuntimeActionKind::PushActionResult;
            action.targetActorId         = request.targetActorId;
            action.actionAmount          = 1U;
            action.actionHasResultFields = true;
            action.actionLanded          = true;
            action.actionHitNum          = 1U;
            action.actionTextId          = 30301U;
            status.runtimeActions.push_back(action);
        }
        if (immunityDuringPublication)
        {
            // Exercise an existing modifier owner between result preparation
            // and movement application, without a new immunity test interface.
            MapLuaRuntimeAction action;
            action.kind          = MapLuaRuntimeActionKind::PlayerSetMod;
            action.actorId       = request.targetActorId;
            action.modifierId    = 130U;
            action.modifierValue = 1;
            status.runtimeActions.push_back(action);
        }
        return status;
    }
};

std::size_t TargetDrawInPackets(const std::vector<bahamut::protocol::SubPacket>& sends)
{
    return static_cast<std::size_t>(std::count_if(sends.begin(), sends.end(), [](const auto& packet)
                                                  {
                                                      return packet.header.sourceId == 0x100U &&
                                                             HasOpcode(packet, bahamut::protocol::MapServerOpcode::MoveActorToPosition);
                                                  }));
}

struct GigantoadMovementFixture
{
    bahamut::test::TestChar        character = bahamut::test::TestChar::Create(MakeCharacter(135U));
    bahamut::map::ZoneRegistry     zones     = MakeZoneRegistry({ 135U });
    GigantoadResultsRuntime        lua;
    bahamut::map::SeededMapRuntime runtime{ zones, lua };
    static constexpr std::uint32_t mobId = 0x500U;

    GigantoadMovementFixture()
    {
        using namespace bahamut::map;
        REQUIRE(character.Error().empty());
        PrimeLoggedInRuntime(runtime);
        auto* player = runtime.Sessions().GetSession(0x100U);
        REQUIRE(player != nullptr);
        REQUIRE(player->character.has_value());
        player->character->parameters.hp = player->character->parameters.hpMax = 10000U;
        player->character->position                                            = { 10.0, 0.0, 0.0, 0.0 };
        auto& mob                                                              = runtime.Mobs().GetOrCreate(mobId);
        mob.actorId                                                            = mobId;
        mob.poolId                                                             = 139008U;
        mob.battleNpcId                                                        = 135278U;
        mob.classId                                                            = 2103103U;
        mob.currentJob                                                         = 2U;
        mob.level                                                              = 42U;
        mob.zoneId                                                             = 135U;
        mob.skillListId                                                        = 5027U;
        mob.isHostile                                                          = true;
        mob.hp = mob.hpMax = 500U;
        mob.position = mob.homePosition = { 0.0, 0.0, 0.0, 0.0 };
        mob.currentAIState              = MobAIState::Engaged;
        mob.enmity.AddEnmity(0x100U, 100.0);
        BattleCommandSpec spec;
        spec.commandType   = BattleCommandType::WeaponSkill;
        spec.scriptName    = "actions/mobskills/gigantoad";
        spec.animationId   = 0x13004000U;
        spec.recastSeconds = 3U;
        spec.range         = 20U;
        spec.rangeHeight   = 10U;
        REQUIRE(runtime.BattleCommands().Register(23262U, spec));
        TargetFind           find(runtime.Sessions(), runtime.Mobs(), mobId);
        BattleCommandRequest request;
        request.sourceActorId       = mobId;
        request.targetActorId       = 0x100U;
        request.commandType         = BattleCommandType::WeaponSkill;
        request.commandId           = 23262U;
        request.scriptName          = spec.scriptName;
        request.hasAoeOrigin        = true;
        request.aoeOriginX          = 0.0;
        request.aoeOriginY          = 0.0;
        request.aoeOriginZ          = 0.0;
        request.aoeOriginFacing     = 0.0;
        request.validMobPoolId      = mob.poolId;
        request.validMobBattleNpcId = mob.battleNpcId;
        request.validMobClassId     = mob.classId;
        request.validJob            = mob.currentJob;
        request.validLevel          = mob.level;
        request.nominalTpQuote      = spec.tpCost;
        request.effectiveMpQuote    = spec.mpCost;
        request.validCasterHandle   = find.FindSingleTarget(mobId, { TargetRelation::Self, TargetLife::Alive });
        request.validTargetFilter   = { TargetRelation::Hostile, TargetLife::Alive };
        request.validTargetHandle   = find.FindSingleTarget(0x100U, request.validTargetFilter);
        REQUIRE(request.validCasterHandle.has_value());
        REQUIRE(request.validTargetHandle.has_value());
        mob.activeSkillRequest = request;
        mob.skillResolveMillis = 1000U;
    }
};

} // namespace

TEST_CASE("Sticky Tongue draws the target to the source body radius once", "[map][gigantoad][movement][gigantoad-draw-in]")
{
    using namespace bahamut::map;
    GigantoadMovementFixture fixture;
    // The client draws in to where the source stands, not to the admitted origin.
    fixture.runtime.Mobs().GetOrCreate(fixture.mobId).position.x = 2.0;
    const auto result                                            = fixture.runtime.TickMobAt(fixture.mobId, 1000U);
    REQUIRE(result.Succeeded());
    const auto* player = fixture.runtime.Sessions().GetSession(0x100U);
    REQUIRE(player != nullptr);
    REQUIRE(player->character->position.x == Catch::Approx(2.5));
    // The client runs the move itself; 0x00CF never reaches the moved player.
    REQUIRE(TargetDrawInPackets(result.clientSends) == 0U);
    REQUIRE_FALSE(fixture.runtime.Mobs().Get(fixture.mobId)->activeSkillRequest.has_value());
    const auto repeated = fixture.runtime.TickMobAt(fixture.mobId, 1001U);
    REQUIRE(TargetDrawInPackets(repeated.clientSends) == 0U);
}

TEST_CASE("Sticky Tongue draws in a target it knocks out", "[map][gigantoad][movement][gigantoad-draw-in]")
{
    GigantoadMovementFixture fixture;
    auto*                    player  = fixture.runtime.Sessions().GetSession(0x100U);
    player->character->parameters.hp = 1U;
    const auto result                = fixture.runtime.TickMobAt(fixture.mobId, 1000U);
    REQUIRE(result.Succeeded());
    REQUIRE(player->character->parameters.hp == 0U);
    CHECK(player->character->position.x == Catch::Approx(0.5));
}

TEST_CASE("Sticky Tongue rechecks immunity after preparation and before movement", "[map][gigantoad][movement][gigantoad-draw-in]")
{
    GigantoadMovementFixture fixture;
    fixture.lua.immunityDuringPublication = true;
    const auto result                     = fixture.runtime.TickMobAt(fixture.mobId, 1000U);
    REQUIRE(result.Succeeded());
    REQUIRE(fixture.runtime.Sessions().GetSession(0x100U)->character->position.x == Catch::Approx(10.0));
    REQUIRE(TargetDrawInPackets(result.clientSends) == 0U);
    REQUIRE_FALSE(fixture.runtime.Mobs().Get(fixture.mobId)->activeSkillRequest.has_value());
}

TEST_CASE("Vulcan Burst leaves the server target where the client pushes it", "[map][movement][gigantoad-draw-in]")
{
    using namespace bahamut::map;
    GigantoadMovementFixture fixture;
    BattleCommandSpec        spec;
    spec.commandType   = BattleCommandType::WeaponSkill;
    spec.scriptName    = "actions/mobskills/gigantoad";
    spec.recastSeconds = 3U;
    spec.range         = 20U;
    spec.rangeHeight   = 10U;
    REQUIRE(fixture.runtime.BattleCommands().Register(23362U, spec));
    fixture.runtime.Mobs().GetOrCreate(fixture.mobId).activeSkillRequest->commandId = 23362U;
    const auto result                                                               = fixture.runtime.TickMobAt(fixture.mobId, 1000U);
    REQUIRE(result.Succeeded());
    // Effect code 15 is ten yalms directly away from the source.
    CHECK(fixture.runtime.Sessions().GetSession(0x100U)->character->position.x == Catch::Approx(20.0));
    CHECK(TargetDrawInPackets(result.clientSends) == 0U);
}
