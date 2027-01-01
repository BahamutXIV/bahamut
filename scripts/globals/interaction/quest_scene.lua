-----------------------------------
-- Quest Scene
-- Delegated client scenes and the step handlers quests build on them: the
-- shared talk, offer, turn-in and content-entry shapes. A quest file keeps its
-- own event names, milestones and hand-placed values.
-----------------------------------

if not Quest then
    require('globals/interaction/quest')
end

function Quest:delegate(player, owner, eventName, ...)
    return callClientFunction(player, 'delegateEvent', player, owner, eventName, ...)
end

-- The companion's appearance tuple leads the event's own arguments.
function Quest:delegateCompanion(player, owner, eventName, ...)
    return self:delegate(player, owner, eventName,
        player:getSNpcNickname(), player:getSNpcSkin(),
        player:getSNpcPersonality(), player:getSNpcCoordinate(), player:getInitialTown(), ...)
end

function Quest:delegateCompanionTopic(player, owner, eventName)
    return self:delegate(player, owner, eventName, player:getSNpcNickname(), player:getSNpcPersonality())
end

-- chatter maps a class id to its event. A phase or class without one stays silent.
function Quest:delegateChatter(player, activeQuest, classId, chatter)
    local eventName = chatter and chatter[classId]
    if eventName ~= nil then
        self:delegate(player, activeQuest, eventName)
    end
end

