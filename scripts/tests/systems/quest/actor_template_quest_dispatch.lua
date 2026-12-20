-----------------------------------
-- Spec: Actor Template Quest Dispatch
-----------------------------------

dofile('scripts/enum/item.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/actor_state.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/spawn.lua')
dofile('scripts/data/teleports.lua')
dofile('scripts/globals/teleports.lua')

describe('default actor-template quest dispatch', function()
    local oldDispatch
    local oldLocalGuildleve
    local oldCallClientFunction
    local oldGetStaticActor

    before_each(function()
        oldDispatch = bahamut.questDispatch
        oldLocalGuildleve = bahamut.guildleve
        oldCallClientFunction = callClientFunction
        oldGetStaticActor = _G.getStaticActor
    end)

    after_each(function()
        bahamut.questDispatch = oldDispatch
        bahamut.guildleve = oldLocalGuildleve
        callClientFunction = oldCallClientFunction
        _G.getStaticActor = oldGetStaticActor
    end)

    local function makePlayer()
        return
        {
            ended = 0,
            messages = {},
            endEvent = function(self) self.ended = self.ended + 1 end,
            getEventName = function() return 'talkDefault' end,
            getZoneId = function() return 175 end,
            changeState = function() end,
            quitGame = function() end,
            logout = function() end,
            sendMessage = function(self, _type, _sender, text)
                self.messages[#self.messages + 1] = text
            end,
        }
    end

    it('routes missing PopulaceStandard children through the template', function()
        local calls = {}
        bahamut.questDispatch =
        {
            applySpawnGraphic = function(_, _, name, clear)
                calls[#calls + 1] = { 'spawn', name, clear }
                return true
            end,
            tryRouteEvent = function(_, _, name)
                calls[#calls + 1] = { 'start', name }
                return true
            end,
        }
        local entity = dofile(
            'scripts/actor_templates/populace/PopulaceStandard.lua')
        local player = makePlayer()
        local npc = { actorName = 'TemplateNpc' }

        entity.onSpawn(player, npc)
        entity.onEventStarted(player, npc)
        assert(calls[1][1] == 'spawn' and calls[1][2] == 'TemplateNpc' and
            calls[1][3] == false and calls[2][1] == 'start' and
            calls[2][2] == 'TemplateNpc' and player.ended == 1,
            'PopulaceStandard must own marker and interaction fallback')
    end)

    it('closes silently with no zone default and no matching section', function()
        bahamut.questDispatch =
        {
            applySpawnGraphic = function() return false end,
            tryRouteEvent = function() return false end,
        }
        local entity = dofile(
            'scripts/actor_templates/populace/PopulaceStandard.lua')
        local player = makePlayer()
        local npc =
        {
            actorName = 'Man0u1_Popokkuli',
            getActorClassId = function() return 1001234 end,
        }

        entity.onEventStarted(player, npc)
        assert(player.ended == 1 and #player.messages == 0,
            'an unrouted template actor must close without a debug message')
    end)

    it('routes a guild shop quest line before opening the shop', function()
        local routed = true
        local calls = {}
        bahamut.questDispatch =
        {
            applySpawnGraphic = function(_, _, name, clear)
                calls[#calls + 1] = { 'spawn', name, clear }
                return true
            end,
            tryRouteEvent = function(_, _, name)
                calls[#calls + 1] = { 'start', name }
                return routed
            end,
        }
        callClientFunction = function(_player, fname)
            calls[#calls + 1] = { fname }
            return nil
        end
        local entity = dofile(
            'scripts/actor_templates/populace/shop/PopulaceGuildShop.lua')
        local player = makePlayer()
        local npc =
        {
            actorName = 'Frances',
            getActorClassId = function() return 1000466 end,
        }

        entity.onSpawn(player, npc)
        entity.onEventStarted(player, npc)
        assert(calls[1][1] == 'spawn' and calls[1][2] == 'Frances' and
            calls[1][3] == false and calls[2][1] == 'start' and
            calls[2][2] == 'Frances' and calls[3] == nil and player.ended == 1,
            'a routed guild shop quest must not enter the shop menu')

        routed = false
        entity.onEventStarted(player, npc)
        assert(calls[3][1] == 'start' and calls[4][1] == 'welcomeTalk',
            'an unmatched guild shop actor must retain its shop greeting')
    end)

    it('routes ObjectBed quests before preserving the bed fallback', function()
        local routed = true
        local calls = {}
        bahamut.questDispatch =
        {
            applySpawnGraphic = function(_, _, name, clear)
                calls[#calls + 1] = { 'spawn', name, clear }
                return true
            end,
            tryRouteEvent = function(_, _, name)
                calls[#calls + 1] = { 'start', name }
                return routed
            end,
            tryRouteEventFinish = function(_, _, name, eventName)
                calls[#calls + 1] = { 'finish', name, eventName }
            end,
        }
        callClientFunction = function()
            calls[#calls + 1] = { 'logout' }
            return 1
        end
        local entity = dofile('scripts/actor_templates/object/ObjectBed.lua')
        local player = makePlayer()
        local npc = { actorName = 'TemplateBed' }

        entity.onSpawn(player, npc)
        entity.onEventStarted(player, npc)
        assert(calls[1][1] == 'spawn' and calls[1][3] == false and
            calls[2][1] == 'start' and calls[3] == nil and player.ended == 1,
            'a routed bed quest must not enter the logout event')

        routed = false
        entity.onEventStarted(player, npc)
        assert(calls[3][1] == 'start' and calls[4][1] == 'logout',
            'an unmatched bed must retain ObjectBed behavior')
        entity.onEventUpdate(player, npc)
        assert(calls[5][1] == 'finish' and calls[5][2] == 'TemplateBed' and
            calls[5][3] == 'talkDefault',
            'ObjectBed must expose the peer completion route')
    end)

    it('moves a player through ObjectEventDoor\'s default route on every id', function()
        local oldGetWorldManager = _G.getWorldManager
        bahamut.questDispatch =
        {
            tryRouteEvent = function() return false end,
        }
        local entity = dofile('scripts/actor_templates/object/ObjectEventDoor.lua')

        local ULDAH_STREET = { zoneId = bahamut.zone.ULDAH, x = -216.52, y = 190, z = 30.5, rot = 2.32 }
        local GRIDANIA_ARCHWAY = { zoneId = bahamut.zone.GRIDANIA_206, x = -180, y = 22, z = -1408, rot = 1.5 }
        local SOLAR = { x = -126.2, y = 1.2, z = -160, rot = 1.6 }
        local OFFICE_HALL = { x = -142.75, y = 1, z = -160, rot = -1.6 }

        local EXPECTED_ROUTES =
        {
            Merchward_Exit_Door = { zone = ULDAH_STREET },
            Man206_Ws_Exit_Door = { zone = ULDAH_STREET },
            Man300_Pw_Exit_Door = { zone = GRIDANIA_ARCHWAY },
            Man300_Pw2_Exit_Door = { zone = GRIDANIA_ARCHWAY },
            Man300_Ws_Exit_Door = { zone = ULDAH_STREET },
            Merchward_Office_W_Door = { walk = SOLAR },
            Man206_Ws_Office_W_Door = { walk = SOLAR },
            Man300_Pw_Office_W_Door = { walk = SOLAR },
            Man300_Pw2_Office_W_Door = { walk = SOLAR },
            Man300_Ws_Office_W_Door = { walk = SOLAR },
            Merchward_Office_E_Door = { walk = OFFICE_HALL },
            Man206_Ws_Office_E_Door = { walk = OFFICE_HALL },
            Man300_Pw_Office_E_Door = { walk = OFFICE_HALL },
            Man300_Pw2_Office_E_Door = { walk = OFFICE_HALL },
            Man300_Ws_Office_E_Door = { walk = OFFICE_HALL },
        }

        for actorName, route in pairs(EXPECTED_ROUTES) do
            local calls = {}
            _G.getWorldManager = function()
                return
                {
                    changeZone = function(_self, _player, _unk, _idx, _spawnType, x, y, z, rot, zoneId)
                        calls[#calls + 1] = { 'changeZone', zoneId, x, y, z, rot }
                    end,
                    warpToPosition = function(_self, _player, x, y, z, rot)
                        calls[#calls + 1] = { 'warpToPosition', x, y, z, rot }
                    end,
                }
            end
            callClientFunction = function() return 1 end
            local player = makePlayer()
            local npc = { actorName = actorName }

            entity.onEventStarted(player, npc)

            assert(player.ended == 1,
                actorName .. ': a yes answer must end the event exactly once')
            assert(#calls == 1,
                actorName .. ': a yes answer must move the player exactly once')
            if route.zone ~= nil then
                assert(calls[1][1] == 'changeZone' and calls[1][2] == route.zone.zoneId and
                    calls[1][3] == route.zone.x and calls[1][4] == route.zone.y and
                    calls[1][5] == route.zone.z and calls[1][6] == route.zone.rot,
                    actorName .. ': expected changeZone to the routed zone')
            else
                assert(calls[1][1] == 'warpToPosition' and calls[1][2] == route.walk.x and
                    calls[1][3] == route.walk.y and calls[1][4] == route.walk.z and
                    calls[1][5] == route.walk.rot,
                    actorName .. ': expected warpToPosition to the routed point')
            end
        end

        local declineCalls = {}
        _G.getWorldManager = function()
            return
            {
                changeZone = function() declineCalls[#declineCalls + 1] = 'changeZone' end,
                warpToPosition = function() declineCalls[#declineCalls + 1] = 'warpToPosition' end,
            }
        end
        callClientFunction = function() return 0 end
        local declinePlayer = makePlayer()
        entity.onEventStarted(declinePlayer, { actorName = 'Merchward_Exit_Door' })
        assert(declinePlayer.ended == 1 and #declineCalls == 0,
            'a declined ask must end the event without moving the player')

        local unknownCalls = {}
        _G.getWorldManager = function()
            return
            {
                changeZone = function() unknownCalls[#unknownCalls + 1] = 'changeZone' end,
                warpToPosition = function() unknownCalls[#unknownCalls + 1] = 'warpToPosition' end,
            }
        end
        callClientFunction = function() return 1 end
        local unknownPlayer = makePlayer()
        entity.onEventStarted(unknownPlayer, { actorName = 'Gambhall_Trig' })
        assert(unknownPlayer.ended == 1 and #unknownCalls == 0,
            'a door with no route entry must keep the bare ask and never move')

        _G.getWorldManager = oldGetWorldManager
    end)

    it('delivers only the selected owned local commission through source dialogue', function()
        dofile('scripts/globals/local_guildleve_npcs.lua')
        bahamut.questDispatch = { tryRouteEvent = function() error('local delivery must own this event') end }
        local quest = { getDialogueId = function(_, stage) return stage == 0 and 361 or 364 end }
        local calls = {}
        local player = makePlayer()
        player.getLocalGuildleveDeliveries = function()
            return { { quest = quest, guildleveId = 120005, variant = 4, generation = '4294967297', commissionId = 500 } }
        end
        player.claimLocalGuildleveReward = function(_, id, variant, generation, commission)
            assert(id == 120005 and variant == 4 and generation == '4294967297' and commission == 500)
            calls[#calls + 1] = 'save'
            return true
        end
        callClientFunction = function(p, name, ...)
            assert(p == player)
            local args = { n = select('#', ...), ... }
            calls[#calls + 1] = { name, args }
            if name == 'switchEvent' then
                assert(args.n == 7 and args[1] == quest and args[2] == nil and args[3] == nil and args[4] == nil)
                assert(args[5] == 1 and args[6] == 1 and args[7] == 0x3F1)
                return 0, 1
            end

            assert(name == 'delegateEvent' and args[1] == player and args[2] == quest)
        end
        dofile('scripts/actor_templates/populace/PopulaceStandard.lua').onEventStarted(player, {})
        assert(calls[2][2][3] == 'welcomeTalk')
        assert(calls[3] == 'save')
        assert(calls[4][2][3] == 'processPgEvent' and calls[4][2][4] == 364)
        assert(calls[5][2][3] == 'finishTalkTurn' and player.ended == 1)
        local claimed = false
        player.claimLocalGuildleveReward = function() claimed = true end
        callClientFunction = function() return -1 end
        assert(not bahamut.guildleve.handleDeliveryEvent(player) and not claimed)
    end)

    it('gates Mytesyn\'s inn desk on The Ink Thief being completed', function()
        bahamut.questDispatch =
        {
            applySpawnGraphic = function() return false end,
            tryRouteEvent = function() return false end,
        }
        _G.getStaticActor = function(name) return { name = name } end
        local delegated
        callClientFunction = function(_player, _fname, _target, _actor, eventName)
            delegated = eventName
            return nil
        end

        local entity = dofile('scripts/zones/Limsa_Lominsa/npcs/Mytesyn.lua')
        local npc = { actorName = 'Mytesyn' }
        local function makeMytesynPlayer(inked)
            return
            {
                ended = 0,
                endEvent = function(self) self.ended = self.ended + 1 end,
                hasCompletedQuest = function(_self, questId)
                    return inked and questId == bahamut.quest.side.THE_INK_THIEF
                end,
            }
        end

        entity.onEventStarted(makeMytesynPlayer(false), npc)
        assert(delegated == 'defaultTalkWithMytesyn_001',
            'an un-inked player gets the normal Mytesyn line')

        entity.onEventStarted(makeMytesynPlayer(true), npc)
        assert(delegated == 'defaultTalkWithInn_Desk',
            'an inked player reaches the inn desk menu')
    end)
end)
