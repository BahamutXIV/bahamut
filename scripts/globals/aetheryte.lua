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

-- The three favored camps in client slot order, 0 for an empty slot.
function bahamut.aetheryte.getFavored(player)
    return
    {
        player:getCharVar('favoredAetheryte1'),
        player:getCharVar('favoredAetheryte2'),
        player:getCharVar('favoredAetheryte3'),
    }
end