-- A step from the current prog. The journal phase equals the new prog unless the
-- quest declares quest.journalByProg. Returns the transition result.
function Quest:advanceTo(player, to, milestone)
    local journalByProg = rawget(self, 'journalByProg')
    local phase = to
    if journalByProg ~= nil then
        phase = journalByProg[to]
    end

    local result = self:transition(player,
        {
            milestone = milestone,
            prog = { from = self:getProg(player), to = to },
            journal = { phase = phase },
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        bahamut.quest.refreshENpcs(player:getQuest(self.questId))
    end

    return result
end

-- A step for the run that opened a scene, written through that scene's handle.
-- True only when it applied; false when that run is gone.
function Quest:advanceOwned(player, activeQuest, from, to, phase, milestone)
    if not bahamut.quest.isSameRun(self, player, activeQuest, from) then
        return false
    end

    local result = self:transition(player,
        {
            milestone = milestone,
            prog = { from = from, to = to },
            journal = { phase = phase },
            cause = 'coroutineComplete',
        }, activeQuest)
    if result == 'applied' then
        bahamut.quest.refreshENpcs(activeQuest)
    end

    return result == 'applied'
end

-- The scene handle guards run identity; this hook's fresh handle owns writes. A
-- native completion answers queued.
function Quest:advanceFresh(player, activeQuest, from, to, phase, milestone, complete)
    if not bahamut.quest.isSameRun(self, player, activeQuest, from) then
        return false
    end

    local result = self:transition(player,
        {
            milestone = milestone,
            prog = { from = from, to = to },
            journal = { phase = phase },
            cause = 'coroutineComplete',
            complete = complete,
        })
    if result == 'applied' then
        player:getQuest(self.questId):updateENpcs()
    end

    return result == 'applied' or result == 'queued'
end

-- A completion handler that advances and leaves the outcome NoAction.
function Quest:advanceOnFinish(milestone, phase)
    return function(player, npc, activeQuest)
        self:advanceHandler(self:advance(milestone, phase))(player, npc, activeQuest)
    end
end

-- A talk that plays one scene, ends the event, then steps while the run and prog
-- that opened the scene still stand.
function Quest:sceneStep(eventName, to, milestone)
    return function(player, npc, activeQuest)
        local progFrom = self:getProg(player)
        self:delegate(player, activeQuest, eventName)
        player:endEvent()
        if bahamut.quest.isSameRun(self, player, activeQuest, progFrom) then
            self:advanceTo(player, to, milestone)
        end
    end
end

-- The same talk for a yes/no scene: only a yes steps.
function Quest:askStep(eventName, to, milestone)
    return function(player, npc, activeQuest)
        local progFrom = self:getProg(player)
        local answer = self:delegate(player, activeQuest, eventName)
        player:endEvent()
        if answer == 1 and bahamut.quest.isSameRun(self, player, activeQuest, progFrom) then
            self:advanceTo(player, to, milestone)
        end
    end
end

-- An offer whose yes adds the quest and takes its quest:start step to prog 0.
-- Any further arguments go to the event.
function Quest:offerStep(eventName, actorName, ...)
    local eventArgs = { ... }
    return function()
        return self:sequence(
            self:event(eventName, unpack(eventArgs)):actor(getStaticActor(actorName)):expect(1),
            self:lambda(function(acceptingPlayer)
                -- Eligibility may change while the client is choosing its answer.
                if self.canAcceptQuest ~= nil and not self.canAcceptQuest(acceptingPlayer) then
                    return true
                end

                acceptingPlayer:addQuest(self.questId)
                if acceptingPlayer:getQuest(self.questId) == nil then
                    return true
                end

                self:advanceTo(acceptingPlayer, 0, 'quest:start')
                return true
            end))
    end
end

-- An offer whose yes adds the quest and clears the giver's marker. Any further
-- arguments go to the event.
function Quest:acceptOffer(eventName, actorName, ...)
    local eventArgs = { ... }
    return function(player, npc)
        return self:sequence(
            self:event(eventName, unpack(eventArgs)):actor(getStaticActor(actorName)):expect(1),
            self:lambda(function(acceptingPlayer)
                if acceptingPlayer:addQuest(self.questId) == false then
                    return true
                end

                npc:setQuestGraphic(acceptingPlayer, bahamut.questGraphic.NONE)
                return true
            end))
    end
end

-- The story offer: no question, and quest.onStart runs on the new handle.
function Quest:chainOffer(eventName, actorName)
    return function()
        return self:sequence(
            self:event(eventName):actor(getStaticActor(actorName)),
            self:lambda(function(acceptingPlayer)
                if acceptingPlayer:addQuest(self.questId, true) == false then
                    return true
                end

                self.onStart(acceptingPlayer, acceptingPlayer:getQuest(self.questId))
                return true
            end))
    end
end

-- A completion handler: action is a shorthand transition, and only an applied one
-- completes the quest and clears the giver's marker.
function Quest:turnIn(action)
    return function(player, npc)
        if action(player) == 'applied' then
            player:completeQuest(self.questId)
            npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
        end
    end
end

-- The reward scene closes first, then the same run completes while the player is
-- again admitted. A class change pauses the quest instead of paying the new class.
function Quest:completeAfterScene(eventName, to)
    return function(player, npc, activeQuest)
        local progFrom = self:getProg(player)
        self:delegate(player, activeQuest, eventName)
        player:endEvent()
        if not bahamut.quest.isSameRun(self, player, activeQuest, progFrom) or
            not self:meetsLevelRequirement(player) then
            return
        end

        self:transition(player,
            {
                milestone = 'completion:event',
                prog = { from = progFrom, to = to },
                journal = { phase = to },
                cause = 'coroutineComplete',
                complete = true,
            }, activeQuest)
    end
end

-- The same reward with the event still open while the quest completes, through a
-- handle taken before the scene.
function Quest:completeInScene(eventName, to)
    return function(player, npc, activeQuest)
        local owned = player:getQuest(self.questId)
        local progFrom = self:getProg(player)
        self:delegate(player, activeQuest, eventName)
        if not bahamut.quest.isSameRun(self, player, activeQuest, progFrom) or
            not self:meetsLevelRequirement(player) then
            player:endEvent()
            return
        end

        self:transition(player,
            {
                milestone = 'completion:event',
                prog = { from = progFrom, to = to },
                journal = { phase = to },
                cause = 'coroutineComplete',
                complete = true,
            }, owned)
        player:endEvent()
    end
end

-- Creates the named content area, binds its director and warps the player in.
-- entry is { x, y, z, rot }. A refused create does nothing.
function Quest:enterContent(player, name, entry, entrants)
    local contentArea = self:createContentArea(player, name, entrants)
    if contentArea == nil then
        return
    end

    local director = contentArea:getContentDirector()
    player:addDirector(director)
    director:startDirector(false)
    player:setLoginDirector(director)
    -- Kick must ride the warp flush; earlier delivery corrupts the notice record.
    player:kickEvent(director, 'noticeEvent', true)
    getWorldManager():changeZoneContent(player, contentArea, entry.x, entry.y, entry.z, entry.rot, 16)
end

-- The held quest while it stands at prog, or nil.
function Quest:getActiveAt(player, prog)
    local activeQuest = player:getQuest(self.questId)
    if activeQuest == nil or self:getProg(player) ~= prog then
        return nil
    end

    return activeQuest
end

-- A route predicate over quest flags: required set and excluded clear. Either may be nil.
function Quest:flagCheck(required, excluded)
    return function(_player, _prog, activeQuest)
        if required ~= nil and not self:getFlag(activeQuest, required) then
            return false
        end

        return excluded == nil or not self:getFlag(activeQuest, excluded)
    end
end

-- The quest's level gate as a predicate for row and hook fields.
function Quest:levelGate()
    return function(player)
        return self:meetsLevelRequirement(player)
    end
end

-- Route predicates on where the player stands.
function Quest:inZone(zoneId)
    return function(player)
        return player:getZoneId() == zoneId
    end
end

function Quest:outOfZone(zoneId)
    return function(player)
        return player:getZoneId() ~= zoneId
    end
end

function Quest.inPrivateArea(player)
    return player:getPrivateArea() ~= nil
end

function Quest.outOfPrivateArea(player)
    return player:getPrivateArea() == nil
end

function Quest.highestClassLevel(player)
    local highest = 0
    for _, classId in pairs(bahamut.classId) do
        highest = math.max(highest, player:getClassLevel(classId))
    end

    return highest
end

-- The door's yes or no. A no ends the event.
function Quest:askDoorMove(player)
    if callClientFunction(player, 'eventDoorMoveAsk') ~= 1 then
        player:endEvent()
        return false
    end

    return true
end

-- The companion's closing report, then the warp to Ul'dah that the reward scene
-- waits on. The quest handle is taken again after the scene.
function Quest:companionReport(player, activeQuest, eventName, landing)
    self:delegateCompanion(player, activeQuest, eventName)
    player:endEvent()
    activeQuest = player:getQuest(self.questId)
    if activeQuest == nil then
        return
    end

    self:setFlag(activeQuest, 'RewardSceneSeen', true)
    -- The warp leaves zone 181, so the notice director is minted where it lands.
    self:kickNoticeDirector(player, { zoneId = bahamut.zone.ULDAH })
    getWorldManager():changeZone(player, nil, 0, 15, landing.x, landing.y, landing.z, landing.rot, bahamut.zone.ULDAH)
end

-- Appends one route per id, each carrying fields. Returns enpcs for nesting.
function Quest:appendEnpcs(enpcs, ids, fields)
    for _, enpc in ipairs(ids) do
        local entry = { enpc = enpc }
        for key, value in pairs(fields) do
            entry[key] = value
        end

        enpcs[#enpcs + 1] = entry
    end

    return enpcs
end

-- The onStart hook for a quest whose grant has no scene of its own: it ends the
-- routed event, then takes the quest:start step to prog 0.
function Quest:startHook()
    return function(player, activeQuest)
        player:endEvent()
        local result = self:transition(player,
            {
                milestone = 'quest:start',
                prog = { from = self:getProg(player), to = 0 },
                journal = { phase = 0 },
                cause = 'coroutineComplete',
            })
        if result == 'applied' then
            bahamut.quest.refreshENpcs(activeQuest)
        end
    end
end

-- An onEventStarted hook that drops the loading veil, refreshes the ENpc icons
-- while the opened run still stands at prog, and ends the event.
function Quest:eventStartedAtProg(prog)
    return function(player, _actor)
        local activeQuest = player:getQuest(self.questId)
        if activeQuest then
            dismissNowLoadingVeil(player, activeQuest)
            if bahamut.quest.isSameRun(self, player, activeQuest, prog) then
                activeQuest:updateENpcs()
            end
        end

        player:endEvent()
    end
end

-- The same hook, refreshing whenever the fetched run is valid.
function Quest:eventStartedWhileValid()
    return function(player, _actor)
        local activeQuest = player:getQuest(self.questId)
        if activeQuest then
            dismissNowLoadingVeil(player, activeQuest)
            if activeQuest:isValid() then
                player:getQuest(self.questId):updateENpcs()
            end
        end

        player:endEvent()
    end
end

-- Class quest duty-end hook: finish the duty, advance spec.prog to spec.to and
-- warp to spec.landing. A park can outlive the run that entered the duty, so
-- each step continues only while that run is still at spec.prog.
function Quest:dutyResume(spec)
    return function(player, actor, _triggerName)
        local activeQuest = player:getQuest(self.questId)
        if activeQuest == nil then
            player:endEvent()
            return
        end

        -- questBaseRewardSeting lifts the loading veil noticeEvent armed.
        dismissNowLoadingVeil(player, activeQuest)
        player:endEvent()
        if not bahamut.quest.isSameRun(self, player, activeQuest, spec.prog) then
            return
        end

        -- The content group skips the zone-in derive, so the rows are derived here.
        activeQuest:updateENpcs()

        waitForSignal(bahamut.instance.outcomes[spec.content].winSignal)
        if not bahamut.quest.isSameRun(self, player, activeQuest, spec.prog) then
            return
        end

        kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
        if not bahamut.quest.isSameRun(self, player, activeQuest, spec.prog) then
            return
        end

        self:delegate(player, activeQuest, spec.aftermathEvent)
        if not bahamut.quest.isSameRun(self, player, activeQuest, spec.prog) or
            self:advanceTo(player, spec.to, spec.milestone) ~= 'applied' then
            return
        end

        local landing = spec.landing
        player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
        player:endEvent()
        player:getZone():contentFinished()
        getWorldManager():changeZone(player, nil, 0, 15, landing.x, landing.y, landing.z, landing.rot, spec.zone)
    end
end

-- A trigger handler that takes one step from the current prog to phase, refreshes
-- the ENpc icons and ends the event. A scene-less step has no finished event to
-- record, so it names its own cause.
function Quest:advanceAndEnd(milestone, phase)
    return function(player, _npc, _activeQuest)
        local result = self:transition(player,
            {
                milestone = milestone,
                prog = { from = self:getProg(player), to = phase },
                journal = { phase = phase },
                cause = 'coroutineComplete',
            })
        if result == 'applied' then
            self:updateENpcs(player)
        end

        player:endEvent()
    end
end
