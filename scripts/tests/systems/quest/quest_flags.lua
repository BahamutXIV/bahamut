-----------------------------------
-- Spec: Quest Flags
-----------------------------------

describe('named quest flag CharVars', function()
    -- A shared vars table stands in for the saved CharVar store: two
    -- handles built over the same table are two lookups of the same
    -- character, the way production hands out a fresh handle per lookup.
    local function activeQuest(characterId, vars)
        vars = vars or {}
        local calls = {}
        return
            {
                characterId = characterId or 0x100,
                getCharVar = function(_, name) return vars[name] or 0 end,
                setCharVar = function(_, name, value) vars[name] = value end,
                incrementCharVar = function(self, name, delta)
                    self:setCharVar(name, self:getCharVar(name) + delta)
                end,
                getQuestFlag = function() return false end,
                setQuestFlag = function() end,
                clearQuestData = function() calls[#calls + 1] = 'clearQuestData' end,
                updateENpcs = function() calls[#calls + 1] = 'enpcs' end,
            }, vars, calls
    end

    it('a flag write is saved through a fresh handle with no flush', function()
        local quest = Quest:new(990007)
        quest.flags = { STARTED_TALK_TUT = 0, MINITUT_DONE1 = 4 }
        local vars = {}
        local owned, _, calls = activeQuest(0x100, vars)

        assert(quest:setFlag(owned, 'MINITUT_DONE1', true))
        assert(vars['Quest[990007]MINITUT_DONE1'] == 1,
            'the write must land under the quest-prefixed CharVar name')
        assert(table.concat(calls, ',') == '',
            'the write must reach the store without a saveData/flush call')

        -- A fresh handle is a second lookup of the same character: reading
        -- through it, not the handle the write went through, is the guard
        -- that would fail if the write only lived on a batched local copy.
        local fresh = activeQuest(0x100, vars)
        assert(quest:getFlag(fresh, 'MINITUT_DONE1') == true,
            'a fresh handle must read the saved write back with no flush')
    end)

    it('clearQuestData and the abandon-path reset both zero every declared flag', function()
        local quest = Quest:new(990015)
        quest.flags = { DONE = 0, ALSO_DONE = 1 }
        local vars = {}
        local owned = activeQuest(0x100, vars)

        assert(quest:setFlag(owned, 'DONE', true))
        assert(quest:setFlag(owned, 'ALSO_DONE', true))

        quest:clearQuestData(owned)
        assert(quest:getFlag(owned, 'DONE') == false and
            quest:getFlag(owned, 'ALSO_DONE') == false,
            'clearQuestData must zero every declared flag')

        -- Abandon and completion tombstone the row before the framework can
        -- reach it, so that reset goes through the player instead; a plain
        -- player-shaped stand-in with getCharVar/setCharVar exercises the
        -- same path clearFlags takes there.
        local playerVars = {}
        local player =
        {
            getCharVar = function(_, name) return playerVars[name] or 0 end,
            setCharVar = function(_, name, value) playerVars[name] = value end,
        }
        player:setCharVar(quest.varPrefix .. 'DONE', 1)
        quest:clearFlags(player)
        assert(player:getCharVar(quest.varPrefix .. 'DONE') == 0,
            'the abandon-path reset must zero every declared flag')
    end)

    it('clearQuestData and the abandon-path reset also zero every counter slot', function()
        -- Counters piggyback on the same lifecycle reset as flags
        -- (forEachClearedVarName), so re-accepting an abandoned quest reads
        -- every counter back at 0 the same way it reads every flag at false.
        local quest = Quest:new(990021)
        quest.flags = {}
        local vars = {}
        local owned = activeQuest(0x100, vars)

        owned:setCharVar('Quest[990021]Counter0', 7)
        owned:setCharVar('Quest[990021]Counter3', 3)

        quest:clearQuestData(owned)
        assert(owned:getCharVar('Quest[990021]Counter0') == 0 and
            owned:getCharVar('Quest[990021]Counter3') == 0,
            'clearQuestData must zero every counter slot')

        local playerVars = {}
        local player =
        {
            getCharVar = function(_, name) return playerVars[name] or 0 end,
            setCharVar = function(_, name, value) playerVars[name] = value end,
        }
        player:setCharVar('Quest[990021]Counter1', 5)
        quest:clearFlags(player)
        assert(player:getCharVar('Quest[990021]Counter1') == 0,
            'the abandon-path reset must zero every counter slot')
    end)

    it('clearFlags reaches the whole Quest[<id>] prefix when the player answers clearVarsWithPrefix', function()
        local quest = Quest:new(990025)
        quest.flags = { DONE = 0 }
        local vars = {}
        local seenPrefix
        local player =
        {
            getCharVar = function(_, name) return vars[name] or 0 end,
            setCharVar = function(_, name, value) vars[name] = value end,
            clearVarsWithPrefix = function(_, prefix)
                seenPrefix = prefix
                for name in pairs(vars) do
                    if name:sub(1, #prefix) == prefix then
                        vars[name] = nil
                    end
                end
            end,
        }
        vars['Quest[990025]DONE'] = 1
        vars['Quest[990025]Prog'] = 5
        vars['Quest[990025]Milestone:a:b'] = 1
        vars['Quest[990025]Counter0'] = 3

        quest:clearFlags(player)
        assert(seenPrefix == 'Quest[990025]',
            'clearFlags must call clearVarsWithPrefix with the quest CharVar prefix')
        assert(vars['Quest[990025]DONE'] == nil and vars['Quest[990025]Prog'] == nil and
            vars['Quest[990025]Milestone:a:b'] == nil and vars['Quest[990025]Counter0'] == nil,
            'clearFlags must clear flags, Prog, Milestone, and counters through one prefix call')
    end)

    it('a replayed quest re-pays its milestone reward after abandon and re-accept', function()
        -- Milestone markers reset on abandon (clearFlags -> the player's
        -- clearVarsWithPrefix), so a re-accepted quest re-pays a reward its
        -- first completion already granted. A flags/counters-only reset
        -- would leave the marker set, the second completion would read
        -- alreadyApplied, and granted would stay at 1.
        local quest = Quest:new(990026)
        quest.flags = {}
        quest.rewards = { ['step:done'] = { gil = 100 } }

        local vars = {}
        local player =
        {
            getCharVar = function(_, name) return vars[name] or 0 end,
            setCharVar = function(_, name, value) vars[name] = value end,
            clearVarsWithPrefix = function(_, prefix)
                for name in pairs(vars) do
                    if name:sub(1, #prefix) == prefix then
                        vars[name] = nil
                    end
                end
            end,
        }
        local owned =
        {
            transition = function(_, spec)
                local markerName = 'Quest[990026]Milestone:' .. spec.milestone
                if (vars[markerName] or 0) ~= 0 then
                    return 'alreadyApplied'
                end

                vars[markerName] = 1
                return 'applied'
            end,
        }

        local granted = {}
        local previous = bahamut.questReward
        bahamut.questReward = { grant = function(_, rewards) granted[#granted + 1] = rewards end }

        local ok, err = pcall(function()
            local complete = quest:transition(
                {
                    milestone = 'step:done',
                    prog = { to = 1 },
                    journal = { phase = 1 },
                })

            player:setCharVar('Quest[990026]Prog', 5)
            assert(complete(player, {}, owned, 'processEvent', 'eventFinish') == 'applied',
                'the first completion must apply and pay')
            assert(#granted == 1, 'the first completion must pay the milestone reward')

            assert(complete(player, {}, owned, 'processEvent', 'eventFinish') ==
                'alreadyApplied' and #granted == 1,
                'a replay before abandon must not pay a second time')

            quest.onAbandonQuest(player)
            assert(quest:getProg(player) == 0,
                'Prog must read 0 after abandon, so a re-accept dispatches to the prog-0 section again')

            assert(complete(player, {}, owned, 'processEvent', 'eventFinish') == 'applied',
                'a re-accepted quest must re-pay the milestone reward the abandon reset cleared')
            assert(#granted == 2, 'the re-pay must actually reach the grant path')
        end)
        bahamut.questReward = previous
        assert(ok, err)
    end)

    it('onAbandonQuest always clears counters before re-accept, mirroring flags', function()
        local quest = Quest:new(990022)
        quest.flags = {}
        local playerVars = {}
        local player =
        {
            getCharVar = function(_, name) return playerVars[name] or 0 end,
            setCharVar = function(_, name, value) playerVars[name] = value end,
        }
        player:setCharVar('Quest[990022]Counter2', 9)

        quest.onAbandonQuest(player)
        assert(player:getCharVar('Quest[990022]Counter2') == 0,
            'the default abandon hook must clear counters, so a re-accept reads 0')
    end)

    it('onAbandonQuest and onCompleteQuest always clear before any declared handler runs', function()
        local quest = Quest:new(990018)
        quest.flags = { DONE = 0 }
        local playerVars = {}
        local player =
        {
            getCharVar = function(_, name) return playerVars[name] or 0 end,
            setCharVar = function(_, name, value) playerVars[name] = value end,
        }
        player:setCharVar(quest.varPrefix .. 'DONE', 1)

        -- A quest that never declares onAbandonQuest still gets the reset:
        -- the hook is synthesized by Quest.__index, not stored on the
        -- table, so a missing declaration cannot skip it.
        quest.onAbandonQuest(player)
        assert(player:getCharVar(quest.varPrefix .. 'DONE') == 0,
            'the default abandon hook must clear even without a declared handler')

        player:setCharVar(quest.varPrefix .. 'DONE', 1)
        local seenAt
        quest.onCompleteQuest = function(callbackPlayer)
            seenAt = callbackPlayer:getCharVar(quest.varPrefix .. 'DONE')
        end
        quest.onCompleteQuest(player)
        assert(seenAt == 0,
            'a declared handler must observe the reset, not race ahead of it')
    end)

    it('a flag write and a transition land independently: no flags word to desync', function()
        local quest = Quest:new(990019)
        quest.flags = { DONE = 0 }
        local vars = {}
        local owned = activeQuest(0x100, vars)
        local transitioned = false
        owned.transition = function()
            transitioned = true
            return 'applied'
        end

        assert(quest:setFlag(owned, 'DONE', true))
        assert(owned:transition({}) == 'applied')
        assert(transitioned and quest:getFlag(owned, 'DONE') == true,
            'both the flag write and the transition must land')
        -- A phase write cannot leave a stale flags word behind: there is no
        -- flags word in this store. getFlag never reads vars.questFlags,
        -- only the named CharVar, so that class of desync cannot arise by
        -- construction.
        assert(vars.questFlags == nil,
            'no code path may write a whole-word flags field into the CharVar store')
    end)

    it('rejects invalid declarations and unknown names', function()
        local quest = Quest:new(990008)
        local owned = activeQuest()

        quest.flags = { GOOD = 0, ALSO_GOOD = 0 }
        assert(not pcall(function() quest:getFlag(owned, 'GOOD') end),
            'duplicate declared bits must fail')
        quest.flags = { badName = 0 }
        assert(not pcall(function() quest:getFlag(owned, 'badName') end),
            'flag names must use declaration-table identifiers')
        quest.flags = { Started_Talk = 0 }
        assert(not pcall(function() quest:getFlag(owned, 'Started_Talk') end),
            'PascalCase flag names must not carry underscores')
        quest.flags = { OpeningTalkDone = 0 }
        assert(pcall(function() quest:getFlag(owned, 'OpeningTalkDone') end),
            'PascalCase flag names are the migration target and must resolve')
        quest.flags = { GOOD = 32 }
        assert(not pcall(function() quest:getFlag(owned, 'GOOD') end),
            'flag declarations must stay inside the runtime bit range')
        quest.flags = { GOOD = 0 }
        assert(not pcall(function() quest:getFlag(owned, 'MISSING') end),
            'unknown flag names must fail')
        assert(not pcall(function() quest:setFlag(owned, 'GOOD', 1) end),
            'named flag writes require booleans')
        assert(quest:setFlag(owned, 0, true),
            'raw numeric bits remain available for irregular callers')
    end)

    it('rejects flag names that alias reserved var names', function()
        local quest = Quest:new(990009)
        local owned = activeQuest()

        quest.flags = { Prog = 0 }
        assert(not pcall(function() quest:getFlag(owned, 'Prog') end),
            'a flag named Prog would alias the progress var')
        quest.flags = { Counter2 = 0 }
        assert(not pcall(function() quest:getFlag(owned, 'Counter2') end),
            'a flag named Counter2 would alias a counter slot var')
        quest.flags = { MilestoneReached = 0 }
        assert(not pcall(function() quest:getFlag(owned, 'MilestoneReached') end),
            'a flag starting with Milestone would alias marker vars')
        quest.flags = { CounterWeight = 0 }
        assert(pcall(function() quest:getFlag(owned, 'CounterWeight') end),
            'names that merely start with Counter but are not a slot resolve')
    end)
end)
