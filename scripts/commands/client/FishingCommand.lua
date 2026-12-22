-----------------------------------
-- Command: Fishing
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

local COMMAND_FISH = 22004
local COMMAND_SPEARFISH = 22008
local INPUT_JIG = 22708
local INPUT_CANCEL = 22709
local INPUT_TUTORIAL = 22710
local INPUT_WAIT = 22711

local FISH_STATE = 50
local FISH_ANIMATIONS = { 0x14021000, 0x14022000, 0x14023000 }

local FISHING_SESSION =
{
    advance = 'advanceFishingSession',
    complete = 'completeFishingGatheringNode',
    cancel = 'cancelFishingSession',
}

local function sendResultText(player, commandActor, harvestJudge, commandId, result)
    if type(result) == 'table' and result.failureText ~= nil then
        player:sendMessage(bahamut.messageType.SYSTEM_ERROR, '', result.failureText)
        return
    end

    if type(result) ~= 'table' or result.messageId == nil or result.messageId == 0 then
        return
    end

    if commandId == COMMAND_SPEARFISH then
        if result.messageId == 25 and result.itemId ~= nil and result.itemId ~= 0 then
            player:sendGameMessage(harvestJudge, 25, bahamut.messageType.SYSTEM,
                result.itemId, result.quality or 1, result.quantity or 1)
        else
            player:sendGameMessage(harvestJudge, result.messageId,
                bahamut.messageType.SYSTEM)
        end
    elseif result.messageId == 25 and result.itemId ~= nil and result.itemId ~= 0 then
        callClientFunction(player, 'delegateCommand', harvestJudge, 'textInputWidget',
            commandActor, commandId, harvestJudge, 25,
            result.itemId, result.quality or 1, result.quantity or 1, 0)
    else
        callClientFunction(player, 'delegateCommand', harvestJudge, 'textInputWidget',
            commandActor, commandId, harvestJudge, result.messageId, 0, 0, 0, 0)
    end
end

local function sendTutorial(player, harvestJudge, phase)
    if phase == 1 then
        player:sendGameMessage(harvestJudge, 3, bahamut.messageType.SYSTEM)
        wait(2)
        player:sendGameMessage(harvestJudge, 6, bahamut.messageType.SYSTEM)
    else
        player:sendGameMessage(harvestJudge, 9, bahamut.messageType.SYSTEM)
        wait(2)
        player:sendGameMessage(harvestJudge, 12, bahamut.messageType.SYSTEM)
    end
end

local function finishEvent(
    player,
    commandActor,
    harvestJudge,
    commandId,
    sessionId,
    widgetOpened,
    result,
    reason,
    stepToken)
    if widgetOpened then
        callClientFunction(player, 'delegateCommand', harvestJudge, 'closeInputWidget',
            commandActor, commandId)
    end

    bahamut.gatheringCommand.closeSession(player, FISHING_SESSION, sessionId, result, reason, stepToken)
end

local function sendBeginFailure(player, harvestJudge, result)
    if type(result) == 'table' and result.failureText ~= nil then
        player:sendMessage(bahamut.messageType.SYSTEM_ERROR, '', result.failureText)
    elseif result ~= nil and result.messageId ~= nil and result.messageId > 0 then
        player:sendGameMessage(harvestJudge, result.messageId, bahamut.messageType.SYSTEM)
    else
        player:sendMessage(bahamut.messageType.SYSTEM_ERROR, '', 'You cannot fish right now.')
    end

    bahamut.gatheringCommand.endEvent(player)
end

local function refuse(player, reason, text)
    if player ~= nil then
        player:sendMessage(bahamut.messageType.SYSTEM_ERROR, '', text)
        player:cancelActiveFishingSession(reason)
    end
end

