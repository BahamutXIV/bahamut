-----------------------------------
-- Command: Negotiation
-- Parley: the client draws the board and answers clicks; the rules are
-- scripts/globals/parley.lua. Client contract: docs/scripting/client-event-functions.md.
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

-- CheckCommand reads the target from the fifth decoded parameter; the
-- session's own target is the fallback, as ItemCommand's is.
local function resolveTarget(player, targetActorId)
    local actorId = bahamut.eventActor.handleIdOf(targetActorId)
    if type(actorId) ~= 'number' or actorId == 0 then
        actorId = bahamut.eventActor.handleIdOf(player.target)
    end

    if type(actorId) ~= 'number' or actorId == 0 then
        return nil
    end

    local target = player:getActorInInstance(actorId)
    if target == nil or target.actorId == nil then
        return nil
    end

    return target
end

-- getPos answers [0]=x, [1]=y, [2]=z on both handles; the command hook's
-- player handle carries no position fields.
local function isWithinRange(player, target)
    local playerPos = player:getPos()
    local targetPos = target:getPos()
    return bahamut.utils.horizontalDistance(playerPos[0], playerPos[2], targetPos[0], targetPos[2]) <= bahamut.parley.RANGE
end

-- The packet's source actor is the player, so rows naming the mover through
-- $EB(2) read "you". Which slot $EB(2) and $EB(3) bind to is unproven on the wire.
local function sendMoverMessage(player, messageId, ...)
    player:sendGameMessage(player, getWorldMaster(), messageId, bahamut.messageType.SYSTEM, ...)
end

-- Rows that name the opponent read it from Lua param 3.
local function sendTargetMessage(player, messageId, target, key, count)
    player:sendGameMessage(player, getWorldMaster(), messageId, bahamut.messageType.SYSTEM, key or 0, count or 0, target)
end

local function sendLogMessage(player, messageId, ...)
    player:sendGameMessage(getWorldMaster(), messageId, bahamut.messageType.SYSTEM, ...)
end

local function callJudge(player, method, ...)
    return callClientFunction(player, 'delegateCommand', getStaticActor('NegotiationJudge'), method, player, ...)
end

local function updateNegotiationWidget(player, code, p2, p3, p4, p5, p6)
    callJudge(player, 'updateNegotiationWidget', code, p2, p3, p4, p5, p6)
end

local function sendTile(player, slot, tile)
    updateNegotiationWidget(player, slot, tile.key, tile.icon, tile.value)
end

local function sendBoard(player, game)
    for slot = 1, bahamut.parley.SLOTS do
        sendTile(player, slot, game.board[slot])
    end
end

local function sendGauges(player, game)
    local parley = bahamut.parley
    updateNegotiationWidget(player, parley.update.NEGOTIATION_GAUGE, parley.GAUGE_MAX, parley.gaugeValue(game))
    updateNegotiationWidget(player, parley.update.ACHIEVEMENT_GAUGE, game.objective, parley.achievementValue(game))
end

local function sendAbilities(player, sentAbilities, open)
    updateNegotiationWidget(player, bahamut.parley.update.ABILITIES,
        open[bahamut.parley.ability.REVERSAL], open[bahamut.parley.ability.DOUBLE_DOWN],
        open[bahamut.parley.ability.SHUFFLE], open[bahamut.parley.ability.WIPE],
        open[bahamut.parley.ability.UNNAMED])
    for index = bahamut.parley.ability.REVERSAL, bahamut.parley.ability.UNNAMED do
        sentAbilities[index] = open[index]
    end
end

-- Hide every taken slot; history indexes of 6 and above scroll.
local function showPick(player, game, result)
    local parley = bahamut.parley
    for _, slot in ipairs(result.slots) do
        updateNegotiationWidget(player, parley.update.HIDE, slot, result.side, nil, true)
    end

    updateNegotiationWidget(player, parley.update.HISTORY, result.historyIndex, result.icon)
    sendGauges(player, game)
    for _, move in ipairs(result.moves) do
        updateNegotiationWidget(player, parley.update.MOVE, move.to, move.from)
    end

    for _, refill in ipairs(result.refills) do
        sendTile(player, refill.slot, refill.tile)
    end
end

