-----------------------------------
-- Spec: Side Quest Offer Routing
-----------------------------------

if not (bahamut and bahamut.test and bahamut.test.questScene and bahamut.test.questScene.load) then
    dofile('scripts/tests/helpers/quest_sandbox.lua')
end

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/journal_marker.lua')
dofile('scripts/enum/inventory_location.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/quest_icon.lua')

describe('side quest offer routing and acceptance', function()
    local limsa = 230
    local limsaVariant = bahamut.zone.LIMSA_LOMINSA
    local gridania = 155
    local uldahVariant = bahamut.zone.ULDAH

    local function makeEnv(rec)
        local env = {}
        env._G = env
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'math', 'print', 'assert',
                'setmetatable', 'getmetatable', 'unpack',
            }) do
            env[name] = _G[name]
        end

        env.bahamut = bahamut
        env.Quest = Quest

        env.getStaticActor = function(actorName)
            return { _actor = actorName }
        end
        env.getWorldManager = function()
            return
            {
                getActorInWorldByUniqueId = function() return nil end,
            }
        end
        env.callClientFunction = function(_player, fname, ...)
            local args = { ... }
            local label = tostring(fname)
            if fname == 'delegateEvent' and args[3] then
                label = label .. ':' .. tostring(args[3])
            end

            table.insert(rec.calls, label)
            return 1
        end
        env.attentionMessage = function(_player, textId, ...)
            table.insert(rec.calls, 'attentionMessage:' .. tostring(textId))
        end
        -- Every env here runs a quest or entity chunk right after it is built.
        bahamut.test.questScene.load(env)
        return env
    end

    local function loadQuest(path, rec)
        local chunk, err = loadfile(path)
        assert(chunk, 'failed to load ' .. path .. ': ' .. tostring(err))
        setfenv(chunk, makeEnv(rec))
        local quest = chunk()
        assert(type(quest) == 'table', path .. ' should return a table')
        return quest
    end

    local function resetQuestFixtures()
        bahamut.questDispatch.reset()
        bahamut.quest._byQuestId = {}
    end

    local function loadOrder(paths)
        resetQuestFixtures()
        local rec = { calls = {} }
        for _, path in ipairs(paths) do
            loadQuest(path, rec)
        end

        return rec
    end

    local function loadSideQuestTree(paths)
        resetQuestFixtures()
        local rec = { calls = {} }
        for _, path in ipairs(paths) do
            local chunk, err = loadfile(path)
            assert(chunk, 'failed to load ' .. path .. ': ' .. tostring(err))
            setfenv(chunk, makeEnv(rec))
            bahamut._currentLoadingFile = path
            chunk()
        end

        bahamut._currentLoadingFile = nil
    end

    local function dispatchSnapshot()
        local winners = {}
        local tiedEntries = {}
        local contestedCount = 0
        for kind, registry in pairs(
            {
                offer = bahamut.questDispatch._offers,
                section = bahamut.questDispatch._sections,
            }) do
            for zoneId, byNpc in pairs(registry) do
                for npcName, bucket in pairs(byNpc) do
                    local key = kind .. ':' .. tostring(zoneId) .. ':' .. npcName
                    local selected
                    local priorities = {}
                    local quests = {}
                    for _, entry in ipairs(bucket) do
                        local previousQuest = priorities[entry.priority]
                        if previousQuest ~= nil and
                            previousQuest ~= entry.quest.questId then
                            tiedEntries[#tiedEntries + 1] = key .. '@' ..
                                tostring(entry.priority)
                        end

                        priorities[entry.priority] = entry.quest.questId
                        quests[entry.quest.questId] = true
                        if selected == nil or entry.priority > selected.priority then
                            selected = entry
                        end
                    end

                    winners[key] = selected.quest.questId
                    local questCount = 0
                    for _ in pairs(quests) do
                        questCount = questCount + 1
                    end

                    if questCount > 1 then
                        contestedCount = contestedCount + 1
                    end
                end
            end
        end

        return winners, tiedEntries, contestedCount
    end

    local function assertSameMap(expected, actual)
        for key, value in pairs(expected) do
            assert(actual[key] == value,
                key .. ' winner changed from ' .. tostring(value) ..
                ' to ' .. tostring(actual[key]))
        end

        for key in pairs(actual) do
            assert(expected[key] ~= nil, key .. ' exists only in reversed load')
        end
    end

    local function makeOwnedQuest(phase)
        return
        {
            _phase = phase or 0,
            _flags = {},
            _counterBase = {},
            _counterInc = {},
            getPhase = function(self) return self._phase end,
            nextPhase = function(self, value) self._phase = value end,
            getQuestFlag = function(self, index)
                return self._flags[index] == true
            end,
            setQuestFlag = function(self, index, value)
                self._flags[index] = value
            end,
            getCounter = function(self, counter)
                return self._counterBase[counter] or 0
            end,
            incrementCounter = function(self, counter, value)
                self._counterInc[counter] =
                    (self._counterInc[counter] or 0) + value
            end,
            saveData = function(self)
                for counter, value in pairs(self._counterInc) do
                    self._counterBase[counter] =
                        (self._counterBase[counter] or 0) + value
                end

                self._counterInc = {}
            end,
        }
    end

    local function makePlayer(zoneId, quests, completed, eventType, eventName)
        return
        {
            _charVars = {},
            getZoneId = function() return zoneId end,
            getEventType = function() return eventType or 1 end,
            getEventName = function() return eventName end,
            getCharVar = function(self, name)
                return self._charVars[name] or 0
            end,
            hasQuest = function(self, questId)
                return self._quests[questId] ~= nil
            end,
            getQuest = function(self, questId)
                return self._quests[questId]
            end,
            hasCompletedQuest = function(self, questId)
                return self._completed[questId] == true
            end,
            getClassLevel = function() return 50 end,
            isDiscipleOfWar = function() return true end,
            isDiscipleOfMagic = function() return false end,
            _quests = quests or {},
            _completed = completed or {},
        }
    end

    local function makeNpc()
        return { setQuestGraphic = function() end }
    end

    before_each(function()
        resetQuestFixtures()
    end)

    it('Food for Thought routes its emote objective in Limsa', function()
        local rec = loadOrder({ 'scripts/quests/side/Food_for_Thought.lua' })
        local activeQuest = makeOwnedQuest()
        local player = makePlayer(
            limsa,
            { [bahamut.quest.side.FOOD_FOR_THOUGHT] = activeQuest },
            {},
            3,
            'emoteDefault1')

        local route = bahamut.questDispatch.findActiveRoute(player, 'Aergwynt')
        assert(route and route.entry.quest.questId == bahamut.quest.side.FOOD_FOR_THOUGHT,
            'Food for Thought should expose its Aergwynt section in Limsa')
        assert(bahamut.questDispatch.tryRouteEvent(player, makeNpc(), 'Aergwynt'),
            'Food for Thought /psych should route in Limsa')
        assert(activeQuest:getQuestFlag(0) == true,
            'Food for Thought /psych should set the Aergwynt objective flag')

        local sawResult = false
        for _, call in ipairs(rec.calls) do
            if call == 'delegateEvent:processEventAergwynt' then
                sawResult = true
            end
        end

        assert(sawResult, 'Food for Thought should play the Aergwynt result event')
    end)

    it('Ferdillaix chooses Food for Thought by declared tier, not load order', function()
        local paths =
        {
            'scripts/quests/side/The_Tug_of_the_Whorl.lua',
            'scripts/quests/side/Food_for_Thought.lua',
        }
        loadOrder(paths)
        local player = makePlayer(limsa,
            {
                [bahamut.quest.side.FOOD_FOR_THOUGHT] = makeOwnedQuest(),
                [bahamut.quest.side.THE_TUG_OF_THE_WHORL] = makeOwnedQuest(),
            })

        local route = bahamut.questDispatch.findActiveRoute(player, 'Ferdillaix')
        assert(route and route.entry.quest.questId == bahamut.quest.side.FOOD_FOR_THOUGHT,
            'Food for Thought rank should beat Tug at Ferdillaix')

        loadOrder(
            {
                'scripts/quests/side/Food_for_Thought.lua',
                'scripts/quests/side/The_Tug_of_the_Whorl.lua',
            })
        route = bahamut.questDispatch.findActiveRoute(player, 'Ferdillaix')
        assert(route and route.entry.quest.questId == bahamut.quest.side.FOOD_FOR_THOUGHT,
            'Ferdillaix routing should not depend on quest load order')
    end)

    it('The Ultimate Prank offer appears at Nicoliaux after its prerequisite', function()
        loadOrder(
            {
                'scripts/quests/side/The_Penultimate_Prank.lua',
                'scripts/quests/side/The_Ultimate_Prank.lua',
            })

        local player = makePlayer(gridania)
        local route = bahamut.questDispatch.findOfferRoute(player, 'Nicoliaux')
        assert(route and route.entry.quest.questId == bahamut.quest.side.THE_PENULTIMATE_PRANK,
            'Nicoliaux should offer The Penultimate Prank first')

        player._completed[bahamut.quest.side.THE_PENULTIMATE_PRANK] = true
        route = bahamut.questDispatch.findOfferRoute(player, 'Nicoliaux')
        assert(route and route.entry.quest.questId == bahamut.quest.side.THE_ULTIMATE_PRANK,
            'Nicoliaux should offer The Ultimate Prank after completion')
    end)

    it('Fongho reaches A Misty Past in Lower La Noscea zone 128', function()
        loadOrder({ 'scripts/quests/side/A_Misty_Past.lua' })
        local player = makePlayer(bahamut.zone.LOWER_LA_NOSCEA)
        local route = bahamut.questDispatch.findOfferRoute(player, 'Fongho')
        assert(route and route.entry.quest.questId == bahamut.quest.side.A_MISTY_PAST,
            'Fongho should offer A Misty Past in Lower La Noscea zone 128')

        local activeQuest = makeOwnedQuest(0)
        player = makePlayer(bahamut.zone.LOWER_LA_NOSCEA,
            {
                [bahamut.quest.side.A_MISTY_PAST] = activeQuest,
            })
        route = bahamut.questDispatch.findActiveRoute(player, 'Fongho')
        assert(route and route.entry.quest.questId == bahamut.quest.side.A_MISTY_PAST,
            'Fongho should expose the phase 0 route in Lower La Noscea zone 128')
    end)

    it('field and town-variant quest offers stay reachable where the NPC stands', function()
        loadOrder(
            {
                'scripts/quests/side/A_Forbidden_Love.lua',
                'scripts/quests/side/Ore_for_an_Ore.lua',
            })

        local shroudPlayer = makePlayer(bahamut.zone.SOUTH_SHROUD, nil,
            {
                [bahamut.quest.side.EMBARRASSING_EXCERPTS] = true,
            })
        local route = bahamut.questDispatch.findOfferRoute(
            shroudPlayer, 'Ethelinda')
        assert(route and route.entry.quest.questId == bahamut.quest.side.A_FORBIDDEN_LOVE,
            'Ethelinda should offer A Forbidden Love in South Shroud zone 154')

        local uldahPlayer = makePlayer(bahamut.zone.ULDAH_209)
        route = bahamut.questDispatch.findOfferRoute(uldahPlayer, 'Pahja_Zhwan')
        assert(route and route.entry.quest.questId == bahamut.quest.side.ORE_FOR_AN_ORE,
            'Pahja Zhwan should offer Ore for an Ore in Uldah zone 209')
    end)

    it('keeps the Vkorolon offer winner independent of load order', function()
        loadOrder(
            {
                'scripts/quests/side/Waste_Not_Want_Not.lua',
                'scripts/quests/side/In_Plain_Sight.lua',
            })

        local player = makePlayer(gridania, nil,
            {
                [bahamut.quest.side.THE_USUAL_SUSPECT] = true,
            })
        local route = bahamut.questDispatch.findOfferRoute(player, 'Vkorolon')
        assert(route and route.entry.quest.questId == bahamut.quest.side.IN_PLAIN_SIGHT,
            'the later unlocked In Plain Sight offer should beat Waste Not Want Not')
    end)

    it('keeps Private Eyes offer winners independent of load order', function()
        loadOrder(
            {
                'scripts/quests/side/The_Ink_Thief.lua',
                'scripts/quests/side/Ring_of_Deceit.lua',
                'scripts/quests/side/Private_Eyes.lua',
            })

        local completed =
        {
            [bahamut.quest.side.IN_PLAIN_SIGHT] = true,
            [bahamut.quest.side.THE_USUAL_SUSPECT] = true,
            [bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN] = true,
        }
        local route = bahamut.questDispatch.findOfferRoute(
            makePlayer(limsaVariant, nil, completed), 'Mytesyn')
        assert(route and route.entry.quest.questId == bahamut.quest.side.PRIVATE_EYES,
            'Private Eyes should beat The Ink Thief at Mytesyn')

        route = bahamut.questDispatch.findOfferRoute(
            makePlayer(uldahVariant, nil, completed), 'Otopa_Pottopa')
        assert(route and route.entry.quest.questId == bahamut.quest.side.PRIVATE_EYES,
            'Private Eyes should beat Ring of Deceit at Otopa Pottopa')
    end)

    it('keeps every real quest bucket independent of file order', function()
        local sorted = {}
        local reversed = {}
        for index, path in ipairs(bahamut.test.sideQuestFiles) do
            sorted[index] = path
            reversed[#bahamut.test.sideQuestFiles - index + 1] = path
        end

        loadSideQuestTree(sorted)
        local sortedWinners, sortedTies, sortedContested = dispatchSnapshot()
        loadSideQuestTree(reversed)
        local reversedWinners, reversedTies, reversedContested = dispatchSnapshot()

        local expected =
        {
            ['section:128:fongho'] = bahamut.quest.side.A_MISTY_PAST,
            ['section:133:mytesyn'] = bahamut.quest.side.PRIVATE_EYES,
            ['section:133:sweetnix'] = bahamut.quest.side.TRADING_TONGUEFLAPS,
            ['section:133:sweetnix_rosycheeks'] = bahamut.quest.side.TRADING_TONGUEFLAPS,
            ['section:155:lonsygg'] = bahamut.quest.side.A_FORBIDDEN_LOVE,
            ['section:155:nicoliaux'] = bahamut.quest.side.IN_PLAIN_SIGHT,
            ['section:155:vkorolon'] = bahamut.quest.side.IN_PLAIN_SIGHT,
            ['section:171:papala'] = bahamut.quest.side.RUSTPROOF,
            ['section:175:otopa_pottopa'] = bahamut.quest.side.IN_PLAIN_SIGHT,
            ['section:175:thimm'] = bahamut.quest.side.A_CALL_TO_ARMS,
            ['section:206:marcette'] = bahamut.quest.side.SPORES_ON_THE_BRAIN,
            ['section:206:mestonnaux'] = bahamut.quest.side.A_WELL_BALANCED_DIET,
            ['section:206:nicoliaux'] = bahamut.quest.side.IN_PLAIN_SIGHT,
            ['section:230:ahldskyf'] = bahamut.quest.side.SNIFFING_OUT_A_PROFIT,
            ['section:230:ferdillaix'] = bahamut.quest.side.FOOD_FOR_THOUGHT,
            ['section:230:haldberk'] = bahamut.quest.side.ASSESSING_THE_DAMAGE,
            ['section:230:hasthwab'] = bahamut.quest.side.A_SLIPPERY_STONE,
            ['section:230:imania'] = bahamut.quest.side.HAVE_YOU_SEEN_MY_SON,
            ['offer:133:mytesyn'] = bahamut.quest.side.PRIVATE_EYES,
            ['offer:171:papala'] = bahamut.quest.side.SANGUINE_STUDIES,
            ['offer:206:marcette'] = bahamut.quest.side.IN_THE_NAME_OF_SCIENCE,
            ['offer:209:kopuru_fupuru'] = bahamut.quest.side.MYSTERIES_OF_THE_RED_MOON,
            ['offer:230:ahldskyf'] = bahamut.quest.side.LETTING_OUT_ORIONS_BELT,
            ['offer:155:nicoliaux'] = bahamut.quest.side.THE_PENULTIMATE_PRANK,
            ['offer:155:vkorolon'] = bahamut.quest.side.IN_PLAIN_SIGHT,
            ['offer:175:otopa_pottopa'] = bahamut.quest.side.IN_PLAIN_SIGHT,
        }

        assertSameMap(sortedWinners, reversedWinners)
        for key, questId in pairs(expected) do
            assert(sortedWinners[key] == questId,
                key .. ' no longer preserves the phase 1 winner')
        end

        assert(sortedContested == 26 and reversedContested == 26,
            'the real tree should contain exactly 26 contested buckets, got ' .. sortedContested)
        assert(#sortedTies == 0 and #reversedTies == 0,
            'real quest buckets must not contain equal-tier entries')
    end)

    it('same-name pilot NPCs do not route outside their declared zone', function()
        loadOrder(
            {
                'scripts/quests/side/Food_for_Thought.lua',
                'scripts/quests/side/The_Tug_of_the_Whorl.lua',
                'scripts/quests/side/The_Penultimate_Prank.lua',
                'scripts/quests/side/The_Ultimate_Prank.lua',
            })

        local limsaPlayer = makePlayer(limsa,
            {
                [bahamut.quest.side.FOOD_FOR_THOUGHT] = makeOwnedQuest(),
                [bahamut.quest.side.THE_TUG_OF_THE_WHORL] = makeOwnedQuest(),
            })
        local gridaniaPlayer = makePlayer(gridania,
            {
                [bahamut.quest.side.FOOD_FOR_THOUGHT] = makeOwnedQuest(),
                [bahamut.quest.side.THE_TUG_OF_THE_WHORL] = makeOwnedQuest(),
            })
        assert(bahamut.questDispatch.findActiveRoute(
                limsaPlayer, 'Ferdillaix') ~= nil,
            'Ferdillaix should route in Limsa')
        assert(bahamut.questDispatch.findActiveRoute(
                gridaniaPlayer, 'Ferdillaix') == nil,
            'Ferdillaix should not leak into Gridania')
        assert(bahamut.questDispatch.findOfferRoute(
                makePlayer(limsa), 'Nicoliaux') == nil,
            'Nicoliaux should not leak its Gridania offers into Limsa')
    end)

    it('an unmatched pilot NPC reaches deterministic default talk', function()
        local rec = { calls = {} }
        resetQuestFixtures()
        bahamut.npc.register(limsa, 'Phase1_Fallback_NPC',
            {
                defaultTalk =
                {
                    actor = 'Phase1DefaultActor',
                    eventName = 'phase1DefaultTalk',
                },
            })

        local chunk, err = loadfile('scripts/actor_templates/populace/PopulaceStandard.lua')
        assert(chunk, 'failed to load PopulaceStandard.lua: ' .. tostring(err))
        local env = makeEnv(rec)
        setfenv(chunk, env)
        local entity = chunk()
        local player = makePlayer(limsa)
        player.endEvent = function() table.insert(rec.calls, 'endEvent') end
        local npc =
        {
            actorName = 'Phase1_Fallback_NPC',
            getActorClassId = function() return 1 end,
        }

        entity.onEventStarted(player, npc)
        assert(rec.calls[1] == 'delegateEvent:phase1DefaultTalk',
            'unmatched NPC should use its registered default talk')
        assert(rec.calls[2] == 'endEvent',
            'default talk fallback should end the event deterministically')
    end)

    it('a quest-private double reaches its public twin default talk', function()
        local rec = { calls = {} }
        resetQuestFixtures()
        bahamut.npc.register(gridania, 'Twin_Test_Npc',
            {
                defaultTalk =
                {
                    actor = 'TwinDefaultActor',
                    eventName = 'twinDefaultTalk',
                },
            })

        local chunk, err = loadfile('scripts/actor_templates/populace/PopulaceStandard.lua')
        assert(chunk, 'failed to load PopulaceStandard.lua: ' .. tostring(err))
        local env = makeEnv(rec)
        setfenv(chunk, env)
        local entity = chunk()
        local player = makePlayer(gridania)
        player.endEvent = function() table.insert(rec.calls, 'endEvent') end
        local npc =
        {
            actorName = 'Man0g0_Twin_Test_Npc',
            getActorClassId = function() return 1 end,
        }

        entity.onEventStarted(player, npc)
        assert(rec.calls[1] == 'delegateEvent:twinDefaultTalk',
            'the private double should speak its twin default talk')
        assert(bahamut.npc.lookup(gridania, 'Unrelated_Twin_Test_Npc') == nil,
            'only a quest-code prefix selects the twin')
    end)
end)
