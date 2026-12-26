-----------------------------------
-- Inn dreams: the quest offer scene a bed logout earns
-----------------------------------
-- The next login plays it: xivl-client-scripts:docs/login-event-command-contract.md
bahamut = bahamut or {}
bahamut.innDream = bahamut.innDream or {}

local bedLogoutVar = 'InnBedLogoutAt'
-- One era walkthrough gives the 30 minute minimum.
local minimumSeconds = 30 * 60

local function townQuest(player)
    local pos = player:getPos()
    local towns =
    {
        { x = -160, z = -160, quest = bahamut.quest.side.PRIVATE_EYES },
        { x = 160,  z = 160,  quest = bahamut.quest.side.IN_PLAIN_SIGHT },
        { x = 0,    z = 0,    quest = bahamut.quest.side.THE_USUAL_SUSPECT },
    }
    for _, town in ipairs(towns) do
        if (pos[0] - town.x) ^ 2 + (pos[2] - town.z) ^ 2 <= 400 then
            return town.quest
        end
    end
end

local function offers(player, questId, itemId)
    local quest = questId and Quest.getByQuestId(questId)
    return quest ~= nil and
        player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):hasItem(itemId) and
        quest.canAcceptQuest(player)
end

function bahamut.innDream.recordBedLogout(player)
    if player:getZoneId() == bahamut.zone.INN_ROOM then
        player:setCharVar(bedLogoutVar, os.time())
    end
end

-- Code 1 is the city's own theft case, code 2 the Unsealed Memorandum at any inn.
-- Code 1 first when both fit is CALIBRATION.
function bahamut.innDream.onLogin(player)
    local loggedOutAt = player:getCharVar(bedLogoutVar) or 0
    if loggedOutAt == 0 then
        return
    end

    -- Only the login that follows the bed logout can play it.
    player:setCharVar(bedLogoutVar, 0)
    if os.time() - loggedOutAt < minimumSeconds or player:getZoneId() ~= bahamut.zone.INN_ROOM then
        return
    end

    if offers(player, townQuest(player), bahamut.item.WANTED_GAUWYN_THE_GANNET) then
        player:setLoginDream(1)
    elseif offers(player, bahamut.quest.side.PROPHECY_INSPECTION, bahamut.item.UNSEALED_MEMORANDUM) then
        player:setLoginDream(2)
    end
end
