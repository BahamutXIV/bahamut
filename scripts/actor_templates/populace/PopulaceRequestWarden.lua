-----------------------------------
-- Template: Populace Request Warden
-----------------------------------

require('globals/behest')

---@type BahamutActorScript
local entity = {}

local function changed(player)
    player:sendMessage(bahamut.messageType.SYSTEM, '', 'Registration changed. Speak with the battlewarden again.')
end

entity.onEventStarted = function(player, npc, triggerName)
    local visit = player:visitBehest(npc.actorId)
    -- xivl-client-scripts:docs/request-warden-event-contract.md, Recruitment and cancellation; Terminal dialogs.
    -- label/result joins are unknown; Join/GiveUp accept 1, Cancel accepts 2.
    -- Admission, withdrawal and confirmation server policy is not in the client.
    if not visit or not visit.valid then
        callClientFunction(player, 'eventTalkCancel')
    elseif visit.reward then
        -- End formatting uses the return aetheryte and its gate suffix.
        local result = callClientFunction(player, 'eventTalkRequestEnd', visit.returnAetheryteId, 0)
        -- End acceptance is server-defined; 1 returns, 2 remains, 3 cancels.
        if result == 1 or result == 2 or result == true then
            local site = bahamut.behests.sites[visit.wardenClassId] or {}
            local outcome = player:endBehest(npc.actorId, visit.cycle, result == true and 1 or result,
                Behest.gil(site, visit), Behest.exp(visit))
            if not outcome or not outcome.rewarded then
                player:sendMessage(bahamut.messageType.SYSTEM, '', 'The reward is no longer available.')
            elseif outcome.returnFailed then
                player:sendMessage(bahamut.messageType.SYSTEM, '', 'Your reward was collected, but the return to camp failed.')
            end
        end

        if result == 1 or result == true then
            callClientFunction(player, 'eventTalkCancel')
        end
    elseif visit.registered or visit.earlyRegistered then
        -- An early sign-up cancels like an entry-phase one, against the next cycle's clock.
        local cancelling = visit.phase == 0 or not visit.registered
        local result
        if cancelling then
            result = callClientFunction(player, 'eventTalkRequestCancel',
                visit.registered and visit.remaining or visit.nextRemaining)
        else
            result = callClientFunction(player, 'eventTalkRequestGiveUp')
        end

        local confirmed = result == true or result == (cancelling and 2 or 1)
        if confirmed and not player:leaveBehest(npc.actorId, visit.cycle, visit.phase) then
            changed(player)
        end

        callClientFunction(player, 'eventTalkCancel')
    elseif visit.cooldown then
        callClientFunction(player, 'eventTalkStopForTimer')
    elseif visit.phase == 0 or visit.early then
        if visit.level < visit.recommendedLevel then
            -- The client has no below-level dialog. The floor is the Join level. Warden bank
            -- row 157 names the place and level, the hint Join itself would show.
            player:sendGameMessage(npc, 157, bahamut.messageType.SYSTEM, visit.placeNameId, visit.recommendedLevel)
            player:sendMessage(bahamut.messageType.SYSTEM, '',
                string.format('You must be level %d or higher to take part in this Behest.', visit.recommendedLevel))
            callClientFunction(player, 'eventTalkCancel')
            player:endEvent()
            return
        end

        -- Join A2-A5 producers/ranges are unknown; use 0, place, level, 0.
        local result = callClientFunction(player, 'eventTalkRequestJoin',
            visit.early and visit.nextRemaining or visit.remaining, 0, visit.placeNameId, visit.recommendedLevel, 0)
        if result == 1 or result == true then
            if player:joinBehest(npc.actorId, visit.cycle) then
                callClientFunction(player, 'eventTalkStep01')
            elseif player:visitBehest(npc.actorId).full then
                callClientFunction(player, 'eventTalkStep03')
            else
                changed(player)
                callClientFunction(player, 'eventTalkCancel')
            end
        elseif result == 2 then
            callClientFunction(player, 'eventTalkStep02')
        else
            callClientFunction(player, 'eventTalkCancel')
        end
    else
        callClientFunction(player, 'eventTalkStep14')
    end

    player:endEvent()
end

return entity
