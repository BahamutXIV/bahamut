-----------------------------------
-- Dispatch fixture: Gridania
-----------------------------------

local loadDispatchScript = bahamut.test.dispatch.loadScript

local dispatchRows =
{
    {
        name = 'In Plain Sight',
        questPath = 'scripts/quests/side/In_Plain_Sight.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: In Plain Sight
            -----------------------------------

            dofile('scripts/enum/quest.lua')
            dofile('scripts/enum/zone.lua')

            describe('Quest dispatch', function()
                it('keeps the Roost bed offer marker in quest-owned data', function()
                    bahamut.questDispatch.reset()
                    local quest = loadDispatchScript(row)
                    local offer = bahamut.questDispatch.findOfferRoute(
                        {
                            getZoneId = function() return bahamut.zone.GRIDANIA end,
                            hasQuest = function() return false end,
                            hasCompletedQuest = function(_self, id)
                                return id ~= bahamut.quest.side.IN_PLAIN_SIGHT
                            end,
                            getClassLevel = function() return 50 end,
                        }, 'The_Roost_Bed')
                    assert(offer and offer.entry.npc.onSpawnGraphic == 5,
                        'Roost bed must expose the offer marker through Quest')
                    assert(type(quest.canCompleteQuest) == 'function',
                        'In Plain Sight must retain read-only objective polling')
                end)

                describe('The SEQ_000 dream cast', function()
                    local QUEST_ID = 110829

                    local function dreamPlayer(prog, zoneId)
                        return
                        {
                            getZoneId = function() return zoneId end,
                            getCharVar = function(_self, name)
                                return name == string.format('Quest[%d]Prog', QUEST_ID) and prog or 0
                            end,
                            hasQuest = function(_self, id) return id == QUEST_ID end,
                            getQuest = function(_self, id) return id == QUEST_ID and {} or nil end,
                            getEventName = function() return nil end,
                            getEventResult = function() return nil end,
                            getEventType = function() return 1 end,
                            runEventFunction = function() return true end,
                            endEvent = function() end,
                        }
                    end

                    local function dreamNpc(name)
                        return { actorName = name, getActorClassId = function() return 0 end }
                    end

                    local flavorCast =
                    {
                        { name = 'Gauwyn_The_Gannet',        event = 'processEvent_010_2' },
                        { name = 'Hildibrand_Acorn_Orchard', event = 'processEvent_010_3' },
                        { name = 'Nashu_Mhakaracca',         event = 'processEvent_010_4' },
                        { name = 'Powle',                    event = 'processEvent_010_5' },
                        { name = 'Aunillie',                 event = 'processEvent_010_6' },
                    }

                    before_each(function()
                        bahamut.questDispatch.reset()
                    end)

                    for _, zoneId in ipairs({ bahamut.zone.GRIDANIA, bahamut.zone.GRIDANIA_206 }) do
                        it('delegates each flavor NPC\'s dream dialogue in zone ' .. zoneId, function()
                            loadDispatchScript(row)

                            for _, entry in ipairs(flavorCast) do
                                local delegated
                                local realCallClientFunction = _G.callClientFunction
                                _G.callClientFunction = function(_pl, _verb, _p, _q, name)
                                    delegated = name
                                end
                                local player = dreamPlayer(0, zoneId)
                                local npc = dreamNpc(entry.name)
                                local routed = bahamut.questDispatch.tryRouteEvent(player, npc, entry.name)
                                _G.callClientFunction = realCallClientFunction

                                assert(routed == true, entry.name .. ' should route at SEQ_000')
                                assert(delegated == entry.event,
                                    entry.name .. ' should delegate ' .. entry.event .. ', got ' .. tostring(delegated))

                                assert(bahamut.questDispatch.findActiveRoute(dreamPlayer(10, zoneId), entry.name) == nil,
                                    entry.name .. ' should not route once SEQ_010 has started')
                            end
                        end)
                    end

                    it('warps the sleeper into the dream at the private-area entrance', function()
                        loadDispatchScript(row)

                        local warp
                        local realGetWorldManager = _G.getWorldManager
                        _G.getWorldManager = function()
                            return
                            {
                                warpToPrivateArea = function(_self, _pl, area, index, x, y, z, rot)
                                    warp = { area = area, index = index, x = x, y = y, z = z, rot = rot }
                                end,
                            }
                        end
                        local player = dreamPlayer(0, bahamut.zone.GRIDANIA)
                        local npc = dreamNpc('Private_Area_Entrance_Etc5g1')
                        local routed = bahamut.questDispatch.tryRouteEvent(player, npc, 'Private_Area_Entrance_Etc5g1')
                        _G.getWorldManager = realGetWorldManager

                        assert(routed == true, 'the private-area entrance should route at SEQ_000')
                        assert(warp and warp.area == 'PrivateAreaMasterPast' and warp.index == 5
                            and warp.x == -33.709 and warp.y == 7.810 and warp.z == -1272.337 and warp.rot == -0.810,
                            'the entrance should warp to PrivateAreaMasterPast 5 at -33.709,7.810,-1272.337,-0.810')
                    end)
                end)
            end)
        end,
    },
}

for _, row in ipairs(dispatchRows) do
    describe(row.name, function()
        row.spec(row)
    end)
end
