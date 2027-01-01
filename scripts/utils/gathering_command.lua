-----------------------------------
-- Gathering command helpers
-- Session steps, result helpers and event closure shared by the land
-- gathering and fishing command scripts. A session table names the native
-- advance, complete and cancel methods of its session type.
-----------------------------------

bahamut                  = bahamut or {}
bahamut.gatheringCommand = bahamut.gatheringCommand or {}

function bahamut.gatheringCommand.endEvent(player)
    if player ~= nil then
        player:endEvent()
    end
end

function bahamut.gatheringCommand.isTerminal(result)
    return type(result) ~= 'table' or result.terminal == true or result.terminal == 1
end

function bahamut.gatheringCommand.getStepToken(result)
    if type(result) ~= 'table' then
        return nil
    end

    local token = tonumber(result.stepToken)
    if token == nil or token < 0 or token % 1 ~= 0 then
        return nil
    end

    return token
end

-- strikeValue is the second mining or logging gauge. Other sessions, and a
-- logging strike with no reading, omit it.
function bahamut.gatheringCommand.advanceSession(
    player,
    session,
    sessionId,
    commandId,
    value,
    result,
    strikeValue)
    local stepToken = bahamut.gatheringCommand.getStepToken(result)
    if stepToken == nil then
        return nil
    end

    -- The native owner consumes this token once for each accepted action.
    local advanced
    if strikeValue == nil then
        advanced = player[session.advance](player, sessionId, commandId, value, stepToken)
    else
        advanced = player[session.advance](player, sessionId, commandId, value, stepToken, strikeValue)
    end

    if type(advanced) ~= 'table' then
        return nil
    end

    return advanced
end

-- Only return to passive if this event entered a sustained stance.
function bahamut.gatheringCommand.closeSession(player, session, sessionId, result, reason, stepToken, enteredGatheringState)
    if enteredGatheringState ~= false then
        player:changeState(bahamut.actorState.PASSIVE)
    end

    if sessionId ~= nil and sessionId ~= 0 then
        if type(result) == 'table' and
            (result.depleted == true or result.depleted == 1) then
            player[session.complete](player, sessionId)
        end

        player[session.cancel](player, sessionId, reason or 'event-finished',
            stepToken or bahamut.gatheringCommand.getStepToken(result))
    end

    bahamut.gatheringCommand.endEvent(player)
end
