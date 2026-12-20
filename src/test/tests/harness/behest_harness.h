#pragma once

#include "actor/script/script_actors.h"
#include "fixtures/map_engine_test_access.h"
#include "harness/test_application.h"
#include "harness/test_player.h"
#include "lua/lua_host.h"
#include "protocol/game/support/lua_params.h"

#include <sol/sol.hpp>

#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>

namespace bahamut::test
{

class BehestHarness
{
public:
    BehestHarness()
    : app(ProductionMapStaticData())
    {
        app.Runtime().SetBehestClock([this]
                                     {
                                         return now;
                                     });
        map::QueryScriptActors query;
        const auto             actors = query.GetScriptActors();
        if (!actors.Succeeded())
        {
            throw std::runtime_error("behest script actor query failed");
        }
        // Event dispatch and native admission must resolve the same actor ID.
        const auto built = map::BuildScriptActorLookup(actors.spawns, app.Runtime().Zones());
        if (!built.Succeeded())
        {
            throw std::runtime_error("behest warden lookup failed");
        }
        lookup            = built.lookup;
        const auto warden = std::find_if(lookup.Entries().begin(), lookup.Entries().end(), [](const auto& entry)
                                         {
                                             return entry.spawn.actorClassId == 1500013 && entry.spawn.privateAreaName.empty();
                                         });
        if (warden == lookup.Entries().end())
        {
            throw std::runtime_error("behest production warden missing");
        }
        wardenId = warden->actorId;
        app.Runtime().SetRetainerRuntime(lookup);

        map::AmbientMobSpawn spawn;
        spawn.spawn              = ProductionActorSpawnDefinitions(166).front();
        spawn.spawn.actorClassId = 2205702;
        spawn.bnpcId             = 950;
        spawn.spawn.actorId      = map::MakeNpcActorId(warden->spawn.zoneId, map::kAmbientMobActorNumberBase + 1);
        spawn.spawn.actorNumber  = map::kAmbientMobActorNumberBase + 1;
        spawn.spawn.zoneId       = warden->spawn.zoneId;
        spawn.spawn.position     = warden->spawn.position;
        spawn.spawn.privateAreaName.clear();
        spawn.spawn.privateAreaLevel = 0;
        spawn.spawn.battleKind       = map::ScriptActorBattleKind::HostileBattleNpc;
        spawn.poolOverrides.hp       = 100;
        spawn.level                  = 1;
        spawn.maxLevel               = 1;
        app.Runtime().SetAmbientMobSpawns({ spawn });
        map::AetheryteSpawnRegistry returns;
        returns.Install({ 1280002, warden->spawn.zoneId, { 10, 0, 0, 0 } });
        app.Runtime().SetAetheryteSpawns(std::move(returns));
        // One objective of three targets over two stage areas at the warden.
        // They come in waves of two, then one.
        const auto& at = warden->spawn.position;
        RunLua("bahamut.behests.sites[1500013] = { origin = { x = " + std::to_string(at.x) + ", y = " + std::to_string(at.y) +
               ", z = " + std::to_string(at.z) + " }, pools = { { min = 1, max = 1, objectives = { { classId = 2205702, min = 3, max = 3, cost = 1 } } } }," +
               " circles = { { x = " + std::to_string(at.x) + ", y = " + std::to_string(at.y) + ", z = " + std::to_string(at.z) +
               ", points = { { " + std::to_string(at.x + 2) + ", " + std::to_string(at.y) + ", " + std::to_string(at.z) + " }, { " +
               std::to_string(at.x - 2) + ", " + std::to_string(at.y) + ", " + std::to_string(at.z) + " } } }," +
               " { x = " + std::to_string(at.x + 40) + ", y = " + std::to_string(at.y) + ", z = " + std::to_string(at.z) +
               ", points = { { " + std::to_string(at.x + 40) + ", " + std::to_string(at.y) + ", " + std::to_string(at.z) + " } } } } }");
        AddPlayer(0x100);
    }

    // Runs Lua in the fixture's production host.
    void RunLua(const std::string& code)
    {
        auto* host = map::MapEngineTestAccess::LuaHost(app.EngineForTest());
        if (host == nullptr)
        {
            throw std::runtime_error("behest Lua host missing");
        }
        sol::state_view state(host->RawState());
        if (!state.safe_script(code, sol::script_pass_on_error).valid())
        {
            throw std::runtime_error("behest Lua failed: " + code);
        }
    }

    void AddPlayer(std::uint32_t id)
    {
        PlayerSpec spec;
        spec.sessionId = id;
        spec.zoneId    = lookup.FindByActorId(wardenId)->spawn.zoneId;
        spec.position  = lookup.FindByActorId(wardenId)->spawn.position;
        spec.mainSkill = static_cast<std::uint8_t>(bahamut::ClassId::Gla);
        // The Bearded Rock floor: four under the full-party cap of level 5 plus nine.
        spec.mainSkillLevel = 10;
        app.RegisterPlayer(spec);
        TestPlayer player(app, id);
        if (!player.Login().succeeded || !player.CompleteZoneIn().succeeded)
        {
            throw std::runtime_error("behest player login failed");
        }
    }

    map::BehestVisit Visit(std::uint32_t id = 0x100)
    {
        return app.Runtime().VisitBehest(id, wardenId, now);
    }

    bool Join(std::uint32_t id = 0x100)
    {
        return app.Runtime().JoinBehest(id, wardenId, Visit(id).cycle, now);
    }

    bool Leave(std::uint32_t id = 0x100)
    {
        return app.Runtime().LeaveBehest(id, wardenId, Visit(id).cycle);
    }

    bool Claim(std::uint32_t id = 0x100)
    {
        return app.Runtime().ClaimBehestReward(id, wardenId, Visit(id).cycle, now, reward);
    }

