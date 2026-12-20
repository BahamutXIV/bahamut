-----------------------------------
-- Template: Populace Company Buffer
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

local gcRep =
{
    [bahamut.enpcClass.STORM_PRIVATE_KLINMOERSYN] = bahamut.grandCompany.MAELSTROM,
    [bahamut.enpcClass.SERPENT_PRIVATE_GANATHAIN] = bahamut.grandCompany.TWIN_ADDER,
    [bahamut.enpcClass.FLAME_PRIVATE_PAKIPO_TABKIPO] = bahamut.grandCompany.IMMORTAL_FLAMES,
}

-- The welcome menu admits Chief Sergeant (rank 27) and above. Recruit is rank
-- 127, so the range also stops below the unused ranks from 112.
local MIN_RANK = 27
local MAX_RANK = 111

-- 3 hours, lost on KO.
local SANCTION_SECONDS = 10800

entity.onEventStarted = function(player, npc, triggerName)
    local company = gcRep[npc:getActorClassId()]
    local playerGCRanks = { player.gcRankLimsa, player.gcRankGridania, player.gcRankUldah }

    -- false: the officer turns away members of other companies.
    local choice = callClientFunction(player, 'eventTalkWelcome', player, false)

    if choice == 1 and player.gcCurrent == company and
        playerGCRanks[company] >= MIN_RANK and playerGCRanks[company] <= MAX_RANK then
        callClientFunction(player, 'eventTalkBufEffect')
        callClientFunction(player, 'eventTalkBufEffectAfter', player)
        player:addStatusEffect(bahamut.statusEffect.SANCTION, 1, 0, SANCTION_SECONDS, 0)
    end

    callClientFunction(player, 'eventTalkStepBreak')
    player:endEvent()
end

return entity
