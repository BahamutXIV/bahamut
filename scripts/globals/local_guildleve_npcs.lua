-----------------------------------
-- Completed local commissions at their source delivery NPC.
-----------------------------------

bahamut = bahamut or {}
bahamut.guildleve = bahamut.guildleve or {}

function bahamut.guildleve.handleDeliveryEvent(player)
    if type(player.getLocalGuildleveDeliveries) ~= 'function' then
        return false
    end

    local commissions = player:getLocalGuildleveDeliveries()
    if type(commissions) ~= 'table' or #commissions == 0 then
        return false
    end

    local currentPage = 0
    local numPages = math.floor((#commissions - 1) / 4) + 1
    local selected
    while true do
        local a = commissions[currentPage * 4 + 1]
        local b = commissions[currentPage * 4 + 2]
        local c = commissions[currentPage * 4 + 3]
        local d = commissions[currentPage * 4 + 4]
        local page, index = callClientFunction(player, 'switchEvent',
            a and a.quest or nil, b and b.quest or nil,
            c and c.quest or nil, d and d.quest or nil,
            currentPage + 1, numPages, 0x3F1)
        if page == 0 then
            if type(index) ~= 'number' or index % 1 ~= 0 or index < 1 or index > 4 then
                return false
            end

            selected = commissions[currentPage * 4 + index]
            if selected == nil then
                return false
            end

            break
        elseif type(page) == 'number' and page % 1 == 0 and page >= 1 and page <= numPages then
            currentPage = page - 1
        else
            return false
        end
    end

    -- Only the completion column plays at turn-in. Which column each leve uses, and the
    -- conversation before the craft, have no evidence.
    local quest = selected.quest
    local doneText = quest:getDialogueId(3)
    callClientFunction(player, 'delegateEvent', player, quest, 'welcomeTalk')
    local handled = player:claimLocalGuildleveReward(selected.guildleveId,
        selected.variant, selected.generation, selected.commissionId)
    if handled and doneText > 0 then
        callClientFunction(player, 'delegateEvent', player, quest, 'processPgEvent', doneText)
    end

    callClientFunction(player, 'delegateEvent', player, quest, 'finishTalkTurn')
    if handled then
        player:endEvent()
    end

    return handled
end

return bahamut.guildleve
