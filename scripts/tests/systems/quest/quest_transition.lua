-----------------------------------
-- Spec: Quest Transition
-----------------------------------

describe('quest transition contract', function()
    it('forwards the nested transition table through Quest', function()
        local received
        local activeQuest =
        {
            transition = function(_self, spec)
                received = spec
                return 'applied'
            end,
        }
        local player =
        {
            getQuest = function(_self, questId)
                assert(questId == 990001, 'Quest should resolve its quest id')
                return activeQuest
            end,
        }
        local quest = Quest:new(990001)
        local spec =
        {
            milestone = 'intro:complete',
            prog = { from = 0, to = 1 },
            journal =
            {
                phase = 2,
                flags = 4,
                counters = { [0] = 3, [2] = 9 },
            },
            cause = 'immediate',
        }

        assert(quest:transition(player, spec) == 'applied',
            'Quest transition should return the owned-quest result')
        assert(received == spec,
            'Quest transition must preserve the nested Lua callback table')
        assert(received.prog.from == 0 and received.prog.to == 1,
            'transition Prog precondition and target must survive forwarding')
        assert(received.journal.counters[2] == 9,
            'transition journal counters must survive forwarding')
    end)

    it('requires a table specification and an owned quest handle', function()
        local quest = Quest:new(990002)
        local badSpec = pcall(function()
            quest:transition({ getQuest = function() end }, 'invalid')
        end)
        assert(not badSpec, 'non-table transition specifications must fail')

        local missingOwnedQuest = pcall(function()
            quest:transition({ getQuest = function() return nil end }, {})
        end)
        assert(not missingOwnedQuest, 'missing owned quests must fail')
    end)

    it('rejects malformed explicit specifications before dispatch', function()
        local calls = 0
        local activeQuest =
        {
            transition = function()
                calls = calls + 1
                return 'applied'
            end,
        }
        local player = { getQuest = function() return activeQuest end }
        local quest = Quest:new(990042)
        local invalid =
        {
            { prog = { from = 0, to = 1 }, cause = 'immediate' },
            { milestone = 'step:done',     cause = 'immediate' },
            { milestone = 'step:done',     prog = { to = 1 },           cause = 'immediate' },
            { milestone = 'step:done',     prog = { from = 0 },         cause = 'immediate' },
            { milestone = 'step:done',     prog = { from = 0, to = 1 } },
            { milestone = 'step:done',     prog = { from = 0, to = 1 }, cause = 'invalid' },
        }

        for _, spec in ipairs(invalid) do
            assert(not pcall(function() quest:transition(player, spec) end),
                'malformed explicit transition specifications must fail')
        end

        assert(calls == 0, 'invalid specifications must not reach the owned quest')
    end)

    it('derives shorthand Prog and cause at completion time', function()
        local prog = 7
        local received = {}
        local activeQuest =
        {
            transition = function(_self, spec)
                received[#received + 1] = spec
                return 'applied'
            end,
        }
        local player =
        {
            getCharVar = function(_self, name)
                assert(name == 'Quest[990003]Prog')
                return prog
            end,
        }
        local quest = Quest:new(990003)
        local template =
        {
            milestone = 'step:complete',
            prog = { to = 8 },
            journal = { phase = 9, counters = { [0] = 2 } },
        }
        local complete = quest:transition(template)

        assert(complete(player, {}, activeQuest, 'processEvent010',
            'eventFinish') == 'applied')
        prog = 8
        assert(complete(player, {}, activeQuest, 'processEvent020',
            'coroutineComplete') == 'applied')

        assert(received[1].prog.from == 7 and received[1].prog.to == 8 and
            received[1].cause == 'eventFinish')
        assert(received[2].prog.from == 8 and received[2].prog.to == 8 and
            received[2].cause == 'coroutineComplete')
        assert(received[1] ~= received[2] and
            received[1].journal ~= received[2].journal and
            received[1].journal.counters ~= received[2].journal.counters,
            'shorthand must clone nested transition state per completion')
        assert(template.prog.from == nil and template.cause == nil,
            'shorthand must not mutate its declaration')
    end)

    it('rejects a shorthand declaration without a namespaced milestone', function()
        local quest = Quest:new(990013)

        assert(not pcall(function()
            quest:transition({ prog = { to = 1 } })
        end), 'shorthand must reject a missing milestone')
        assert(not pcall(function()
            quest:transition({ milestone = 'complete', prog = { to = 1 } })
        end), 'shorthand must reject an un-namespaced milestone')
        assert(pcall(function()
            quest:transition({ milestone = 'step:complete', prog = { to = 1 } })
        end), 'a namespaced milestone must still declare')
    end)

    it('spends a parked flow completion once and only for its character', function()
        local received = {}
        local activeQuest =
        {
            transition = function(_self, spec)
                received[#received + 1] = spec
                return 'applied'
            end,
        }
        local function makePlayer(characterId)
            return
            {
                getID = function() return characterId end,
                getCharVar = function() return 4 end,
            }
        end
        local quest = Quest:new(990014)
        local complete = quest:transition(
            {
                milestone = 'tutorial:complete',
                prog = { to = 10 },
                journal = { phase = 10 },
            })

        local player = makePlayer(0x401)
        bahamut.quest.armCompletion(player, activeQuest, 'coroutineComplete')
        assert(complete(player) == 'applied',
            'an armed completion carries its own handle and cause')
        assert(received[1].cause == 'coroutineComplete' and
            received[1].prog.from == 4 and received[1].prog.to == 10,
            'the armed provenance reaches the engine unchanged')
        assert(not pcall(complete, player),
            'an armed completion is spent by the transition that reads it')

        bahamut.quest.armCompletion(makePlayer(0x402), activeQuest,
            'coroutineComplete')
        assert(not pcall(complete, player),
            "another character's completion is never borrowed")
        assert(#received == 1, 'no further transition may reach the engine')
        bahamut.quest.resetCompletions()
    end)

    it('rejects shorthand outside completion ownership', function()
        local quest = Quest:new(990004)
        local complete = quest:transition(
            {
                milestone = 'step:complete',
                prog = { to = 1 },
            })
        local activeQuest =
        {
            transition = function()
                error('invalid completion context must not transition')
            end,
        }
        local player = { getCharVar = function() return 0 end }

        assert(not pcall(complete, player, {}, activeQuest, 'talkDefault', nil))
        assert(not pcall(complete, player, {}, activeQuest, 'talkDefault',
            'immediate'))
        assert(not pcall(function()
            quest:transition(
                {
                    milestone = 'step:complete',
                    prog = { from = 0, to = 1 },
                })
        end), 'shorthand must reject an explicit from value')
        assert(not pcall(function()
            quest:transition(
                {
                    milestone = 'step:complete',
                    prog = { to = 1 },
                    cause = 'eventFinish',
                })
        end), 'shorthand must reject an explicit cause')
    end)

    it('requires journal.phase when prog.to lands on a declared phase', function()
        local quest = Quest:new(990040)
        quest.phases = { [5] = { enpcs = { { enpc = 1 } } } }

        assert(not pcall(function()
            quest:transition(
                {
                    milestone = 'step:five',
                    prog = { to = 5 },
                })
        end), 'a prog.to matching a declared phases entry must require journal.phase')

        assert(pcall(function()
            quest:transition(
                {
                    milestone = 'step:five',
                    prog = { to = 5 },
                    journal = { phase = 5 },
                })
        end), 'declaring journal.phase alongside a matching phases entry must pass')

        -- The explicit two-argument form runs the same check.
        local activeQuest = { transition = function() return 'applied' end }
        local player = { getQuest = function() return activeQuest end }
        assert(not pcall(function()
            quest:transition(player,
                {
                    milestone = 'step:five',
                    prog = { to = 5 },
                })
        end), 'the explicit form must require journal.phase for the same phase-bearing prog.to')
    end)

    it('leaves a prog value with no phases entry free of the journal.phase requirement', function()
        -- Court in the Sands' shape: prog 12-15 all land inside phase 15, so
        -- only prog.to == 15 is a declared phases key and needs journal.phase.
        local quest = Quest:new(990041)
        quest.phases = { [15] = { enpcs = { { enpc = 1 } } } }

        assert(pcall(function()
            quest:transition(
                {
                    milestone = 'step:twelve',
                    prog = { to = 12 },
                })
        end), 'a prog.to with no phases entry must not require journal.phase')
    end)
end)
