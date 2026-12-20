-----------------------------------
-- Template: Populace NM Rush Guide
-- Storm Captain Loetahlsyn sends a party to a Skirmish isle. The isle's exit
-- guides take players back. Both talks are bahamut.skirmish.talk.
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    bahamut.skirmish.talk(player, npc)
end

return entity
