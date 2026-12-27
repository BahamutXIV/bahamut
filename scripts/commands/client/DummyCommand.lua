-----------------------------------
-- Command: Dummy
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

local COMMAND_MINE = 22002
local COMMAND_LOG = 22003
local COMMAND_QUARRY = 22006
local COMMAND_HARVEST = 22007

local INPUT_MINE_BEGIN = 22701
local INPUT_MINE_CANCEL = 22702
local INPUT_MINE_STRIKE = 22703
local INPUT_LOG_BEGIN = 22704
local INPUT_LOG_STRIKE = 22705
local INPUT_LOG_CANCEL = 22706
local INPUT_TUTORIAL = 22710

local GATHERING_STATE = 50
local LAND_ANIMATIONS =
{
    bahamut.animation.MINING_STRIKE_1,
    bahamut.animation.MINING_STRIKE_2,
    bahamut.animation.MINING_STRIKE_3,
}
-- Retail Harvest swings carry this motion instead of a Log-style swing.
local HARVEST_ANIMATIONS = { 0x04FA1FAC }

local LAND_SESSION =
{
    advance = 'advanceLandGatheringSession',
    complete = 'completeLandGatheringNode',
    cancel = 'cancelLandGatheringSession',
}

-- CALIBRATION: only Logging and Harvest are captured. Mine and Quarry borrow their texts.
local OBTAINED_TEXT =
{
    [COMMAND_MINE] = bahamut.gameMessage.LOGGING_ITEM_OBTAINED,
    [COMMAND_QUARRY] = bahamut.gameMessage.HARVEST_ITEM_OBTAINED,
    [COMMAND_LOG] = bahamut.gameMessage.LOGGING_ITEM_OBTAINED,
    [COMMAND_HARVEST] = bahamut.gameMessage.HARVEST_ITEM_OBTAINED,
}

local supportedCommands =
{
    [COMMAND_MINE] = true,
    [COMMAND_LOG] = true,
    [COMMAND_QUARRY] = true,
    [COMMAND_HARVEST] = true,
}

local function sendTutorial(player, harvestJudge, phase)
    if phase == 1 then
        player:sendGameMessage(harvestJudge, 1, bahamut.messageType.SYSTEM)
        wait(2)
        player:sendGameMessage(harvestJudge, 4, bahamut.messageType.SYSTEM)
    else
        player:sendGameMessage(harvestJudge, 7, bahamut.messageType.SYSTEM)
        wait(2)
        player:sendGameMessage(harvestJudge, 10, bahamut.messageType.SYSTEM)
        wait(2)
        player:sendGameMessage(harvestJudge, 13, bahamut.messageType.SYSTEM)
    end
end

local function sendResult(player, commandActor, harvestJudge, commandId, result)
    if type(result) ~= 'table' then
        return
    end

    if result.itemId ~= nil and result.itemId ~= 0 then
        player:sendGatheredItemLines(OBTAINED_TEXT[commandId],
            result.itemId, result.quantity or 1, result.quality or 1)

        if commandId == COMMAND_MINE or commandId == COMMAND_LOG then
            callClientFunction(player, 'delegateCommand', harvestJudge, 'textInputWidget',
                commandActor, commandId, harvestJudge, 25,
                result.itemId, result.quality or 1, result.quantity or 1, 0)
        end
    elseif result.error ~= nil and result.error ~= '' then
        player:sendMessage(bahamut.messageType.SYSTEM_ERROR, '', result.error)
    elseif result.messageId ~= nil and result.messageId > 0 and
        (commandId == COMMAND_QUARRY or commandId == COMMAND_HARVEST) then
        player:sendGameMessage(harvestJudge, result.messageId, bahamut.messageType.SYSTEM)
    elseif result.messageId ~= nil and result.messageId > 0 then
        callClientFunction(player, 'delegateCommand', harvestJudge, 'textInputWidget',
            commandActor, commandId, harvestJudge, result.messageId, 0, 0, 0, 0)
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

    bahamut.gatheringCommand.closeSession(player, LAND_SESSION, sessionId, result, reason, stepToken)
end

local function sendBeginFailure(player, result)
    local text = type(result) == 'table' and type(result.failureText) == 'string' and result.failureText ~= '' and
        result.failureText or 'You cannot gather right now.'
    player:sendMessage(bahamut.messageType.SYSTEM_ERROR, '', text)

    bahamut.gatheringCommand.endEvent(player)
