-----------------------------------
-- Spec: Side Quest Transitions
-----------------------------------

if not (bahamut and bahamut.test and bahamut.test.questScene and bahamut.test.questScene.load) then
    dofile('scripts/tests/helpers/quest_sandbox.lua')
end

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/inventory_location.lua')
dofile('scripts/enum/inv_error.lua')
dofile('scripts/enum/bnpc_class.lua')
dofile('scripts/enum/journal_marker.lua')

describe('side quest transitions', function()
    local savedQuestReward

    before_each(function()
        savedQuestReward = bahamut.questReward
    end)

    after_each(function()
        bahamut.questReward = savedQuestReward
    end)

    local cases =
    {
        {
            name = 'A Bitter Oil to Swallow',
            file = 'A_Bitter_Oil_to_Swallow.lua',
            from = 0,
            to = 1,
            bnpcClassId = bahamut.bnpcClass.OILBUG,
        },
        {
            name = 'A Call to Arms',
            file = 'A_Call_to_Arms.lua',
            from = 0,
            to = 1,
            event = true,
            presetFlags = { 1, 2, 3, 4 },
        },
        { name = 'A Forbidden Love',         file = 'A_Forbidden_Love.lua',         from = 0, to = 1, bnpcClassId = bahamut.bnpcClass.MIRROR_ROSELET },
        { name = 'A Hypocritical Oath',      file = 'A_Hypocritical_Oath.lua',      from = 0, to = 1, bnpcClassId = bahamut.bnpcClass.ANTELOPE_DOE },
        { name = 'A Knock in the Night',     file = 'A_Knock_in_the_Night.lua',     from = 0, to = 1, bnpcClassId = bahamut.bnpcClass.CURSED_EYE },
        { name = 'A Misty Past',             file = 'A_Misty_Past.lua',             from = 0, to = 1, event = true },
        { name = 'A Slippery Stone',         file = 'A_Slippery_Stone.lua',         from = 0, to = 1, event = true },
        { name = 'A Well-Balanced Diet',     file = 'A_Well_Balanced_Diet.lua',     from = 1, to = 2, bnpcClassId = bahamut.bnpcClass.POPOTO_OPOTO },
        { name = 'Assessing the Damage',     file = 'Assessing_the_Damage.lua',     from = 0, to = 1, bnpcClassId = bahamut.bnpcClass.JETSAM_JELLY },
        { name = 'Beryl Overboard',          file = 'Beryl_Overboard.lua',          from = 0, to = 1, bnpcClassId = bahamut.bnpcClass.BERYL_CRAB },
        { name = 'Besmitten and Besmirched', file = 'Besmitten_and_Besmirched.lua', from = 0, to = 1, bnpcClassId = bahamut.bnpcClass.MOILING_MOLE },
        { name = 'Bridging the Gap',         file = 'Bridging_the_Gap.lua',         from = 0, to = 1, bnpcClassId = bahamut.bnpcClass.TOLL_PUK },
        { name = 'Call of Booty',            file = 'Call_of_Booty.lua',            from = 0, to = 1, event = true },
        { name = 'Counting Sheep',           file = 'Counting_Sheep.lua',           from = 0, to = 1, bnpcClassId = bahamut.bnpcClass.DREADWOLF },
        { name = 'Cutthroat Prices',         file = 'Cutthroat_Prices.lua',         from = 0, to = 1, event = true },
        {
            name = 'Hearing Confession',
            file = 'Hearing_Confession.lua',
            from = 0,
            to = 1,
            event = true,
            presetFlags = { 1, 2, 3 },
        },
        {
            name = 'In the Name of Science',
            file = 'In_the_Name_of_Science.lua',
            from = 0,
            to = 1,
            bnpcClassId = bahamut.bnpcClass.SABLETOOTH_SPRIGGAN,
        },
        {
            name = 'Letting Out Orions Belt',
            file = 'Letting_Out_Orions_Belt.lua',
            from = 0,
            to = 1,
            event = true,
            presetFlags = { 1, 2, 3 },
        },
        { name = 'Of Archons and Muses',  file = 'Of_Archons_and_Muses.lua',  from = 0, to = 1, event = true },
        { name = 'Prophecy Inspection',   file = 'Prophecy_Inspection.lua',   from = 0, to = 5, event = true },
        { name = 'Rustproof',             file = 'Rustproof.lua',             from = 0, to = 1, bnpcClassId = bahamut.bnpcClass.AMALJAA_DRUDGE },
        { name = 'Sanguine Studies',      file = 'Sanguine_Studies.lua',      from = 0, to = 1, bnpcClassId = bahamut.bnpcClass.AMALJAA_GRUNT },
        { name = 'Secrets Unearthed',     file = 'Secrets_Unearthed.lua',     from = 0, to = 1, event = true },
        { name = 'Sniffing Out a Profit', file = 'Sniffing_Out_a_Profit.lua', from = 0, to = 1, event = true },
        { name = 'Sour Grapes',           file = 'Sour_Grapes.lua',           from = 0, to = 1, event = true },
        {
            name = 'Spores on the Brain',
            file = 'Spores_on_the_Brain.lua',
            from = 0,
            to = 1,
            bnpcClassId = bahamut.bnpcClass.MATURE_FUNGUAR,
        },
        { name = 'Trading Tongueflaps', file = 'Trading_Tongueflaps.lua', from = 0, to = 1, event = true },
    }

    local function makeFixture()
        local rec = { transitions = {} }
        local owned = { _prog = 0, _counter = 0, _flags = {} }
        local player = { _charVars = {} }

        function owned:getCounter(index)
            assert(index == 0, 'migration fixtures use counter 0')
            return self._counter
        end
        function owned:incrementCounter(index, amount)
            assert(index == 0 and amount == 1, 'migration counters increment by one')
            self._counter = self._counter + amount
        end
        function owned:getQuestFlag(index)
            return self._flags[index] == true
        end
        function owned:setQuestFlag(index, value)
            self._flags[index] = value
        end
        function owned:transition(spec)
            assert(spec.prog and spec.journal and spec.cause,
                'every migration transition couples Prog, journal, and cause')
            assert(self._prog == spec.prog.from,
                'transition precondition should use namespaced Prog')
            self._prog = spec.prog.to
            player._charVars['Quest[' .. self._questId .. ']Prog'] = self._prog
            if spec.journal.counters then
                self._counter = spec.journal.counters[0] or self._counter
            end

            rec.transitions[#rec.transitions + 1] = spec
            return 'applied'
        end

        function player:getQuest(questId)
            owned._questId = questId
            return owned
        end
        function player:getCharVar(name)
            return self._charVars[name] or 0
        end
        function player:setCharVar(name, value)
            self._charVars[name] = value
        end
        function player:hasQuest() return true end
        function player:hasCompletedQuest() return false end
        function player:getClassLevel() return 50 end
        function player:isDiscipleOfWar() return true end
        function player:isDiscipleOfMagic() return false end
        function player:addQuest() end
        function player:completeQuest() end
        function player:setEvent() end
        function player:sendGameMessage() end
        function player:getItemPackage()
            return { addItem = function() end }
        end

        local env = { _G = nil, bahamut = bahamut, Quest = Quest }
        env._G = env
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next', 'select',
                'string', 'table', 'math', 'print', 'assert', 'setmetatable',
                'getmetatable', 'unpack', 'coroutine',
            }) do
            env[name] = _G[name]
        end

        env.getStaticActor = function(name) return { _actor = name } end
        env.getWorldManager = function()
            return
            {
                getActorInWorldByUniqueId = function() return nil end,
                warpToPrivateArea = function() end,
                warpToPublicArea = function() end,
            }
        end
        env.getWorldMaster = function() return {} end
        env.bahamut.questReward =
        {
            check = function() return bahamut.invError.SUCCESS end,
            grant = function() end,
        }
        env.callClientFunction = function() return 1 end
        env.attentionMessage = function() end

        return rec, owned, player, env
    end

    local function loadCase(case)
        bahamut.questDispatch.reset()
        local rec, owned, player, env = makeFixture()
        local chunk, err = loadfile('scripts/quests/side/' .. case.file)
        assert(chunk, 'failed to load ' .. case.file .. ': ' .. tostring(err))
        setfenv(chunk, env)
        bahamut.test.questScene.load(env)
        local quest = chunk()
        assert(type(quest) == 'table', case.name .. ' should return a quest')
        -- A completion reaches the handle through the dispatch record, so the
        -- fixture handle knows its quest without a getQuest call first.
        owned._questId = quest.questId
        return quest, rec, owned, player
    end

    -- An NPC entry is either a hook table or the bare action itself. A push
    -- route counts as the objective trigger for quests a region push drives.
    local function triggerAction(npcSpec, player, npc, owned)
        local trigger = npcSpec
        if not bahamut.actionParser.isAction(npcSpec) then
            if type(npcSpec) ~= 'table' then
                return nil
            end

            trigger = npcSpec.onTrigger or npcSpec.onPush
        end

        if trigger == nil then
            return nil
        end

        if type(trigger) == 'function' then
            return trigger(player, npc, owned)
        end

        return bahamut.actionParser.parseActionDef(trigger)
    end

    -- The NPC's own completion table wins, then the zone table's: the walk has
    -- to read both because unconverted quests still key completion per NPC.
    local function completionFor(npcSpec, zone, eventName)
        for _, holder in ipairs({ npcSpec, zone }) do
            local completion = type(holder) == 'table' and holder.onFinish or nil
            if type(completion) == 'table' then
                completion = completion[eventName]
            end

            if completion ~= nil then
                return completion
            end
        end

        return nil
    end

    local function findEventHandler(quest, player, owned)
        for _, section in ipairs(quest.sections or {}) do
            for zoneId, zone in pairs(section) do
                if type(zoneId) == 'number' and type(zone) == 'table' then
                    for npcName, npcSpec in pairs(zone) do
                        if npcName ~= 'onFinish' then
                            local npc = { setQuestGraphic = function() end }
                            local action = triggerAction(npcSpec, player, npc, owned)
                            if action and action.id then
                                local completion =
                                    completionFor(npcSpec, zone, action.id)
                                if completion then
                                    return completion, action.id, npc
                                end
                            end
                        end
                    end
                end
            end
        end

        error('no event completion handler found')
    end

    local function assertTransition(case)
        local quest, rec, owned, player = loadCase(case)
        owned._prog = case.from
        player._charVars['Quest[' .. quest.questId .. ']Prog'] = case.from
        if case.event then
            -- A tally quest transitions only on its last informant, so the
            -- case seeds every flag except the one the driven handler records.
            for _, bit in ipairs(case.presetFlags or {}) do
                owned._flags[bit] = true
            end

            local completion, eventName, npc = findEventHandler(quest, player, owned)
            -- Drive the handler the way the dispatch does: the provenance is a
            -- record the framework holds, never an argument content is handed.
            local previous = bahamut.quest.beginCompletion(player,
                {
                    activeQuest = owned,
                    eventName = eventName,
                    cause = 'coroutineComplete',
                })
            local ok, err = pcall(completion, player, npc, owned, eventName,
                'coroutineComplete')
            bahamut.quest.endCompletion(player, previous)
            assert(ok, case.name .. ' completion handler failed: ' .. tostring(err))
        else
            assert(quest.onKillBNpc and case.bnpcClassId,
                case.name .. ' should expose its objective kill hook')
            owned._counter = quest.OBJECTIVE_AMOUNT - 1
            quest.onKillBNpc(player, owned, case.bnpcClassId)
        end

        local spec = rec.transitions[1]
        assert(spec, case.name .. ' should record one transition')
        assert(spec.prog.from == case.from and spec.prog.to == case.to,
            case.name .. ' transition should move Prog from ' .. case.from .. ' to ' .. case.to)
        assert(spec.cause == (case.event and 'coroutineComplete' or 'immediate'),
            case.name .. ' transition should record its fixed cause')
        assert(spec.journal.phase == case.to,
            case.name .. ' transition should project the target journal phase')
        assert(quest:getProg(player) == case.to,
            case.name .. ' should expose the namespaced Prog result')
    end

    for _, case in ipairs(cases) do
        it(case.name .. ' applies its named transition', function()
            assertTransition(case)
        end)
    end

    it('keeps the Slippery Stone departure pending until accepted', function()
        local quest = loadCase({ name = 'A Slippery Stone', file = 'A_Slippery_Stone.lua' })
        local departure = quest.sections[1][bahamut.zone.GRIDANIA].Lionnellais.onTrigger
        assert(departure.id == 'processEvent_005' and departure.expectedResult == 1,
            'the client departure choice must accept before advancing the quest')
        assert(quest.sections[2][bahamut.zone.GRIDANIA] == nil,
            'after the introduction Lionnellais must return to normal boarding')
    end)

    it('uses section progressEvent actions and shared completion hooks', function()
        local seenProgressEvents = 0
        for _, case in ipairs(cases) do
            local quest = loadCase(case)
            for _, section in ipairs(quest.sections or {}) do
                for zoneId, zone in pairs(section) do
                    if type(zoneId) == 'number' and type(zone) == 'table' then
                        for npcName, handler in pairs(zone) do
                            if npcName ~= 'onFinish' and type(handler) == 'table' then
                                local event = handler
                                if not bahamut.actionParser.isAction(handler) then
                                    event = handler.onTrigger
                                end

                                if type(event) == 'table' and event.id ~= nil then
                                    seenProgressEvents = seenProgressEvents + 1
                                    assert(event._isAction == true,
                                        case.name .. ' section event should be an action')
                                end
                            end
                        end
                    end
                end
            end
        end

        assert(seenProgressEvents >= #cases,
            'wave A should expose progressEvent actions across its sections')
    end)
end)
