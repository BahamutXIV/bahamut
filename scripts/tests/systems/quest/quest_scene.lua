-----------------------------------
-- Spec: Quest Scene Helpers
-----------------------------------

if not (bahamut and bahamut.test and bahamut.test.questScene and bahamut.test.questScene.install) then
    dofile('scripts/tests/helpers/quest_sandbox.lua')
end

-- The scene and step methods on Quest, run on a stand-in definition against
-- plain fakes. One log records every client scene, event end, transition,
-- refresh and warp, so each case reads the order the method keeps.
describe('quest scene helpers', function()
    local questId = 777

    local function newHarness()
        local h =
        {
            log = {},
            client = {},
            transitions = {},
            handles = {},
            flagSubjects = {},
            flags = {},
            prog = 0,
            sameRun = true,
            meetsLevel = true,
            held = true,
            transitionResult = 'applied',
        }
        local function log(entry)
            h.log[#h.log + 1] = entry
        end

        local env = {}
        env.callClientFunction = function(player, fname, ...)
            local args = { ... }
            h.client[#h.client + 1] = { player = player, fname = fname, args = args }
            log('client ' .. tostring(args[3]))
            return h.answer
        end

        local manager =
        {
            changeZoneContent = function(_, _player, area, x, y, z, rot, flag)
                h.warpedArea = area
                log('changeZoneContent ' .. table.concat({ x, y, z, rot, flag }, ' '))
            end,
        }
        env.getWorldManager = function() return manager end
        env.bahamut =
        {
            questGraphic = { NONE = 'none' },
            quest =
            {
                isSameRun = function(_quest, _player, activeQuest, prog)
                    h.sameRunHandle = activeQuest
                    h.sameRunProg = prog
                    return h.sameRun
                end,
                refreshENpcs = function(handle)
                    h.refreshed = handle
                    log('refresh')
                end,
            },
        }

        local quest = bahamut.test.questScene.install({ questId = questId }, env)
        quest.getProg = function() return h.prog end
        quest.transition = function(_self, _player, spec, handle)
            h.transitions[#h.transitions + 1] = { spec = spec, handle = handle }
            log('transition ' .. spec.milestone)
            return h.transitionResult
        end
        quest.getFlag = function(_self, subject, flag)
            h.flagSubjects[#h.flagSubjects + 1] = subject
            return h.flags[flag] == true
        end
        quest.meetsLevelRequirement = function() return h.meetsLevel end

        local director = { startDirector = function(_, flag) log('startDirector ' .. tostring(flag)) end }
        local contentArea = { getContentDirector = function() return director end }
        quest.createContentArea = function(_self, _player, name, entrants)
            h.createdEntrants = entrants
            log('create ' .. name)
            if h.refuseCreate then
                return nil
            end

            return contentArea
        end

        local player =
        {
            getSNpcNickname = function() return 'Nick' end,
            getSNpcSkin = function() return 'Skin' end,
            getSNpcPersonality = function() return 'Pers' end,
            getSNpcCoordinate = function() return 'Coord' end,
            getInitialTown = function() return 7 end,
            endEvent = function() log('endEvent') end,
            completeQuest = function(_, id) log('completeQuest ' .. id) end,
            addDirector = function(_, added)
                h.addedDirector = added
                log('addDirector')
            end,
            setLoginDirector = function() log('setLoginDirector') end,
            kickEvent = function(_, kicked, name, flag)
                h.kickedDirector = kicked
                log('kickEvent ' .. name .. ' ' .. tostring(flag))
            end,
            getQuest = function(_, id)
                assert(id == questId, 'the held quest is looked up by this quest id')
                if not h.held then
                    return nil
                end

                local handle = { takenAt = #h.log, updateENpcs = function() log('updateENpcs') end }
                h.handles[#h.handles + 1] = handle
                return handle
            end,
        }

        h.env = env
        h.quest = quest
        h.player = player
        h.director = director
        h.contentArea = contentArea
        h.activeQuest = { name = 'activeQuest' }
        h.npc =
        {
            setQuestGraphic = function(_, _player, graphic) log('graphic ' .. tostring(graphic)) end,
        }
        return h
    end

    local function logged(h)
        return table.concat(h.log, ',')
    end

    local function joined(list, first, last)
        local parts = {}
        for i = first, last do
            parts[#parts + 1] = tostring(list[i])
        end

        return table.concat(parts, '|')
    end

    describe('delegated scenes', function()
        it('puts the companion tuple ahead of the event arguments', function()
            local h = newHarness()

            h.quest:delegateCompanion(h.player, 'owner', 'evt', 'extra')

            local call = h.client[1]
            assert(#h.client == 1 and call.fname == 'delegateEvent' and call.player == h.player,
                'the scene goes through delegateEvent for the player')
            assert(call.args[1] == h.player and call.args[2] == 'owner' and call.args[3] == 'evt',
                'the scene carries the player, the owner and the event name first')
            assert(joined(call.args, 4, 9) == 'Nick|Skin|Pers|Coord|7|extra',
                'nickname, skin, personality, coordinate and town lead the trailing argument, got '
                .. joined(call.args, 4, 9))
        end)

        it('stays silent on a nil map and on a class the map lacks, and plays a mapped class', function()
            local h = newHarness()
            local chatter = { [3] = 'mapped' }

            h.quest:delegateChatter(h.player, h.activeQuest, 3, nil)
            h.quest:delegateChatter(h.player, h.activeQuest, 4, chatter)
            assert(#h.client == 0, 'a nil map and an unmapped class play nothing')

            h.quest:delegateChatter(h.player, h.activeQuest, 3, chatter)
            assert(#h.client == 1 and h.client[1].args[2] == h.activeQuest and h.client[1].args[3] == 'mapped',
                'a mapped class plays its event on the active quest')
        end)
    end)

    describe('steps', function()
        it('writes the journal phase from journalByProg when declared, and the new prog otherwise', function()
            local h = newHarness()

            h.quest:advanceTo(h.player, 20, 'step:plain')
            local plain = h.transitions[1].spec
            assert(plain.milestone == 'step:plain' and plain.prog.from == 0 and plain.prog.to == 20,
                'the step runs from the current prog to the new one')
            assert(plain.journal.phase == 20 and plain.cause == 'coroutineComplete',
                'the journal phase equals the new prog, written as a coroutine completion')

            h.quest.journalByProg = { [20] = 5 }
            h.quest:advanceTo(h.player, 20, 'step:mapped')
            assert(h.transitions[2].spec.journal.phase == 5, 'a declared journalByProg picks the journal phase')
        end)

        it('refreshes the actor rows only when the step applied', function()
            local h = newHarness()

            assert(h.quest:advanceTo(h.player, 10, 'step:applied') == 'applied', 'the transition result comes back')
            assert(logged(h) == 'transition step:applied,refresh', 'an applied step refreshes, got ' .. logged(h))

            h.log = {}
            h.transitionResult = 'alreadyApplied'
            assert(h.quest:advanceTo(h.player, 10, 'step:again') == 'alreadyApplied', 'the result comes back')
            assert(logged(h) == 'transition step:again', 'any other result refreshes nothing, got ' .. logged(h))
        end)

        it('writes a scene run step through its handle and answers true only when it applied', function()
            local h = newHarness()

            assert(h.quest:advanceOwned(h.player, h.activeQuest, 0, 10, 4, 'owned:step') == true,
                'an applied step answers true')
            local transition = h.transitions[1]
            assert(transition.handle == h.activeQuest, 'the write goes through the scene handle')
            assert(transition.spec.prog.from == 0 and transition.spec.prog.to == 10
                and transition.spec.journal.phase == 4, 'the step carries the given prog and phase')
            assert(h.refreshed == h.activeQuest, 'the refresh reads the scene handle')

            h.transitionResult = 'refused'
            assert(h.quest:advanceOwned(h.player, h.activeQuest, 0, 10, 4, 'owned:step') == false,
                'a step that did not apply answers false')
        end)

        it('does nothing for a stale run', function()
            local h = newHarness()
            h.sameRun = false

            assert(h.quest:advanceOwned(h.player, h.activeQuest, 0, 10, 4, 'owned:step') == false,
                'a replaced run answers false')
            assert(#h.transitions == 0 and #h.log == 0, 'a replaced run writes nothing')
            assert(h.sameRunHandle == h.activeQuest and h.sameRunProg == 0, 'the guard reads the scene handle and prog')
        end)

        it('counts a queued native completion as success through a fresh handle', function()
            local h = newHarness()
            h.transitionResult = 'queued'

            assert(h.quest:advanceFresh(h.player, h.activeQuest, 0, 10, 4, 'fresh:step', true) == true,
                'a queued completion answers true')
            local transition = h.transitions[1]
            assert(transition.handle == nil, 'the write uses a fresh handle, not the scene handle')
            assert(transition.spec.complete == true and transition.spec.journal.phase == 4,
                'the step carries the completion flag and the phase')
            assert(logged(h) == 'transition fresh:step', 'a queued step refreshes nothing, got ' .. logged(h))
        end)

        it('refreshes an applied fresh step through the fresh handle', function()
            local h = newHarness()

            assert(h.quest:advanceFresh(h.player, h.activeQuest, 0, 10, 4, 'fresh:step') == true,
                'an applied step answers true')
            assert(logged(h) == 'transition fresh:step,updateENpcs', 'an applied step refreshes, got ' .. logged(h))
            assert(h.refreshed == nil, 'the refresh does not read the scene handle')
        end)
    end)

    describe('handlers', function()
        it('plays the scene, ends the event, then steps; a stale run ends the event without a step', function()
            local h = newHarness()

            h.quest:sceneStep('sceneEvt', 10, 'scene:done')(h.player, h.npc, h.activeQuest)
            assert(logged(h) == 'client sceneEvt,endEvent,transition scene:done,refresh',
                'the scene precedes the event end, which precedes the step, got ' .. logged(h))
            assert(h.sameRunProg == 0, 'the run guard reads the prog taken before the scene')

            h.log = {}
            h.transitions = {}
            h.sameRun = false
            h.quest:sceneStep('sceneEvt', 10, 'scene:done')(h.player, h.npc, h.activeQuest)
            assert(logged(h) == 'client sceneEvt,endEvent', 'a stale run does not step, got ' .. logged(h))
            assert(#h.transitions == 0, 'a stale run writes no transition')
        end)

        it('steps after the question only on the answer 1', function()
            local h = newHarness()
            local handler = h.quest:askStep('askEvt', 10, 'ask:yes')

            h.answer = 1
            handler(h.player, h.npc, h.activeQuest)
            assert(#h.transitions == 1 and h.transitions[1].spec.milestone == 'ask:yes', 'answer 1 steps')

            for _, answer in ipairs({ 2, 0, false }) do
                h.answer = answer
                handler(h.player, h.npc, h.activeQuest)
            end

            h.answer = nil
            handler(h.player, h.npc, h.activeQuest)
            assert(#h.transitions == 1, 'any other answer, or none, does not step')
            local ended = 0
            for _, entry in ipairs(h.log) do
                if entry == 'endEvent' then
                    ended = ended + 1
                end
            end

            assert(ended == 5, 'every talk ends the event, got ' .. ended)
        end)

        it('completes the quest and clears the giver marker only on an applied action', function()
            local h = newHarness()
            local result = 'applied'
            local handler = h.quest:turnIn(function() return result end)

            handler(h.player, h.npc)
            assert(logged(h) == 'completeQuest 777,graphic none',
                'an applied action completes, then clears the marker, got ' .. logged(h))

            h.log = {}
            result = 'refused'
            handler(h.player, h.npc)
            assert(#h.log == 0, 'any other result completes nothing and clears nothing')
        end)

        it('closes the reward scene before completing the run through its handle', function()
            local h = newHarness()

            h.quest:completeAfterScene('rewardEvt', 30)(h.player, h.npc, h.activeQuest)
            assert(logged(h) == 'client rewardEvt,endEvent,transition completion:event',
                'the scene and the event end precede the completion, got ' .. logged(h))
            local transition = h.transitions[1]
            assert(transition.handle == h.activeQuest, 'the completion goes through the scene handle')
            assert(transition.spec.complete == true and transition.spec.prog.from == 0
                and transition.spec.prog.to == 30 and transition.spec.journal.phase == 30
                and transition.spec.cause == 'coroutineComplete', 'the completion carries the final prog and phase')
        end)

        it('does not complete when the class no longer meets the level requirement', function()
            local h = newHarness()
            h.meetsLevel = false

            h.quest:completeAfterScene('rewardEvt', 30)(h.player, h.npc, h.activeQuest)
            assert(logged(h) == 'client rewardEvt,endEvent', 'the quest pauses, got ' .. logged(h))
            assert(#h.transitions == 0, 'a class change pays nothing')
        end)

        it('takes the handle before the scene and ends the event on both paths', function()
            local h = newHarness()

            h.quest:completeInScene('rewardEvt', 30)(h.player, h.npc, h.activeQuest)
            assert(logged(h) == 'client rewardEvt,transition completion:event,endEvent',
                'the event ends after the completion, got ' .. logged(h))
            local owned = h.handles[1]
            assert(owned.takenAt == 0, 'the handle is taken before the scene')
            assert(h.transitions[1].handle == owned and owned ~= h.activeQuest,
                'the completion goes through the handle taken first')
            assert(h.transitions[1].spec.complete == true and h.transitions[1].spec.journal.phase == 30,
                'the completion carries the final phase')

            h.log = {}
            h.transitions = {}
            h.meetsLevel = false
            h.quest:completeInScene('rewardEvt', 30)(h.player, h.npc, h.activeQuest)
            assert(logged(h) == 'client rewardEvt,endEvent', 'a refused completion still ends the event, got ' .. logged(h))
            assert(#h.transitions == 0, 'a refused completion writes nothing')
        end)
    end)

    describe('offers', function()
        it('rechecks eligibility when an offer choice resumes before adding the quest', function()
            local h = newHarness()
            h.env.getStaticActor = function(name) return name end
            local step = {}
            step.actor = function() return step end
            step.expect = step.actor
            h.quest.event = function() return step end
            h.quest.lambda = function(_self, fn) return fn end
            h.quest.sequence = function(_self, _event, fn) return fn end
            local eligible = true
            h.quest.canAcceptQuest = function(player)
                assert(player == h.player)
                return eligible
            end
            local additions = 0
            h.player.addQuest = function() additions = additions + 1 end
            h.player.getQuest = function() return h.activeQuest end
            h.quest.advanceTo = function() h.log[#h.log + 1] = 'accepted' end

            local resume = h.quest:offerStep('offerEvt', 'Giver')()
            eligible = false
            resume(h.player)
            assert(additions == 0 and #h.log == 0, 'lost eligibility must prevent acceptance')

            eligible = true
            resume(h.player)
            assert(additions == 1 and logged(h) == 'accepted')
        end)

        it('keeps the marker and skips onStart when the journal refuses the quest', function()
            local h = newHarness()
            h.env.getStaticActor = function(name) return name end
            local step = {}
            step.actor = function() return step end
            step.expect = step.actor
            h.quest.event = function() return step end
            h.quest.lambda = function(_self, fn) return fn end
            h.quest.sequence = function(_self, _event, fn) return fn end
            h.quest.onStart = function() h.log[#h.log + 1] = 'onStart' end
            h.player.addQuest = function() return false end

            h.quest:acceptOffer('offerEvt', 'Giver')(h.player, h.npc)(h.player)
            h.quest:chainOffer('offerEvt', 'Giver')()(h.player)
            assert(#h.log == 0, 'a refused add changes nothing, got ' .. logged(h))
        end)
    end)

    describe('content entry', function()
        it('creates the area, binds its director, kicks the notice and warps in that order', function()
            local h = newHarness()
            local entrants = { 55 }

            h.quest:enterContent(h.player, 'Spec_Area', { x = 1, y = 2, z = 3, rot = 4 }, entrants)
            assert(logged(h) == 'create Spec_Area,addDirector,startDirector false,setLoginDirector,'
                .. 'kickEvent noticeEvent true,changeZoneContent 1 2 3 4 16', 'entry order, got ' .. logged(h))
            assert(h.createdEntrants == entrants, 'the entrants go to the create')
            assert(h.addedDirector == h.director and h.kickedDirector == h.director, 'the area director is bound and kicked')
            assert(h.warpedArea == h.contentArea, 'the warp enters the created area')
        end)

        it('does nothing when the create is refused', function()
            local h = newHarness()
            h.refuseCreate = true

            h.quest:enterContent(h.player, 'Spec_Area', { x = 1, y = 2, z = 3, rot = 4 })
            assert(logged(h) == 'create Spec_Area', 'a refused create stops the entry, got ' .. logged(h))
        end)
    end)

    describe('lookups and routes', function()
        it('returns the held quest only while it stands at the prog', function()
            local h = newHarness()
            h.prog = 10

            local active = h.quest:getActiveAt(h.player, 10)
            assert(active ~= nil and active == h.handles[1], 'a quest at the prog is returned')
            assert(h.quest:getActiveAt(h.player, 20) == nil, 'a quest off the prog answers nil')

            h.held = false
            assert(h.quest:getActiveAt(h.player, 10) == nil, 'a quest not held answers nil')
        end)

        it('wants the required flag set and the excluded flag clear', function()
            local h = newHarness()
            local activeQuest = h.activeQuest
            local needsA = h.quest:flagCheck('A')
            local lacksB = h.quest:flagCheck(nil, 'B')
            local bothAB = h.quest:flagCheck('A', 'B')

            h.flags = { A = true }
            assert(needsA(h.player, 0, activeQuest) == true, 'a set required flag passes')
            assert(h.flagSubjects[1] == activeQuest, 'the predicate reads the active quest')
            assert(lacksB(h.player, 0, activeQuest) == true, 'a clear excluded flag passes')
            assert(bothAB(h.player, 0, activeQuest) == true, 'required set and excluded clear passes')

            h.flags = { B = true }
            assert(needsA(h.player, 0, activeQuest) == false, 'a clear required flag fails')
            assert(lacksB(h.player, 0, activeQuest) == false, 'a set excluded flag fails')
            assert(bothAB(h.player, 0, activeQuest) == false, 'a clear required flag fails with both')

            h.flags = { A = true, B = true }
            assert(bothAB(h.player, 0, activeQuest) == false, 'a set excluded flag fails with both')
        end)

        it('appends one route per id carrying the fields and returns the same list', function()
            local h = newHarness()
            local enpcs = { { enpc = 5 } }
            local fields = { talk = false, push = true }

            local result = h.quest:appendEnpcs(enpcs, { 11, 12 }, fields)
            assert(result == enpcs and #enpcs == 3, 'the given list grows and comes back')
            assert(enpcs[1].enpc == 5, 'the existing routes stay')
            for i, id in ipairs({ 11, 12 }) do
                local entry = enpcs[i + 1]
                assert(entry.enpc == id and entry.talk == false and entry.push == true,
                    'each route carries its id and the fields, a false field included')
            end

            assert(enpcs[2] ~= enpcs[3] and fields.enpc == nil, 'routes are separate tables and the fields stay unchanged')
        end)
    end)
end)
