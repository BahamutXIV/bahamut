-----------------------------------
-- NPC: Lulutsu
-- Actor Class ID: 1000863
-----------------------------------

---@type BahamutActorScript
local entity = {}

-- Stands in the menu call when Lulutsu has no registered default talk.
local noSmallTalk = { check = function() return false end }

function entity.onSpawn(player, npc)
    bahamut.questDispatch.applySpawnGraphic(player, npc, 'Lulutsu', false, true)
end

-- The job quest and a gladiator quest can both be on offer at one tier, so two
-- or more quests open a topic menu. CALIBRATION: the menu order.
function entity.onEventStarted(player, npc)
    if bahamut.guildleve.handleDeliveryEvent(player) then
        return
    end

    local zoneId = player:getZoneId()
    local menuTopic
    if bahamut.questDispatch.countTalkQuests(player, npc, 'Lulutsu') > 1 then
        menuTopic = bahamut.npc.defaultTalkTopic(zoneId, 'Lulutsu', false) or noSmallTalk
    end

    if not bahamut.questDispatch.tryRouteEvent(player, npc, 'Lulutsu', menuTopic) then
        bahamut.npc.runDefaultTalk(player, zoneId, 'Lulutsu')
    end

    player:endEvent()
end

return entity
