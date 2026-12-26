-----------------------------------
-- Spec: Inn beds keep their logout menu
-----------------------------------

local loadDispatchScript = bahamut.test.dispatch.loadScript

describe('inn room beds while Prophecy Inspection is offered', function()
    local row

    setup(function()
        dofile('scripts/enum/quest.lua')
        dofile('scripts/enum/zone.lua')
        dofile('scripts/enum/actor_state.lua')
        dofile('scripts/enum/journal_marker.lua')
        row = { questPath = 'scripts/quests/side/Prophecy_Inspection.lua' }
    end)

    it('opens the bed menu on talk and keeps the map marker', function()
        bahamut.questDispatch.reset()
        loadDispatchScript(row)

        local questId = bahamut.quest.side.PROPHECY_INSPECTION
        local quest = Quest.getByQuestId(questId)
        local realCanAccept = quest.canAcceptQuest
        local realCall = _G.callClientFunction
        local asked = {}
        quest.canAcceptQuest = function() return true end
        _G.callClientFunction = function(_player, name)
            asked[#asked + 1] = name
            return 1
        end

        local bed = dofile('scripts/actor_templates/object/ObjectBed.lua')
        local ok, err = pcall(function()
            for _, name in ipairs({ 'Inn_Limsa_Bed', 'Inn_Grid_Bed', 'Inn_Uld_Bed' }) do
                local graphic
                local player =
                {
                    getZoneId = function() return bahamut.zone.INN_ROOM end,
                    getCharVar = function() return 0 end,
                    hasQuest = function() return false end,
                    hasCompletedQuest = function() return false end,
                    getQuest = function() return nil end,
                    getEventName = function() return nil end,
                    getEventResult = function() return nil end,
                    getEventType = function() return 1 end,
                    runEventFunction = function() return true end,
                    endEvent = function() end,
                }
                local npc = { actorName = name, setQuestGraphic = function(_self, _player, value) graphic = value end }

                bed.onEventStarted(player, npc, 'talk')
                bed.onSpawn(player, npc)

                assert(asked[#asked] == 'askLogout', name .. ' swallowed the bed talk')
                assert(graphic == bahamut.questGraphic.MAP_ONLY, name .. ' lost its marker')
            end
        end)
        quest.canAcceptQuest = realCanAccept
        _G.callClientFunction = realCall
        assert(ok, err)
        assert(#asked == 3)
    end)
end)
