-----------------------------------
-- NPC: Gagaruna
-- Actor Class ID: 1000862
-----------------------------------

---@type BahamutActorScript
local entity = {}

-- Stands in the menu call when Gagaruna has no registered default talk.
local noSmallTalk = { check = function() return false end }

function entity.onSpawn(player, npc)
    bahamut.questDispatch.applySpawnGraphic(player, npc, 'Gagaruna', false, true)
end

-- Several quests share Gagaruna's offer tier, so two or more open a topic menu.
-- CALIBRATION: the menu order.
function entity.onEventStarted(player, npc)
    if bahamut.guildleve.handleDeliveryEvent(player) then
        return
    end

    local zoneId = player:getZoneId()
    local menuTopic
    if bahamut.questDispatch.countTalkQuests(player, npc, 'Gagaruna') > 1 then
        menuTopic = bahamut.npc.defaultTalkTopic(zoneId, 'Gagaruna', false) or noSmallTalk
    end

    if not bahamut.questDispatch.tryRouteEvent(player, npc, 'Gagaruna', menuTopic) then
        bahamut.npc.runDefaultTalk(player, zoneId, 'Gagaruna')
    end

    player:endEvent()
end

return entity
