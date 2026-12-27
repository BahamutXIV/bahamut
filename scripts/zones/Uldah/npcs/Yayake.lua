-----------------------------------
-- NPC: Yayake
-- Actor Class ID: 1000846
-----------------------------------

---@type BahamutActorScript
local entity = {}

-- Stands in the menu call when Yayake has no registered default talk.
local noSmallTalk = { check = function() return false end }

function entity.onSpawn(player, npc)
    bahamut.questDispatch.applySpawnGraphic(player, npc, 'Yayake', false, true)
end

-- Several quests share Yayake's offer tier, so two or more open a topic menu.
-- CALIBRATION: the menu order.
function entity.onEventStarted(player, npc)
    if bahamut.guildleve.handleDeliveryEvent(player) then
        return
    end

    local zoneId = player:getZoneId()
    local menuTopic
    if bahamut.questDispatch.countTalkQuests(player, npc, 'Yayake') > 1 then
        menuTopic = bahamut.npc.defaultTalkTopic(zoneId, 'Yayake', false) or noSmallTalk
    end

    if not bahamut.questDispatch.tryRouteEvent(player, npc, 'Yayake', menuTopic) then
        bahamut.npc.runDefaultTalk(player, zoneId, 'Yayake')
    end

    player:endEvent()
end

return entity