    EventCallResult Talk()
    {
        TestPlayer player(app, 0x100);
        player.SeedStreamedActor(wardenId);
        return player.StartEvent(wardenId, "talkDefault", 1);
    }

    // The completion warp point the host sees: a streamed actor in the runtime spawn number range.
    std::uint32_t WarpPoint()
    {
        constexpr std::uint32_t kRuntimeActorNumberBase = 0x7F000U;
        constexpr std::uint32_t kNumberMask             = 0x7FFFFU;
        const auto*             session                 = app.Runtime().Sessions().GetSession(0x100);
        if (!session)
        {
            return 0;
        }
        for (const auto id : session->streamedActorIds)
        {
            if ((id & kNumberMask) >= kRuntimeActorNumberBase && !lookup.FindByActorId(id) && !app.Runtime().Mobs().Get(id))
            {
                return id;
            }
        }
        return 0;
    }

    EventCallResult TalkTo(std::uint32_t actorId)
    {
        return TestPlayer(app, 0x100).StartEvent(actorId, "talkDefault", 1);
    }

    void SetLevel(std::uint32_t id, std::uint16_t level)
    {
        app.Runtime().Sessions().GetSession(id)->character->parameters.mainSkillLevel = level;
    }

    EventCallResult Reply(std::int32_t choice)
    {
        std::vector<std::uint8_t> bytes;
        protocol::game::support::AppendLuaInt32(bytes, choice);
        protocol::game::support::AppendLuaEnd(bytes);
        return TestPlayer(app, 0x100).UpdateEvent(0, std::nullopt, bytes);
    }

    EventCallResult ReplyBoolean(bool choice)
    {
        std::vector<std::uint8_t> bytes;
        protocol::game::support::AppendLuaBoolean(bytes, choice);
        protocol::game::support::AppendLuaEnd(bytes);
        return TestPlayer(app, 0x100).UpdateEvent(0, std::nullopt, bytes);
    }

    EventCallResult Drain()
    {
        return TestPlayer(app, 0x100).DrainPendingSessionSends();
    }

    bool End(std::uint32_t choice)
    {
        return app.Runtime().EndBehest(0x100, wardenId, Visit().cycle, now, choice, reward).rewarded;
    }

    void SetCompanyTimer(std::uint32_t endpoint)
    {
        app.Runtime().Sessions().GetSession(0x100)->character->timers.values[static_cast<std::size_t>(map::CharacterTimerSlot::CompanyBehests)] = endpoint;
    }

    void Tick(std::uint64_t seconds)
    {
        now = seconds;
        app.Runtime().TickBehests(now);
    }

    void DefeatWave()
    {
        auto* owner = app.Runtime().Sessions().GetSession(0x100);
        if (!owner)
        {
            throw std::runtime_error("behest has no owner");
        }
        std::vector<std::uint32_t> targets;
        for (const auto& area : owner->contentAreas)
        {
            if (area.publicEvent)
            {
                for (const auto& actor : area.spawnedActors)
                {
                    if (!actor.isDefeated)
                    {
                        targets.push_back(actor.actorId);
                    }
                }
            }
        }
        for (const auto id : targets)
        {
            app.DamageMob(id, 0x100, 100000);
        }
        app.Runtime().TickBehests(now);
    }

    // Twenty damage from the participant to each live target. On the two-target first wave that is
    // 40, past the five-percent payout share for two entrants, 21 of 4 x 105 HP, and for four
    // entrants, 29 of 5 x 115 HP.
    void Assist(std::uint32_t id)
    {
        for (const auto target : Targets())
        {
            const auto* mob = app.Runtime().Mobs().Get(target);
            if (mob && mob->currentAIState != map::MobAIState::Dead)
            {
                app.DamageMob(target, id, 20);
            }
        }
    }

    void Depart(bool disconnect)
    {
        if (disconnect)
        {
            static_cast<void>(app.Runtime().ProcessSessionEnd({ 0x100, {} }));
        }
        else
        {
            auto* session                     = app.Runtime().Sessions().GetSession(0x100);
            session->character->currentZoneId = 132;
            app.Runtime().TickBehests(now);
        }
    }

    void KnockOut()
    {
        TestPlayer player(app, 0x100);
        if (!player.KnockOut().succeeded)
        {
            throw std::runtime_error("behest KO failed");
        }
        app.Runtime().TickBehests(now);
    }

    std::uint32_t Gil()
    {
        std::uint32_t gil     = 0;
        const auto*   session = app.Runtime().Sessions().GetSession(0x100);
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

    std::uint32_t Experience()
    {
        const auto* session = app.Runtime().Sessions().GetSession(0x100);
        return session->character->classExperience.GetExperienceForClassId(bahamut::ClassId::Gla).value_or(0);
    }

    std::size_t Areas()
    {
        const auto* owner = app.Runtime().Sessions().GetSession(0x100);
        return owner ? owner->contentAreas.size() : 0;
    }

    std::vector<std::uint32_t> Targets()
    {
        std::vector<std::uint32_t> result;
        const auto*                owner = app.Runtime().Sessions().GetSession(0x100);
        if (owner)
        {
            for (const auto& area : owner->contentAreas)
            {
                if (area.publicEvent)
                {
                    result.insert(result.end(), area.spawnedActorIds.begin(), area.spawnedActorIds.end());
                }
            }
        }
        return result;
    }

    // The amounts native-side calls grant; the warden script supplies its own from scripts/data/behests.lua.
    map::BehestReward      reward{ 100, 100 };
    map::ScriptActorLookup lookup;
    TestApplication        app;
    std::uint32_t          wardenId = 0;
    std::uint64_t          now      = 1800;
};

} // namespace bahamut::test
