-----------------------------------
-- NPC: Amalj'aa Beastman Aetheryte
-- Actor Class ID: 1200104
-- The Bowl of Embers entry. The client class (AetheryteBeastChildGuide)
-- has no lines or content menu of its own; askEnterInstanceRaid takes one
-- raid. The guide offers Hard only; Extreme is reached with !raid.
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    bahamut.instanceRaid.offer(player, { 'ifrit_hard' })
end

return entity
