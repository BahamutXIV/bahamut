#include "harness/test_lua_bindings.h"

#include "harness/behest_harness.h"

#include "framework/test_settings.h"
#include "harness/test_application.h"
#include "harness/test_player.h"

#include "environment/eorzea_time.h"
#include "environment/zone_weather.h"
#include "lua/name_lookup_key.h"
#include "map_settings.h"
#include "zone/seamless_boundaries.h"

#include <luajit.h>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace bahamut::test
{
namespace
{

int CallTestBinding(lua_State* state, lua_CFunction function)
{
    try
    {
        return function(state);
    }
    catch (const std::exception& error)
    {
        lua_pushstring(state, error.what());
    }
    return lua_error(state);
}

std::vector<std::uint8_t> ReadLuaByteArray(sol::optional<sol::table> table)
{
    std::vector<std::uint8_t> bytes;
    if (!table.has_value())
    {
        return bytes;
    }

    const std::size_t length = table->size();
    bytes.reserve(length);
    for (std::size_t index = 1; index <= length; ++index)
    {
        sol::optional<std::uint32_t> value = table->get<sol::optional<std::uint32_t>>(index);
        if (!value.has_value())
        {
            break;
        }
        bytes.push_back(static_cast<std::uint8_t>(*value & 0xFFu));
    }
    return bytes;
}

} // namespace

void RegisterTestBindings(sol::state& lua, SettingsScopeManager& settingsScopes)
{
    // LuaJIT otherwise replaces native exception messages with "C++ exception".
    lua_pushlightuserdata(lua.lua_state(), reinterpret_cast<void*>(&CallTestBinding));
    luaJIT_setmode(lua.lua_state(), -1, LUAJIT_MODE_WRAPCFUNC | LUAJIT_MODE_ON);
    lua_pop(lua.lua_state(), 1);

    sol::table root     = lua["bahamut"].get_or_create<sol::table>();
    sol::table testRoot = root["test"].get_or_create<sol::table>();

    root.set_function(
        "nameKey",
        [](const std::string& name)
        {
            return bahamut::lua::NameLookupKey(name);
        });

    testRoot.set_function(
        "getSetting",
        [&settingsScopes](const std::string& key)
        {
            return settingsScopes.GetSetting(key);
        });
    testRoot.set_function(
        "setSetting",
        [&settingsScopes](const std::string& key, const sol::object& value)
        {
            settingsScopes.SetSetting(key, value);
        });
    testRoot.set_function(
        "withAllSaintsWakeMode",
        [&lua, &settingsScopes](const std::string& mode, sol::protected_function body)
        {
            auto scope = settingsScopes.BeginScope();
            settingsScopes.SetSetting("main.ALL_SAINTS_WAKE", sol::make_object(lua, mode));
            struct RestoreMapSettings
            {
                bahamut::map::MapSettings previous = bahamut::map::ActiveMapSettings();
                ~RestoreMapSettings()
                {
                    bahamut::map::SetActiveMapSettings(previous);
                }
            } restore;
            auto settings          = restore.previous;
            settings.allSaintsWake = bahamut::map::LoadAllSaintsWakeModeFromProcessSettings();
            bahamut::map::SetActiveMapSettings(settings);
            sol::protected_function_result result = body();
            if (!result.valid())
            {
                sol::error error = result;
                throw error;
            }
        });

    lua.new_usertype<ClientSendView>(
        "BahamutTestClientSendView",
        sol::no_constructor,
        "opcode",
        sol::readonly(&ClientSendView::opcode),
        "sourceId",
        sol::readonly(&ClientSendView::sourceId),
        "targetId",
        sol::readonly(&ClientSendView::targetId),
        "payload",
        sol::readonly(&ClientSendView::payload));

    lua.new_usertype<EventCallResult>(
        "BahamutTestEventCallResult",
        sol::no_constructor,
        "succeeded",
        sol::readonly(&EventCallResult::succeeded),
        "errorName",
        sol::readonly(&EventCallResult::errorName),
        "clientSends",
        sol::readonly(&EventCallResult::clientSends),
        "zoneInClientSends",
        sol::readonly(&EventCallResult::zoneInClientSends));

    lua.new_usertype<LoginResult>(
        "BahamutTestLoginResult",
        sol::no_constructor,
        "succeeded",
        sol::readonly(&LoginResult::succeeded),
        "errorName",
        sol::readonly(&LoginResult::errorName),
        "bytesRead",
        sol::readonly(&LoginResult::bytesRead),
        "zoneInClientSends",
        sol::readonly(&LoginResult::zoneInClientSends));

    lua.new_usertype<TestPlayer>(
        "BahamutTestPlayer",
        sol::no_constructor,
        "sessionId",
        sol::property(&TestPlayer::SessionId),
        "hp",
        sol::property(&TestPlayer::Hp),
        "hpMax",
        sol::property(&TestPlayer::HpMax),
        "mp",
        sol::property(&TestPlayer::Mp),
        "speedMultiplier",
        sol::property(&TestPlayer::SpeedMultiplier),
        "lifeState",
        sol::property(&TestPlayer::LifeState),
        "deathTimerMs",
        sol::property(&TestPlayer::DeathTimerMs),
        "login",
        [](TestPlayer& player)
        {
            return player.Login();
        },
        "sendChat",
        sol::overload(
            [](TestPlayer& player, const std::string& message)
            {
                return player.SendChat(message);
            },
            [](TestPlayer& player, const std::string& message, const std::string& trailingPadding)
            {
                return player.SendChat(message, trailingPadding);
            }),
        "hasQuest",
        &TestPlayer::HasQuest,
        "questPhase",
        &TestPlayer::QuestPhase,
        "questFlag",
        &TestPlayer::QuestFlag,
        "questCounter",
        &TestPlayer::QuestCounter,
        "questEnpcFlag",
        [](const TestPlayer& self, std::uint32_t questId, std::uint32_t actorClassId, sol::optional<std::string> uniqueId)
        {
            return self.QuestEnpcFlag(questId, actorClassId, uniqueId.value_or(std::string{}));
        },
        "currentZoneId",
        &TestPlayer::CurrentZoneId,
        "gotoZone",
        sol::overload(
            [](TestPlayer& player, std::uint32_t zoneId)
            {
                return player.GotoZone(zoneId);
            },
            [](TestPlayer& player, std::uint32_t zoneId, double x, double y, double z)
            {
                return player.GotoZone(zoneId, x, y, z);
            }),
        "completeZoneIn",
        &TestPlayer::CompleteZoneIn,
        "currentPrivateAreaType",
        &TestPlayer::CurrentPrivateAreaType,
        "currentPrivateAreaName",
        &TestPlayer::CurrentPrivateAreaName,
        "startEvent",
        [](TestPlayer&                  self,
           std::uint32_t                triggerActorId,
           const std::string&           eventName,
           std::uint8_t                 eventType,
           sol::optional<std::uint32_t> ownerActorId,
           sol::optional<sol::table>    luaParams)
        {
            return self.StartEvent(triggerActorId, eventName, eventType, ownerActorId.value_or(0u), ReadLuaByteArray(luaParams));
        },
        "seedStreamedActor",
        &TestPlayer::SeedStreamedActor,
        "updateEvent",
        [](TestPlayer&                  self,
           sol::optional<std::uint32_t> triggerActorId,
           sol::optional<std::uint8_t>  eventType,
           sol::optional<sol::table>    luaParams)
        {
            std::optional<std::uint8_t> type;
            if (eventType.has_value())
            {
                type = *eventType;
            }
            return self.UpdateEvent(triggerActorId.value_or(0u), type, ReadLuaByteArray(luaParams));
        },
        "kickEvent",
        [](TestPlayer&               self,
           std::uint32_t             ownerActorId,
           const std::string&        eventName,
           std::uint8_t              eventType,
           sol::optional<sol::table> luaParams)
        {
            return self.KickEvent(ownerActorId, eventName, eventType, ReadLuaByteArray(luaParams));
        },
        "runEventFunction",
        [](TestPlayer&               self,
           const std::string&        functionName,
           sol::optional<sol::table> luaParams)
        {
            return self.RunCurrentEventFunction(functionName,
                                                ReadLuaByteArray(luaParams));
        },
        "addStatusEffect",
        &TestPlayer::AddStatusEffect,
        "advanceStatusEffectTick",
        &TestPlayer::AdvanceStatusEffectTick,
        "engage",
        &TestPlayer::Engage,
        "disengage",
        &TestPlayer::Disengage,
        "advanceActionTick",
        &TestPlayer::AdvanceActionTick,
        "seedDirector",
        &TestPlayer::SeedDirector,
        "findDirector",
        &TestPlayer::FindDirector,
        "seedContentArea",
        [](TestPlayer&                self,
           std::uint32_t              directorActorId,
           sol::optional<std::string> areaName)
        {
            return self.SeedContentArea(directorActorId,
                                        areaName.value_or(std::string{}));
        },
        "driveSignal",
        &TestPlayer::DriveSignal,
        "advanceTime",
        &TestPlayer::AdvanceEventTime,
        "addTp",
        &TestPlayer::AddTp,
        "coroutineWaitSignal",
        &TestPlayer::CoroutineWaitSignal,
        "tickEventCoroutines",
        &TestPlayer::TickEventCoroutines,
        "tickContentUpdate",
        &TestPlayer::TickContentUpdate,
        "hasPendingSessionSends",
        &TestPlayer::HasPendingSessionSends,
        "drainPendingSessionSends",
        &TestPlayer::DrainPendingSessionSends,
        "coroutineWaitTime",
        &TestPlayer::CoroutineWaitTime,
        "advanceWorldTick",
        &TestPlayer::AdvanceWorldTick,
        "advancePlayerKOTick",
        &TestPlayer::AdvancePlayerKOTick,
        "revive",
        &TestPlayer::Revive,
        "knockOut",
        &TestPlayer::KnockOut,
        "seedHomePoint",
        &TestPlayer::SeedHomePoint,
        "installRegionWeatherPools",
        [](TestPlayer& self, sol::table pools)
        {
            std::vector<std::pair<std::uint16_t, std::vector<std::uint16_t>>> entries;
            for (auto& kv : pools)
            {
                sol::table                 entry    = kv.second.as<sol::table>();
                std::uint16_t              regionId = entry.get_or("regionId", static_cast<std::uint16_t>(0));
                std::vector<std::uint16_t> weatherIds;
                sol::table                 ids = entry.get<sol::table>("weatherIds");
                for (std::size_t i = 1U; i <= ids.size(); ++i)
                {
                    weatherIds.push_back(static_cast<std::uint16_t>(ids.get<int>(i)));
                }
                entries.emplace_back(regionId, std::move(weatherIds));
            }
            self.InstallRegionWeatherPools(entries);
        },
        "setHP",
        &TestPlayer::SetHp,
        "tp",
        sol::property(&TestPlayer::Tp),
        "setTp",
        &TestPlayer::SetTp,
        "seedCurrentTarget",
        &TestPlayer::SeedCurrentTarget,
        "seedCharVar",
        &TestPlayer::SeedCharVar,
        "getCharVar",
        &TestPlayer::GetCharVar,
        "itemCount",
        &TestPlayer::ItemCount,
        "getSNpcSkin",
        &TestPlayer::GetSNpcSkin,
        "getSNpcPersonality",
        &TestPlayer::GetSNpcPersonality,
        "getSNpcNickname",
        &TestPlayer::GetSNpcNickname,
        "seedLocalVar",
        &TestPlayer::SeedLocalVar,
        "setContentGroupId",
        &TestPlayer::SetContentGroupId,
        "seedCurrentEvent",
        &TestPlayer::SeedCurrentEvent,
        "registerBattleCommand",
        sol::overload(
            [](TestPlayer& player, std::uint32_t commandId, std::uint8_t commandType, const std::string& scriptName)
            {
                player.RegisterBattleCommand(commandId, commandType, scriptName);
            },
            [](TestPlayer& player, std::uint32_t commandId, std::uint8_t commandType, const std::string& scriptName, std::uint16_t basePotency, std::uint16_t mainTarget)
            {
                player.RegisterBattleCommand(commandId, commandType, scriptName, basePotency, mainTarget);
            }),
        "castBattleCommand",
        &TestPlayer::CastBattleCommand);

    lua.new_usertype<TestApplication>(
        "BahamutTestApplication",
        sol::no_constructor,
        "reset",
        &TestApplication::Reset,
        "useScriptsRoot",
        &TestApplication::UseScriptsRoot,
        "reseedRandomForTesting",
        &TestApplication::ReseedRandomForTesting,
        "setAllSaintsWakeClock",
        [](TestApplication& self, std::uint64_t unixMillis, int month, int day)
        {
            self.SetAllSaintsWakeClock({ unixMillis, month, day });
        },
        "setAllSaintsWakeDraws",
        [](TestApplication& self, sol::optional<sol::table> luaDraws)
        {
            if (!luaDraws)
            {
                self.Runtime().SetAllSaintsWakeRandom({});
                return;
            }
            // Queued draws are consumed in order; an exhausted queue draws 0.
            auto draws = std::make_shared<std::vector<std::uint32_t>>();
            for (std::size_t index = 1; index <= luaDraws->size(); ++index)
            {
                draws->push_back(luaDraws->get<std::uint32_t>(index));
            }
            std::reverse(draws->begin(), draws->end());
            self.Runtime().SetAllSaintsWakeRandom([draws](const std::uint32_t)
                                                  {
                                                      if (draws->empty())
                                                      {
                                                          return std::uint32_t{ 0 };
                                                      }
                                                      const auto draw = draws->back();
                                                      draws->pop_back();
                                                      return draw;
                                                  });
        },
        "tickWorld",
        &TestApplication::TickWorld,
        "setNormalZoneWeather",
        [](TestApplication& self, std::uint32_t zoneId, std::uint16_t weatherId)
        {
            self.Runtime().SetNormalZoneWeather(zoneId, weatherId);
        },
        "auditGmCmdThreshold",
        &TestApplication::AuditGmCmdThreshold,
        "setAuditGmCmdThreshold",
        &TestApplication::SetAuditGmCmdThreshold,
        "auditGmInsertCount",
        &TestApplication::AuditGmInsertCount,
        "auditGmInsertGmName",
        &TestApplication::AuditGmInsertGmName,
        "auditGmInsertCommand",
        &TestApplication::AuditGmInsertCommand,
        "auditGmInsertFullString",
        &TestApplication::AuditGmInsertFullString,
        "scriptActorId",
        [](TestApplication&,
           std::uint32_t                zoneId,
           const std::string&           uniqueId,
           sol::optional<std::string>   privateAreaName,
           sol::optional<std::uint32_t> privateAreaLevel)
        {
            return ProductionScriptActorId(
                zoneId, uniqueId, privateAreaName.value_or(std::string()), privateAreaLevel.value_or(0U));
        },
        "actorSpawnCount",
        &TestApplication::ActorSpawnCount,
        "luaGlobalNumber",
        [&lua](TestApplication& self, const std::string& name) -> sol::object
        {
            std::optional<double> value = self.LuaGlobalNumber(name);
            if (!value.has_value())
            {
                return sol::lua_nil;
            }
            return sol::make_object(lua.lua_state(), *value);
        },
        "luaGlobalString",
        [&lua](TestApplication& self, const std::string& name) -> sol::object
        {
            std::optional<std::string> value = self.LuaGlobalString(name);
            if (!value.has_value())
            {
                return sol::lua_nil;
            }
            return sol::make_object(lua.lua_state(), *value);
        },
        "newPlayer",
        [](TestApplication& self, sol::object specObj)
        {
            PlayerSpec spec;
            bool positionGiven = false;
            if (specObj.is<std::uint32_t>())
            {
                spec.sessionId = specObj.as<std::uint32_t>();
            }
            else if (specObj.is<sol::table>())
            {
                sol::table t           = specObj.as<sol::table>();
                spec.sessionId         = t.get_or("sessionId", spec.sessionId);
                spec.zoneId            = t.get_or("zoneId", spec.zoneId);
                positionGiven          = t["x"].valid() || t["y"].valid() || t["z"].valid();
                spec.position.x        = t.get_or("x", spec.position.x);
                spec.position.y        = t.get_or("y", spec.position.y);
                spec.position.z        = t.get_or("z", spec.position.z);
                spec.position.rotation = t.get_or("rotation", spec.position.rotation);
                spec.name              = t.get_or("name", spec.name);
                spec.mainSkill         = static_cast<std::uint8_t>(t.get_or(
                    "mainSkill", static_cast<std::uint32_t>(spec.mainSkill)));
                sol::optional<std::uint32_t> mainSkillLevel =
                    t.get<sol::optional<std::uint32_t>>("level");
                if (mainSkillLevel.has_value())
                {
                    spec.mainSkillLevel = static_cast<std::uint16_t>(*mainSkillLevel);
                }
                spec.gmLevel = static_cast<std::uint16_t>(t.get_or(
                    "gmLevel", static_cast<std::uint32_t>(spec.gmLevel)));
                spec.mp      = static_cast<std::uint16_t>(t.get_or(
                    "mp", static_cast<std::uint32_t>(spec.mp)));
                spec.mpMax   = static_cast<std::uint16_t>(t.get_or(
                    "mpMax", static_cast<std::uint32_t>(spec.mpMax)));
                sol::optional<std::string> privateArea =
                    t.get<sol::optional<std::string>>("privateArea");
                if (privateArea.has_value() && !privateArea->empty())
                {
                    spec.currentPrivateArea = *privateArea;
                    spec.currentPrivateAreaType =
                        t.get_or("privateAreaType", spec.currentPrivateAreaType);
                }
                sol::optional<sol::table> quests =
                    t.get<sol::optional<sol::table>>("quests");
                if (quests.has_value())
                {
                    for (std::size_t i = 1U; i <= quests->size(); ++i)
                    {
                        sol::table    q = quests->get<sol::table>(i);
                        TestQuestSpec questSpec;
                        questSpec.questId      = q.get_or("id", 0u);
                        questSpec.currentPhase = q.get_or("phase", 0u);
                        questSpec.questFlags   = q.get_or("flags", 0u);
                        sol::optional<sol::table> counters =
                            q.get<sol::optional<sol::table>>("counters");
                        if (counters.has_value())
                        {
                            const std::size_t count = std::min<std::size_t>(
                                counters->size(), questSpec.counters.size());
                            for (std::size_t c = 0U; c < count; ++c)
                            {
                                questSpec.counters[c] =
                                    static_cast<std::uint16_t>(
                                        counters->get<std::uint32_t>(c + 1U));
                            }
                        }
                        spec.quests.push_back(questSpec);
                    }
                }
                sol::optional<sol::table> completed =
                    t.get<sol::optional<sol::table>>("completed");
                if (completed.has_value())
                {
                    for (std::size_t i = 1U; i <= completed->size(); ++i)
                    {
                        spec.completedQuests.push_back(completed->get<std::uint32_t>(i));
                    }
                }
                sol::optional<sol::table> regionalGuildleves =
                    t.get<sol::optional<sol::table>>("regionalGuildleves");
                if (regionalGuildleves.has_value())
                {
                    for (std::size_t i = 1U; i <= regionalGuildleves->size(); ++i)
                    {
                        sol::table guildleve =
                            regionalGuildleves->get<sol::table>(i);
                        TestRegionalGuildleveSpec guildleveSpec;
                        guildleveSpec.slot = static_cast<std::uint16_t>(
                            guildleve.get_or("slot", 0U));
                        guildleveSpec.guildleveId = static_cast<std::uint16_t>(
                            guildleve.get_or("id", 0U));
                        if (auto aims = guildleve.get<sol::optional<sol::table>>("aims"); aims.has_value())
                        {
                            for (std::size_t index = 0; index < guildleveSpec.aimTargets.size(); ++index)
                            {
                                guildleveSpec.aimTargets[index] = aims->get_or(index + 1, std::uint8_t{ 0 });
                            }
                        }
                        spec.regionalGuildleves.push_back(guildleveSpec);
                    }
                }
            }
            // Login moves a seam-box position to the neighbour zone; park the default origin off the seams.
            if (!positionGiven && !spec.currentPrivateArea.has_value())
            {
                static const std::optional<bahamut::map::SeamlessBoundaryRegistry> seams = []
                {
                    auto rows = bahamut::map::QuerySeamlessBoundaries().GetSeamlessBoundaries();
                    return rows.Succeeded() ? bahamut::map::BuildSeamlessBoundaryRegistry(rows.boundaries).registry
                                            : std::nullopt;
                }();
                const bahamut::map::ZoneDefinition* zone = self.Runtime().Zones().GetZone(spec.zoneId);
                if (seams.has_value() && zone != nullptr &&
                    seams->ResolveOwningZone(zone->regionId, spec.zoneId, spec.position.x, spec.position.z, spec.position.y).has_value())
                {
                    spec.position = { 5000.0, 0.0, 5000.0, 0.0 };
                }
            }
            const std::uint32_t sessionId = spec.sessionId;
            self.RegisterPlayer(spec);
            return std::make_unique<TestPlayer>(self, sessionId);
        },
        "registerMob",
        [](TestApplication& self, sol::table mobSpec)
        {
            MobSpec spec;
            spec.actorId = mobSpec.get_or("actorId", 0U);
            spec.classId = mobSpec.get_or("classId", 0U);
            spec.zoneId  = mobSpec.get_or("zoneId", spec.zoneId);
            const sol::optional<std::uint32_t> allegiance =
                mobSpec.get<sol::optional<std::uint32_t>>("allegiance");
            if (allegiance.has_value())
            {
                spec.allegiance = *allegiance;
            }
            spec.homePosition.x        = mobSpec.get_or("homeX", 0.0);
            spec.homePosition.y        = mobSpec.get_or("homeY", 0.0);
            spec.homePosition.z        = mobSpec.get_or("homeZ", 0.0);
            spec.homePosition.rotation = mobSpec.get_or("homeRotation", 0.0);
            spec.roamRadius            = mobSpec.get_or("roamRadius", 0.0);
            spec.combatDelayMs         = mobSpec.get_or("combatDelayMs", 0ULL);
            spec.hp                    = mobSpec.get_or("hp", 0U);
            spec.hpMax                 = mobSpec.get_or("hpMax", 0U);
            self.RegisterMob(spec);
        },
        "registerScriptActor",
        [](TestApplication& self, sol::table spec)
        {
            ScriptActorSpec scriptActorSpec;
            scriptActorSpec.actorClassId      = spec.get_or("actorClassId", 0U);
            scriptActorSpec.uniqueId          = spec.get_or("uniqueId", std::string());
            scriptActorSpec.zoneId            = spec.get_or("zoneId", scriptActorSpec.zoneId);
            scriptActorSpec.position.x        = spec.get_or("x", 0.0);
            scriptActorSpec.position.y        = spec.get_or("y", 0.0);
            scriptActorSpec.position.z        = spec.get_or("z", 0.0);
            scriptActorSpec.position.rotation = spec.get_or("rotation", 0.0);
            self.RegisterScriptActor(scriptActorSpec);
        },
        "advanceMobTick",
        &TestApplication::AdvanceMobTick,
        "advanceMobTickAt",
        &TestApplication::AdvanceMobTickAt,
        "damageMob",
        &TestApplication::DamageMob,
        "mobPosition",
        [&lua](TestApplication& self, std::uint32_t actorId)
        {
            std::optional<bahamut::map::CharacterPosition> position =
                self.GetMobPosition(actorId);
            if (!position.has_value())
            {
                return sol::object(sol::lua_nil);
            }
            sol::table out  = lua.create_table();
            out["x"]        = position->x;
            out["y"]        = position->y;
            out["z"]        = position->z;
            out["rotation"] = position->rotation;
            return sol::object(out);
        },
        "mobAIState",
        [](TestApplication& self, std::uint32_t actorId)
        {
            std::optional<bahamut::map::MobAIState> aiState =
                self.GetMobAIState(actorId);
            if (!aiState.has_value())
            {
                return std::string("");
            }
            switch (*aiState)
            {
                case bahamut::map::MobAIState::Idle:
                    return std::string("Idle");
                case bahamut::map::MobAIState::Roam:
                    return std::string("Roam");
                case bahamut::map::MobAIState::Returning:
                    return std::string("Returning");
                case bahamut::map::MobAIState::Aggro:
                    return std::string("Aggro");
                case bahamut::map::MobAIState::Engaged:
                    return std::string("Engaged");
                case bahamut::map::MobAIState::Dead:
                    return std::string("Dead");
            }
            return std::string("");
        },
        "mobTarget",
        [](TestApplication& self, std::uint32_t actorId)
        {
            return self.GetMobTarget(actorId).value_or(0U);
        });

    lua.new_usertype<map::BehestVisit>(
        "BahamutTestBehestVisit",
        sol::no_constructor,
        "cycle",
        &map::BehestVisit::cycle,
        "eligible",
        &map::BehestVisit::eligible,
        "registered",
        &map::BehestVisit::registered,
        "reward",
        &map::BehestVisit::reward,
        "participants",
        &map::BehestVisit::participants,
        "placeNameId",
        &map::BehestVisit::placeNameId,
        "recommendedLevel",
        &map::BehestVisit::recommendedLevel,
        "valid",
        &map::BehestVisit::valid,
        "phase",
        sol::property([](const map::BehestVisit& visit)
                      {
                          return static_cast<int>(visit.phase);
                      }));
    lua.new_usertype<BehestHarness>(
        "BahamutTestBehest",
        sol::no_constructor,
        "visit",
        [](BehestHarness& fixture, std::uint32_t id)
        {
            return fixture.Visit(id);
        },
        "join",
        [](BehestHarness& fixture, std::uint32_t id)
        {
            return fixture.Join(id);
        },
        "leave",
        [](BehestHarness& fixture, std::uint32_t id)
        {
            return fixture.Leave(id);
        },
        "claim",
        [](BehestHarness& fixture, std::uint32_t id)
        {
            return fixture.Claim(id);
        },
        "tick",
        &BehestHarness::Tick,
        "defeatWave",
        &BehestHarness::DefeatWave,
        "assist",
        &BehestHarness::Assist,
        "depart",
        &BehestHarness::Depart,
        "knockOut",
        &BehestHarness::KnockOut,
        "addPlayer",
        &BehestHarness::AddPlayer,
        "talk",
        &BehestHarness::Talk,
        "warpPoint",
        &BehestHarness::WarpPoint,
        "talkTo",
        &BehestHarness::TalkTo,
        "setLevel",
        &BehestHarness::SetLevel,
        "reply",
        &BehestHarness::Reply,
        "replyBoolean",
        &BehestHarness::ReplyBoolean,
        "drain",
        &BehestHarness::Drain,
        "finish",
        &BehestHarness::End,
        "setCompanyTimer",
        &BehestHarness::SetCompanyTimer,
        "gil",
        &BehestHarness::Gil,
        "experience",
        &BehestHarness::Experience,
        "areas",
        &BehestHarness::Areas);
    testRoot.set_function("newBehest", []()
                          {
                              return std::make_unique<BehestHarness>();
                          });

    testRoot.set_function("newApplication", [staticData = ProductionMapStaticData()]()
                          {
                              return std::make_unique<TestApplication>(staticData);
                          });

    testRoot.set_function("findActorId", [](std::uint32_t zoneId, const std::string& uniqueId) -> sol::optional<std::uint32_t>
                          {
                              for (const auto& actor : ProductionActorSpawnDefinitions(zoneId))
                              {
                                  if (actor.uniqueId == uniqueId)
                                  {
                                      return actor.actorId;
                                  }
                              }
                              return sol::nullopt;
                          });

    root.set_function("toEorzeaTime", [&lua](std::uint64_t realUnixMs)
                      {
                          const bahamut::map::EorzeaTime time = bahamut::map::ToEorzeaTime(realUnixMs);
                          sol::table                     out  = lua.create_table();
                          out["hour"]                         = static_cast<std::uint32_t>(time.hour);
                          out["minute"]                       = static_cast<std::uint32_t>(time.minute);
                          out["second"]                       = static_cast<std::uint32_t>(time.second);
                          return out;
                      });

    root.set_function("eorzeanWeatherBlockIndex", [](std::uint64_t realUnixMs)
                      {
                          return bahamut::map::EorzeanWeatherBlockIndex(realUnixMs);
                      });

    root.set_function("eorzeanWeatherTarget", [](std::int64_t blockIndex)
                      {
                          return static_cast<std::uint32_t>(bahamut::map::EorzeanWeatherTarget(blockIndex));
                      });

    root.set_function("pickWeatherForPool", [](std::uint32_t target, sol::table pool)
                      {
                          std::vector<std::uint16_t> weatherIds;
                          weatherIds.reserve(pool.size());
                          for (std::size_t i = 1U; i <= pool.size(); ++i)
                          {
                              weatherIds.push_back(static_cast<std::uint16_t>(pool.get<int>(i)));
                          }
                          return bahamut::map::PickWeatherForRegion(
                              static_cast<std::uint8_t>(target & 0xFFu),
                              std::span<const std::uint16_t>(weatherIds));
                      });
}

} // namespace bahamut::test