function commandObject.onEventStarted(
    player,
    commandActor,
    triggerName,
    arg1,
    arg2,
    arg3,
    arg4,
    arg5,
    arg6,
    arg7,
    arg8,
    checkedActorId)
    if player:isFishingEnabled() ~= true then
        refuse(player, 'fishing-disabled', 'No fishing area is configured for this zone.')
        bahamut.gatheringCommand.endEvent(player)
        return
    end

    local commandActorId = commandActor ~= nil and tonumber(commandActor.actorId) or nil
    local commandId = commandActorId ~= nil and commandActorId % 0x10000 or 0
    if commandId ~= COMMAND_FISH and commandId ~= COMMAND_SPEARFISH then
        refuse(player, 'unsupported-command', 'Unsupported fishing command.')
        bahamut.gatheringCommand.endEvent(player)
        return
    end

    local sourceActorId = bahamut.eventActor.idOrZero(checkedActorId)
    if sourceActorId == 0 then
        refuse(player, 'missing-source', 'The fishing source is invalid or out of range.')
        bahamut.gatheringCommand.endEvent(player)
        return
    end

    local harvestJudge = getStaticActor('HarvestJudge')
    if harvestJudge == nil then
        refuse(player, 'missing-judge', 'Fishing is unavailable right now.')
        bahamut.gatheringCommand.endEvent(player)
        return
    end

    callClientFunction(player, 'delegateCommand', harvestJudge, 'loadTextData', commandActor)
    local result = player:beginFishingSession(commandId, sourceActorId)
    if result == nil or type(result) ~= 'table' then
        refuse(player, 'invalid-begin-result', 'The fishing session could not be started.')
        bahamut.gatheringCommand.endEvent(player)
        return
    end

    local sessionId = tonumber(result.sessionId) or 0
    if bahamut.gatheringCommand.isTerminal(result) then
        sendBeginFailure(player, harvestJudge, result)
        return
    end

    if sessionId == 0 or bahamut.gatheringCommand.getStepToken(result) == nil then
        refuse(player, 'missing-step-token', 'The fishing session could not be started.')
        if sessionId ~= 0 then
            player:cancelFishingSession(sessionId, 'missing-step-token')
        end

        bahamut.gatheringCommand.endEvent(player)
        return
    end

    if commandId == COMMAND_SPEARFISH then
        player:changeState(FISH_STATE)
        player:sendGameMessage(harvestJudge, 27, bahamut.messageType.SYSTEM,
            result.grade or 1)
        player:playAnimation(FISH_ANIMATIONS[math.random(1, #FISH_ANIMATIONS)])
        result = bahamut.gatheringCommand.advanceSession(player, FISHING_SESSION, sessionId,
            COMMAND_SPEARFISH, 0, result)
        if result == nil then
            refuse(player, 'invalid-step-result', 'The fishing session could not be advanced.')
        else
            sendResultText(player, commandActor, harvestJudge, commandId, result)
        end

        wait(1)
        finishEvent(player, commandActor, harvestJudge, commandId, sessionId, false,
            result, 'spearfishing-finished')
        return
    end

    local widgetOpened = false
    player:changeState(FISH_STATE)
    player:sendGameMessage(harvestJudge, 26, bahamut.messageType.SYSTEM, 3,
        result.grade or 1, 3)
    local widgetOpenResult = callClientFunction(player, 'delegateCommand', harvestJudge,
        'openInputWidget', commandActor, COMMAND_FISH, result.grade or 1)
    if widgetOpenResult ~= true then
        refuse(player, 'widget-open-failed', 'The fishing depth widget could not be opened.')
        finishEvent(player, commandActor, harvestJudge, COMMAND_FISH, sessionId, false,
            result, 'widget-open-failed', bahamut.gatheringCommand.getStepToken(result))
        return
    end

    widgetOpened = true
    callClientFunction(player, 'delegateCommand', harvestJudge, 'orderInputWidget',
        commandActor, 100, nil, COMMAND_FISH)
    callClientFunction(player, 'delegateCommand', harvestJudge, 'textInputWidget',
        commandActor, COMMAND_FISH, harvestJudge, nil, 0, 0, 0, 0)

    local finishReason = 'fishing-finished'
    local cleanupToken
    while not bahamut.gatheringCommand.isTerminal(result) do
        local chosenCommand, depthValue, accepted = callClientFunction(player,
            'delegateCommand', harvestJudge, 'askInputWidget', commandActor, COMMAND_FISH,
            1, 1, false, false, nil, false)

        if accepted ~= true then
            refuse(player, 'depth-widget-failed', 'The fishing depth selection failed.')
            finishReason = 'depth-widget-failed'
            cleanupToken = bahamut.gatheringCommand.getStepToken(result)
            result = { terminal = true }
        elseif chosenCommand == INPUT_TUTORIAL then
            sendTutorial(player, harvestJudge, 1)
        elseif chosenCommand == INPUT_CANCEL then
            finishReason = 'cancelled'
            cleanupToken = bahamut.gatheringCommand.getStepToken(result)
            result = { terminal = true }
        elseif chosenCommand == INPUT_WAIT then
            result = bahamut.gatheringCommand.advanceSession(player, FISHING_SESSION, sessionId,
                INPUT_WAIT, tonumber(depthValue) or 50, result)
            if result == nil then
                refuse(player, 'invalid-step-result', 'The fishing session could not be advanced.')
                finishReason = 'invalid-step-result'
                result = { terminal = true }
                break
            end

            sendResultText(player, commandActor, harvestJudge, COMMAND_FISH, result)
            wait(1)
            break
        else
            refuse(player, 'invalid-depth-input', 'The fishing depth selection is invalid.')
            finishReason = 'invalid-depth-input'
            cleanupToken = bahamut.gatheringCommand.getStepToken(result)
            result = { terminal = true }
        end
    end

    while result ~= nil and not bahamut.gatheringCommand.isTerminal(result) do
        callClientFunction(player, 'delegateCommand', harvestJudge, 'orderInputWidget',
            commandActor, result.hp or 100, nil, COMMAND_FISH)

        local showWait = result.canWait == true or result.canWait == 1
        local showJig = result.canJig == true or result.canJig == 1
        local chosenCommand, angleValue, accepted = callClientFunction(player,
            'delegateCommand', harvestJudge, 'askInputWidget', commandActor, COMMAND_FISH,
            2, 1, showWait, showWait and showJig, result.hp or 100, false)

        if accepted ~= true then
            refuse(player, 'action-widget-failed', 'The fishing action selection failed.')
            finishReason = 'action-widget-failed'
            cleanupToken = bahamut.gatheringCommand.getStepToken(result)
            result = { terminal = true }
        elseif chosenCommand == INPUT_TUTORIAL then
            sendTutorial(player, harvestJudge, 2)
        elseif chosenCommand == INPUT_CANCEL then
            finishReason = 'cancelled'
            cleanupToken = bahamut.gatheringCommand.getStepToken(result)
            result = { terminal = true }
        elseif chosenCommand == INPUT_WAIT or chosenCommand == INPUT_JIG then
            if chosenCommand == INPUT_WAIT then
                callClientFunction(player, 'delegateCommand', harvestJudge, 'textInputWidget',
                    commandActor, COMMAND_FISH, harvestJudge, 38, 0, 0, 0, 0)
                wait(2)
            else
                player:playAnimation(FISH_ANIMATIONS[math.random(1, #FISH_ANIMATIONS)])
            end

            result = bahamut.gatheringCommand.advanceSession(player, FISHING_SESSION, sessionId,
                chosenCommand, tonumber(angleValue) or 50, result)
            if result == nil then
                refuse(player, 'invalid-step-result', 'The fishing session could not be advanced.')
                finishReason = 'invalid-step-result'
                result = { terminal = true }
            else
                sendResultText(player, commandActor, harvestJudge, COMMAND_FISH, result)
            end
        else
            refuse(player, 'invalid-action-input', 'The fishing action selection is invalid.')
            finishReason = 'invalid-action-input'
            cleanupToken = bahamut.gatheringCommand.getStepToken(result)
            result = { terminal = true }
        end
    end

    if result ~= nil then
        callClientFunction(player, 'delegateCommand', harvestJudge, 'orderInputWidget',
            commandActor, result.hp or 0, nil, COMMAND_FISH)
    end

    wait(1)
    finishEvent(player, commandActor, harvestJudge, COMMAND_FISH, sessionId, widgetOpened,
        result, finishReason, cleanupToken)
end

return commandObject
