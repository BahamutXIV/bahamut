-----------------------------------
-- Quest Transition
-- Quest:transition spec validation, milestone reward admission and grant,
-- native settlement handoff, and the completion action a shorthand declares.
-----------------------------------

if not Quest then
    require('globals/interaction/quest')
end

local function cloneTransitionValue(value)
    if type(value) ~= 'table' then
        return value
    end

    local copy = {}
    for key, nested in pairs(value) do
        copy[key] = cloneTransitionValue(nested)
    end

    return copy
end

local function applyRewardTransition(quest, player, activeQuest, spec)
    local rewards = rawget(quest, 'rewards')
    local declared = rewards ~= nil and rewards[spec.milestone] or nil
    -- A step that does not complete checks only its items and key items; the rest
    -- of its reward is granted after the step.
    local checked = declared
    if not spec.complete and declared ~= nil then
        checked = nil
        if declared.items ~= nil or declared.keyItems ~= nil then
            checked = { items = declared.items, keyItems = declared.keyItems }
        end
    end

    -- A saved milestone already paid. Retrying completion needs no reward space,
    -- and a stale prog.from is left to the native precondition result.
    if checked ~= nil and quest:getCharVar(player, 'Milestone:' .. spec.milestone) == 0 and
        (spec.prog.from == nil or spec.prog.from == quest:getProg(player)) and
        bahamut.questReward.check(player, checked) ~= bahamut.invError.SUCCESS then
        return 'refused'
    end

    -- Native settlement pays and completes in one transaction after this call.
    -- A handle held across a wait goes stale when its run was replaced, and
    -- that run must not settle the replacement.
    if rawget(quest, 'settlement') == 'native' and spec.complete then
        local settlement = cloneTransitionValue(spec)
        settlement.rewards = cloneTransitionValue(declared)
        local ok, result = pcall(function()
            return activeQuest:settle(settlement)
        end)
        if ok then
            return result
        end

        if type(result) == 'table' and result.kind == 'stale_handle' then
            return 'preconditionFailed'
        end

        error(result, 0)
    end

    local result = activeQuest:transition(spec)
    if result == 'applied' and declared ~= nil then
        bahamut.questReward.grant(player, declared)
    end

    if spec.complete and (result == 'applied' or
            result == 'alreadyApplied' and player:hasQuest(quest.questId) and
            not player:hasCompletedQuest(quest.questId)) then
        player:completeQuest(quest.questId)
    end

    return result
end

-- Recorded completion supplies the omitted handle and cause.
local function completionArgs(player, activeQuest, cause)
    if cause == nil then
        local completion = bahamut.quest.takeCompletion(player)
        if completion ~= nil then
            activeQuest = activeQuest or completion.activeQuest
            cause = completion.cause
        end
    end

    assert(cause == 'eventFinish' or cause == 'coroutineComplete',
        'Quest:transition shorthand requires completion context')
    assert(activeQuest and activeQuest.transition,
        'Quest:transition shorthand requires an owned quest')
    return activeQuest, cause
end

-- Completion tables store transition actions directly.
local transitionAction = {}
transitionAction.__index = transitionAction
transitionAction._isAction = true

function transitionAction.__call(action, player, npc, activeQuest, eventName, cause)
    return action._run(player, activeQuest, cause)
end

function transitionAction:perform(player)
    return self._run(player)
end

-- A replay stops before the continuation runs.
function transitionAction:andThen(continuation)
    assert(type(continuation) == 'function',
        'Quest:transition andThen requires a function')
    local run = self._run
    return setmetatable(
        {
            _run = function(player, activeQuest, cause)
                if run(player, activeQuest, cause) ~= 'applied' then
                    return nil
                end

                return continuation(player)
            end,
        }, transitionAction)
end

-- Declared phases drive both ENpcs and journal markers. See the quest framework.
local function validateTransitionJournalPhase(quest, spec, context)
    local phases = rawget(quest, 'phases')
    if type(phases) ~= 'table' or type(spec.prog) ~= 'table' or
        spec.prog.to == nil or phases[spec.prog.to] == nil then
        return
    end

    assert(type(spec.journal) == 'table' and spec.journal.phase ~= nil,
        context .. ' prog.to ' .. tostring(spec.prog.to) ..
        ' has a declared quest.phases entry and must set journal.phase')
end

local function validateTransitionSpec(quest, spec, context, shorthand)
    assert(type(spec) == 'table', context .. ' requires a spec table')
    assert(type(spec.milestone) == 'string' and
        spec.milestone:find(':', 1, true) ~= nil,
        context .. ' requires a namespaced milestone')
    assert(type(spec.prog) == 'table' and spec.prog.to ~= nil,
        context .. ' requires prog.to')
    assert(spec.complete == nil or type(spec.complete) == 'boolean',
        context .. ' complete must be a boolean')

    if shorthand then
        assert(spec.prog.from == nil, context .. ' derives prog.from')
        assert(spec.cause == nil, context .. ' derives cause')
    else
        assert(spec.prog.from ~= nil, context .. ' requires prog.from')
        assert(spec.cause == 'immediate' or spec.cause == 'eventFinish' or
            spec.cause == 'coroutineComplete', context .. ' requires a valid cause')
    end

    validateTransitionJournalPhase(quest, spec, context)
end

-- One argument declares a completion action. Two apply an immediate change, and
-- a third passes a handle taken before a wait so a replaced run is refused.
function Quest:transition(player, spec, ownedQuest)
    if spec == nil then
        local template = player
        validateTransitionSpec(self, template, 'Quest:transition shorthand', true)

        return setmetatable(
            {
                _run = function(callbackPlayer, activeQuest, cause)
                    local owned, provenance =
                        completionArgs(callbackPlayer, activeQuest, cause)

                    local expanded = cloneTransitionValue(template)
                    expanded.prog.from = self:getProg(callbackPlayer)
                    expanded.cause = provenance
                    return applyRewardTransition(self, callbackPlayer, owned, expanded)
                end,
            }, transitionAction)
    end

    validateTransitionSpec(self, spec, 'Quest:transition', false)
    assert(player and player.getQuest,
        'Quest:transition requires a player with getQuest')
    local activeQuest = ownedQuest or player:getQuest(self.questId)
    assert(activeQuest ~= nil, 'Quest:transition requires an owned quest')
    if ownedQuest == nil then
        assert(activeQuest.transition, 'Quest:transition requires an owned quest')
    end

    return applyRewardTransition(self, player, activeQuest, spec)
end

require('globals/interaction/quest_scene')
