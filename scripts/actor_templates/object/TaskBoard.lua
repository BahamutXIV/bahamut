-----------------------------------
-- Template: Task Board
-----------------------------------

-- Each guild displays a level 1 and level 10 order: item, quantity.
local guildOrders =
{
    [bahamut.classId.CRP] = { { bahamut.item.SQUARE_MAPLE_SHIELD, 1 }, { bahamut.item.ASH_MACUAHUITL, 1 } },
    [bahamut.classId.BSM] = { { bahamut.item.BRONZE_WAR_AXE, 1 }, { bahamut.item.BRONZE_SPATHA, 1 } },
    [bahamut.classId.ARM] = { { bahamut.item.BRONZE_SKILLET, 1 }, { bahamut.item.BRONZE_MITT_GAUNTLETS, 1 } },
    [bahamut.classId.GSM] = { { bahamut.item.COPPER_SCEPTER, 1 }, { bahamut.item.SPHENE, 1 } },
    [bahamut.classId.LTW] = { { bahamut.item.SHEEPSKIN_HIMANTES, 1 }, { bahamut.item.DODOSKIN_HARNESS, 1 } },
    [bahamut.classId.WVR] = { { bahamut.item.HEMPEN_ACTON, 1 }, { bahamut.item.COTTON_ACTON, 1 } },
    [bahamut.classId.ALC] = { { bahamut.item.HONEY, 12 }, { bahamut.item.POTION_OF_PIETY, 4 } },
    [bahamut.classId.CUL] = { { bahamut.item.BOILED_CRAYFISH, 6 }, { bahamut.item.MAPLE_SUGAR, 6 } },
    [bahamut.classId.MIN] = { { bahamut.item.BRIMSTONE, 10 }, { bahamut.item.RAGSTONE, 10 } },
    [bahamut.classId.BTN] = { { bahamut.item.CROW_FEATHER, 10 }, { bahamut.item.ASH_BRANCH, 10 } },
    [bahamut.classId.FSH] = { { bahamut.item.MAIDEN_CARP, 10 }, { bahamut.item.YUGRAM_SALMON, 10 } },
}

-- xivl-client-scripts: lua/scripts/quest/scenario/noc/noc000, pETaskBoardAsk*.
-- Choice 1 exits; later choices select these city-specific guilds.
local boards =
{
    [bahamut.enpcClass.TASK_BOARD_1200193] = { 'pETaskBoardAskLimsa', { 0, bahamut.classId.BSM, bahamut.classId.ARM, bahamut.classId.CUL, bahamut.classId.FSH } },
    [bahamut.enpcClass.TASK_BOARD_1200194] = { 'pETaskBoardAskUldah', { 0, bahamut.classId.GSM, bahamut.classId.WVR, bahamut.classId.ALC, bahamut.classId.MIN } },
    [bahamut.enpcClass.TASK_BOARD_1200195] = { 'pETaskBoardAskGridania', { 0, bahamut.classId.CRP, bahamut.classId.LTW, bahamut.classId.BTN } },
}

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    local questNOC = getStaticActor('Noc000')
    local board = boards[npc:getActorClassId()]

    while board do
        local choice = callClientFunction(player, 'delegateEvent', player, questNOC, board[1])
        local guildId = type(choice) == 'number' and board[2][choice] or nil
        local orders = guildOrders[guildId]
        if not orders then
            break
        end

        callClientFunction(player, 'delegateEvent', player, questNOC, 'pETaskBoardGuild', guildId)
        for index, order in ipairs(orders) do
            callClientFunction(player, 'delegateEvent', player, questNOC, 'pETaskBoardOrder',
                index == 1 and 1 or 10, order[1], 1, order[2])
        end
    end

    player:endEvent()
end

return entity
