-----------------------------------
-- Aetheryte
-- Attunement shared by the aetheryte actor templates; link tables are
-- generated into data/aetheryte.lua from data/aetheryte_topology.yaml.
-----------------------------------

bahamut = bahamut or {}
bahamut.aetheryte = bahamut.aetheryte or {}

function bahamut.aetheryte.attune(player, aetheryteId)
    if player:hasAetheryteNodeUnlocked(aetheryteId) == false then
        player:unlockAetheryteNode(aetheryteId)
        player:sendMessage(bahamut.messageType.SYSTEM, '', 'You are now attuned to the aetheryte.')
    end
end