local function playPlayerTurn(player, target, game, tutorial, sentAbilities)
    local parley = bahamut.parley
    if tutorial and game.turn == 1 then
        -- Retail prints tutorial panel 2 before the first turn prompt (Y_rJ4M19Bds 00:08:55).
        attentionMessage(player, bahamut.gameMessage.M40_VARIETY_TOPICS_WILL_AVAILABLE_SELECT)
    end

    sendMoverMessage(player, parley.message.YOUR_TURN)

    local open = parley.openAbilities(game)
    for index = parley.ability.REVERSAL, parley.ability.UNNAMED do
        if open[index] ~= sentAbilities[index] then
            sendAbilities(player, sentAbilities, open)
            break
        end
    end

    if open[parley.ability.DOUBLE_DOWN] or open[parley.ability.WIPE] then
        sendLogMessage(player, bahamut.gameMessage.M40_ABLE_USE_ABILITY)
    elseif parley.playerTurnNumber(game) >= parley.ABILITY_FIRST_PLAYER_TURN then
        sendLogMessage(player, bahamut.gameMessage.M40_UNABLE_USE_ABILITY_TURN)
    end

    local resume = false
    while true do
        local answer = callJudge(player, 'inputNegotiationWidget', game.turn, false, resume)
        resume = false
        if answer == nil or answer == parley.inputAnswer.ABANDON then
            sendTargetMessage(player, parley.message.END, target)
            callJudge(player, 'closeNegotiationWidget')
            return false
        elseif answer == parley.inputAnswer.TIME_UP then
            updateNegotiationWidget(player, parley.update.TIME_UP)
            if parley.skipTurn(game) then
                sendBoard(player, game)
            end

            break
        elseif type(answer) == 'number' and answer >= 1 and answer <= parley.SLOTS then
            -- The client enables empty slots too; a click on one asks again.
            if game.board[answer] ~= nil then
                local result = parley.applyPick(game, answer, parley.side.PLAYER)
                showPick(player, game, result)
                if result.doubled then
                    sendBoard(player, game)
                end

                if result.count == 1 then
                    sendMoverMessage(player, parley.message.RAISE_TOPIC, result.key)
                else
                    sendMoverMessage(player, parley.message.RAISE_TOPIC_TIMES, result.key, result.count)
                end

                sendLogMessage(player, parley.message.GAIN_POINTS, result.points)
                if result.crossedObjective then
                    sendLogMessage(player, bahamut.gameMessage.M40_WAY_VICTORY)
                end

                break
            end
        elseif type(answer) == 'number' and answer >= parley.inputAnswer.FIRST_ABILITY
            and answer <= parley.inputAnswer.LAST_ABILITY then
            local ability = answer - parley.inputAnswer.FIRST_ABILITY + parley.ability.REVERSAL
            local used = parley.useAbility(game, ability)
            if used.kind == 'doubleDown' then
                updateNegotiationWidget(player, parley.update.VALUES, nil, nil, nil, true)
                sendLogMessage(player, bahamut.gameMessage.M40_USE_DOUBLE_DOWN)
            elseif used.kind == 'wipe' then
                for _, refill in ipairs(used.refills) do
                    sendTile(player, refill.slot, refill.tile)
                end

                -- A Wipe after Double Down keeps the fresh tiles doubled on screen.
                if game.doubleDownArmed then
                    updateNegotiationWidget(player, parley.update.VALUES, nil, nil, nil, true)
                end

                sendLogMessage(player, bahamut.gameMessage.M40_USE_WIPE)
            end

            sendAbilities(player, sentAbilities, parley.openAbilities(game))
            resume = true
        end
    end

    if tutorial and game.finished then
        -- Panel 4 follows the player's last pick (Y_rJ4M19Bds 00:12:10).
        attentionMessage(player, bahamut.gameMessage.M40_TURNS_ALTERNATE_FIXED_NUMBER_ROUNDS)
    end

    return true
end

local function playOpponentTurn(player, target, game, tutorial)
    local parley = bahamut.parley
    sendTargetMessage(player, parley.message.OPPONENT_TURN, target)
    local slot = parley.opponentChoice(game)
    if slot == nil then
        parley.skipTurn(game)
        return
    end

    local result = parley.applyPick(game, slot, parley.side.OPPONENT)
    showPick(player, game, result)
    if result.count == 1 then
        sendTargetMessage(player, parley.message.OPPONENT_RAISES_TOPIC, target, result.key)
    else
        sendTargetMessage(player, parley.message.OPPONENT_RAISES_TOPIC_TIMES, target, result.key, result.count)
    end

    sendLogMessage(player, parley.message.LOSE_POINTS, result.points)
    if tutorial and game.turn == 3 then
        -- Panel 3 follows the opponent's first pick (Y_rJ4M19Bds 00:09:35).
        attentionMessage(player, bahamut.gameMessage.M40_DURING_OPPONENTS_TURN_VALUE_TOPIC)
        attentionMessage(player, bahamut.gameMessage.M40_IF_SIMILAR_TOPICS_SHARE_ROW)
    end