end

function commandObject.onEventStarted(
    player,
    commandActor,
    triggerName,
    _arg1,
    _arg2,
    _arg3,
    _arg4,
    _arg5,
    _arg6,
    _arg7,
    _arg8,
    sourceTarget)
    local commandActorId = commandActor ~= nil and tonumber(commandActor.actorId) or nil
    local commandId = commandActorId ~= nil and commandActorId % 0x10000 or 0
    if supportedCommands[commandId] ~= true then
        bahamut.gatheringCommand.endEvent(player)
        return
    end

    local harvestJudge = getStaticActor('HarvestJudge')
    if harvestJudge == nil then
        player:cancelActiveLandGatheringSession('HarvestJudge is missing')

        sendBeginFailure(player)
        return
    end

    callClientFunction(player, 'delegateCommand', harvestJudge, 'loadTextData', commandActor)
    -- The commandJudgeMode kick carries its selected target in operand nine.
    local sourceActorId = bahamut.eventActor.handleIdOf(sourceTarget)

    local result = player:beginLandGatheringSession(commandId, tonumber(sourceActorId) or 0)
    if result == nil or type(result) ~= 'table' then
        player:cancelActiveLandGatheringSession('invalid-begin-result')

        sendBeginFailure(player)
        return
    end

    local sessionId = tonumber(result.sessionId) or 0
    if bahamut.gatheringCommand.isTerminal(result) then
        sendBeginFailure(player, result)
        return
    end

    if sessionId == 0 or bahamut.gatheringCommand.getStepToken(result) == nil then
        if sessionId ~= 0 then
            player:cancelLandGatheringSession(sessionId, 'missing-step-token')
        end

        if sessionId == 0 then
            player:cancelActiveLandGatheringSession('invalid-begin-result')
        end

        sendBeginFailure(player)
        return
    end

    if commandId == COMMAND_QUARRY or commandId == COMMAND_HARVEST then
        local placeKind = commandId == COMMAND_HARVEST and 2 or 1
        player:changeState(GATHERING_STATE)
        player:sendGameMessage(harvestJudge, 27, bahamut.messageType.SYSTEM,
            placeKind, result.grade or 1, placeKind)
        local animations = commandId == COMMAND_HARVEST and HARVEST_ANIMATIONS or LAND_ANIMATIONS
        player:playAnimation(animations[math.random(1, #animations)])
        result = bahamut.gatheringCommand.advanceSession(player, LAND_SESSION, sessionId,
            commandId, 50, result)
        sendResult(player, commandActor, harvestJudge, commandId, result)
        wait(1)
        -- The zero case is not captured, so a spent point sends no count.
        if result ~= nil and (result.completedAttempt == true or result.completedAttempt == 1) and
            (tonumber(result.attemptsRemaining) or 0) > 0 then
            player:sendGameMessage(getWorldMaster(),
                bahamut.gameMessage.GATHERING_VICINITY_ATTEMPTS_REMAINING,
                bahamut.messageType.SYSTEM, result.attemptsRemaining)
        end

        finishEvent(player, commandActor, harvestJudge, commandId, sessionId, false,
            result, 'secondary-gathering-finished')
        return
    end

    local widgetOpened = false
    player:changeState(GATHERING_STATE)
    local placeKind = commandId == COMMAND_LOG and 2 or 1
    player:sendGameMessage(harvestJudge, 26, bahamut.messageType.SYSTEM,
        placeKind, result.grade or 1, placeKind)
    local widgetOpenResult = callClientFunction(player, 'delegateCommand', harvestJudge,
        'openInputWidget', commandActor, commandId, result.grade or 1)
    if widgetOpenResult ~= true then
        player:sendMessage(bahamut.messageType.SYSTEM_ERROR, '',
            'You cannot begin gathering right now. Please try again.')

        finishEvent(player, commandActor, harvestJudge, commandId, sessionId, false,
            result, 'widget-open-failed', bahamut.gatheringCommand.getStepToken(result))
        return
    end

    widgetOpened = true
    callClientFunction(player, 'delegateCommand', harvestJudge, 'orderInputWidget',
        commandActor, result.nodeHp or 100, nil, commandId)
    callClientFunction(player, 'delegateCommand', harvestJudge, 'textInputWidget',
        commandActor, commandId, harvestJudge, nil, 0, 0, 0, 0)

    local finishReason = 'gathering-finished'
    local cleanupToken
    while not bahamut.gatheringCommand.isTerminal(result) do
        local inputBegin = commandId == COMMAND_LOG and INPUT_LOG_BEGIN or INPUT_MINE_BEGIN
        local inputCancel = commandId == COMMAND_LOG and INPUT_LOG_CANCEL or INPUT_MINE_CANCEL
        local inputStrike = commandId == COMMAND_LOG and INPUT_LOG_STRIKE or INPUT_MINE_STRIKE
        local menuResult, aimValue, accepted = callClientFunction(player, 'delegateCommand',
            harvestJudge, 'askInputWidget', commandActor, commandId, 1, 1,
            false, false, nil, false)

        if accepted ~= true or menuResult == inputCancel then
            finishReason = 'cancelled'
            cleanupToken = bahamut.gatheringCommand.getStepToken(result)
            result = { terminal = true }
        elseif menuResult == INPUT_TUTORIAL then
            sendTutorial(player, harvestJudge, 1)
        elseif menuResult == inputBegin then
            local selectedAimValue = tonumber(aimValue) or 50
            player:sendGameMessage(harvestJudge, 36, bahamut.messageType.SYSTEM)
            callClientFunction(player, 'delegateCommand', harvestJudge, 'orderInputWidget',
                commandActor, result.nodeHp or 100, nil, commandId)

            while not bahamut.gatheringCommand.isTerminal(result) do
                local chosenCommand, strikeValue, strikeAccepted = callClientFunction(player,
                    'delegateCommand', harvestJudge, 'askInputWidget', commandActor, commandId,
                    2, 1, false, false, nil, false)

                if strikeAccepted ~= true or chosenCommand == inputCancel then
                    finishReason = 'cancelled'
                    cleanupToken = bahamut.gatheringCommand.getStepToken(result)
                    result = { terminal = true }
                elseif chosenCommand == INPUT_TUTORIAL then
                    sendTutorial(player, harvestJudge, 2)
                elseif chosenCommand == inputStrike then
                    player:playAnimation(LAND_ANIMATIONS[math.random(1, #LAND_ANIMATIONS)])
                    -- A missing mining reading counts as half power. A missing angle is a miss.
                    local gaugeValue = tonumber(strikeValue)
                    if commandId == COMMAND_MINE then
                        gaugeValue = gaugeValue or 50
                    end

                    result = bahamut.gatheringCommand.advanceSession(player, LAND_SESSION, sessionId,
                        inputStrike, selectedAimValue, result, gaugeValue)
                    if result == nil then
                        finishReason = 'invalid-step-result'
                        result = { terminal = true }
                        break
                    end

                    sendResult(player, commandActor, harvestJudge, commandId, result)
                    callClientFunction(player, 'delegateCommand', harvestJudge,
                        'orderInputWidget', commandActor, result.nodeHp or 0, false, commandId)

                    if result.completedAttempt == true or result.completedAttempt == 1 then
                        if result.attemptsRemaining ~= nil and result.attemptsRemaining > 0 then
                            player:sendGameMessage(getWorldMaster(),
                                bahamut.gameMessage.GATHERING_ATTEMPTS_REMAINING,
                                bahamut.messageType.SYSTEM, result.attemptsRemaining)
                        else
                            player:sendGameMessage(getWorldMaster(),
                                bahamut.gameMessage.NOTHING_LEFT_TO_GATHER,
                                bahamut.messageType.SYSTEM)
                        end

                        wait(1)
                        -- A logging swing keeps its aim until a strike yields an item.
                        if commandId ~= COMMAND_LOG or (tonumber(result.itemId) or 0) ~= 0 then
                            break
                        end
                    end
                else
                    finishReason = 'invalid-input'
                    cleanupToken = bahamut.gatheringCommand.getStepToken(result)
                    result = { terminal = true }
                end
            end
        else
            finishReason = 'invalid-input'
            cleanupToken = bahamut.gatheringCommand.getStepToken(result)
            result = { terminal = true }
        end
    end

    if result ~= nil and (result.depleted == true or result.depleted == 1) then
        player:sendGameMessage(harvestJudge, 31, bahamut.messageType.SYSTEM)
    end

    finishEvent(player, commandActor, harvestJudge, commandId, sessionId, widgetOpened,
        result, finishReason, cleanupToken)
end

return commandObject
