-----------------------------------
-- Template: Populace Achievement
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

-- Category each NPC unlocks and pays for, by actor class.
-- xivl-captures:studies/lodestone-manual/derived/tables/achievement-npcs.csv
local categories =
{
    [1500270] = 100,
    [1500271] = 200,
    [1500272] = 600,
    [1500273] = 700,
    [1500274] = 400,
    [1500275] = 500,
    [1500276] = 900,
    [1500277] = 1400,
    [1500278] = 1300,
    [1500279] = 1000,
    [1500280] = 1500,
    [1500281] = 1500,
    [1500282] = 1500,
    [1500283] = 1200,
}

local companies =
{
    [1500280] = bahamut.grandCompany.MAELSTROM,
    [1500281] = bahamut.grandCompany.TWIN_ADDER,
    [1500282] = bahamut.grandCompany.IMMORTAL_FLAMES,
}

-- One talk unlocks the category or pays one reward.
local function talk(player, category)
    local unlocked = player:unlockAchievementCategory(category)
    if unlocked then
        callClientFunction(player, 'eventUnlock', category)
        return
    end

    if unlocked == false then
        local reward = player:claimAchievementReward(category)
        if reward then
            local isTitle = reward.titleId ~= nil
            callClientFunction(player, 'eventReward', reward.achievementId, not isTitle,
                isTitle and reward.titleId or reward.itemId, false)
            return
        end

        if reward == false then
            player:sendGameMessage(player, getWorldMaster(), bahamut.gameMessage.INVENTORY_FULL, bahamut.messageType.SYSTEM)
        end
    end

    callClientFunction(player, 'defTalk')
end

entity.onEventStarted = function(player, npc, triggerName)
    local classId = npc:getActorClassId()
    local category = categories[classId]

    if companies[classId] and player.gcCurrent ~= companies[classId] then
        callClientFunction(player, 'eventNoGC')
    elseif category then
        talk(player, category)
    else
        callClientFunction(player, 'defTalk')
    end

    player:endEvent()
end

return entity