end

local function playParley(player, target, handler)
    local parley = bahamut.parley
    local row = handler.negotiationRow

    if callJudge(player, 'openListWidget', row, true, false, false, false, false, false, false, false, false, false) ~= 1 then
        return 'abandoned'
    end

    if callJudge(player, 'openAskWidget', row, parley.DIFFICULTY_STARS, 0, 0) ~= 1 then
        return 'abandoned'
    end

    handler.onGameStarted(player)
    local tutorial = handler.shouldShowTutorial(player)
    -- topicsFor(player) builds a per-player list; topics is the fixed fallback.
    local topics = handler.topicsFor ~= nil and handler.topicsFor(player) or handler.topics
    local game = parley.newGame({ topics = topics, seed = math.random(1, 2147483646) })

    sendTargetMessage(player, parley.message.BEGIN, target)
    callJudge(player, 'negotiationEmote', parley.SCHEDULER_ID)
    callJudge(player, 'openNegotiationWidget', row, 0, game.turns, parley.TURN_SECONDS, false, false, false, false, false)
    updateNegotiationWidget(player, parley.update.DIRECTION, nil, nil, nil, true)
    sendBoard(player, game)
    sendGauges(player, game)
    if tutorial then
        attentionMessage(player, bahamut.gameMessage.M40_PARLEYING_AGES_OLD_TRADITION_EORZEA)
        attentionMessage(player, bahamut.gameMessage.M40_THROUGH_CONVERSATION_POWER_PERSUASION_MAY)
    end

    local sentAbilities = { false, false, false, false, false }
    while not game.finished do
        if parley.isPlayerTurn(game) then
            if not playPlayerTurn(player, target, game, tutorial, sentAbilities) then
                return 'abandoned'
            end
        else
            playOpponentTurn(player, target, game, tutorial)
        end
    end

    local won = parley.isWon(game)
    if won then
        sendLogMessage(player, bahamut.gameMessage.M40_PARLEY_HAS_SUCCEEDED)
    else
        sendLogMessage(player, bahamut.gameMessage.M40_PARLEY_HAS_FAILED)
    end

    callJudge(player, 'closeNegotiationWidget')
    return won and 'won' or 'lost'
end

-- Parks only on the judge's client round trips, in the foreground slot, never on
-- a signal or a timer: the duty waiter holds the one background park, and a
-- parked command cannot transition. The result travels as a signal.
function commandObject.onEventStarted(player, commandActor, triggerName, p1, p2, p3, p4, targetActorId)
    local target = resolveTarget(player, targetActorId)
    local handler = target ~= nil and bahamut.parley.handlerFor(target.actorName) or nil
    if handler == nil then
        if target ~= nil then
            sendTargetMessage(player, bahamut.parley.message.UNABLE_TO_PARLEY, target)
        end

        player:endEvent()
        return
    end

    if not isWithinRange(player, target) then
        sendLogMessage(player, bahamut.gameMessage.M25_TOO_FAR_AWAY)
        player:endEvent()
        return
    end

    -- The client sits on the open command event until endEvent answers it, so a
    -- handler that throws must not take the answer with it (the ItemCommand rule).
    local gateOk, allowed = pcall(handler.canParley, player)
    if not gateOk or not allowed then
        sendTargetMessage(player, bahamut.parley.message.UNABLE_TO_PARLEY, target)
        player:endEvent()
        return
    end

    local played, outcome = pcall(playParley, player, target, handler)
    if not played then
        bahamut.log.error('NegotiationCommand: ' .. tostring(target.actorName) .. ' failed: ' .. tostring(outcome))
        pcall(callJudge, player, 'closeNegotiationWidget')
        outcome = 'abandoned'
    end

    pcall(handler.onGameEnded, player, outcome)
    if outcome == 'won' then
        local tutorialOk, showWinTutorial = pcall(handler.shouldShowWinTutorial, player)
        if tutorialOk and showWinTutorial then
            attentionMessage(player, bahamut.gameMessage.M40_RESULTS_COMPLETION_PROPOSED_TRADE_ACQUIRING)
        end
    end

    sendSignal('parley:' .. outcome)
    player:endEvent()
end

return commandObject
