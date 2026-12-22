-----------------------------------
-- Spec: Captain's Orders normal-entry walkthrough
-----------------------------------

if not (bahamut and bahamut.test and bahamut.test.walkthrough) then
    dofile('scripts/tests/helpers/walkthrough.lua')
end

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/quest_icon.lua')
dofile('scripts/enum/quest_graphic.lua')
dofile('scripts/enum/journal_marker.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/enum/inventory_location.lua')
dofile('scripts/enum/class_name.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/inv_error.lua')
dofile('scripts/enum/actor_id.lua')
dofile('scripts/enum/actor_state.lua')
dofile('scripts/enum/modifier.lua')
dofile('scripts/globals/interaction/quest_items.lua')
dofile('scripts/data/instance_routes.lua')

if not (bahamut.test.msq and bahamut.test.msq.loadFixtureScript) then
    dofile('scripts/tests/helpers/msq_sandbox.lua')
end

local function interact(p, zone, uniqueId, push, privateType)
    local actorId = p.app:scriptActorId(zone, uniqueId, privateType ~= nil and 'PrivateAreaMasterPast' or '', privateType or 0)
    assert(actorId ~= 0, uniqueId .. ' must resolve from production data')
    return p:trigger(actorId, push and 'pushDefault' or 'talkDefault', push and 'push' or 'talk'):expectSucceeded()
end

describe("Captain's Orders walkthrough", function()
    local questId = bahamut.quest.class.marauder.CAPTAINS_ORDERS
    local limsa = bahamut.zone.LIMSA_LOMINSA_230

    local function start(level, classId, prerequisite)
        return bahamut.test.walkthrough.start(
            {
                zoneId = limsa,
                x = -752.530,
                y = 7.350,
                z = 382.140,
                mainSkill = classId or bahamut.classId.MRD,
                level = level or 36,
                completed = prerequisite == false and {} or { bahamut.quest.class.marauder.TWO_MAN_CREW },
                gmLevel = 3,
            })
    end

    it('pins the native reward and distinct retail duty outcomes', function()
        local quest = bahamut.test.msq.loadFixtureScript('scripts/quests/class/mrd/03_Captains_Orders.lua')
        local reward = quest.rewards['completion:event']
        assert(quest.settlement == 'native' and reward.exp == 4720 and reward.gil == 36000)
        assert(reward.items == nil and reward.seal_amount == nil and #reward.consume == 1)
        assert(bahamut.instance.outcomes.SimpleContentExc30601.canFail)
        assert(bahamut.instance.outcomes.SimpleContentExc30602.canFail)
        assert(bahamut.instance.outcomes.SimpleContentExc30601.winSignal ~= bahamut.instance.outcomes.SimpleContentExc30602.winSignal)
    end)

    it('refuses an offer without Two-man Crew', function()
        local p = start(36, nil, false)
        interact(p, limsa, 'Waekbyrt'):expectNoDelegatedEvent('processEventWaekbyrtStart'):assertNoQuest(questId)
    end)

    it('refuses an offer below level 36', function()
        local p = start(35)
        interact(p, limsa, 'Waekbyrt'):expectNoDelegatedEvent('processEventWaekbyrtStart'):assertNoQuest(questId)
    end)

    it('refuses an offer to another active class', function()
        local p = start(36, bahamut.classId.GLA)
        interact(p, limsa, 'Waekbyrt'):expectNoDelegatedEvent('processEventWaekbyrtStart'):assertNoQuest(questId)
    end)
end)
