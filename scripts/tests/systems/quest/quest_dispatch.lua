-----------------------------------
-- Spec: Quest Dispatch
-----------------------------------

describe('zone-scoped quest dispatch', function()
    local oldCallClientFunction

    local function makeOwnedQuest(phase)
        return { getPhase = function() return phase end }
    end

    local function makePlayer(spec)
        spec = spec or {}
        local quests = spec.quests or {}
        return
        {
            _quests = quests,
            hasQuest = function(self, questId) return self._quests[questId] ~= nil end,
            getQuest = function(self, questId) return self._quests[questId] end,
            getZoneId = function() return spec.zoneId or 133 end,
            getEventType = spec.eventType and function() return spec.eventType end or nil,
            getEventName = spec.eventName and function() return spec.eventName end or nil,
            getEventResult = function() return spec.eventResult end,
        }
    end

    local function makeNpc()
        return
        {
            _graphic = nil,
            setQuestGraphic = function(self, _, graphic) self._graphic = graphic end,
        }
    end

    local function makeQuest(questId, canAccept)
        return { questId = questId, canAcceptQuest = canAccept }
    end

    local function registerOffer(quest, zoneId, npcName, priority, handler)
        bahamut.questDispatch.registerOffer(
            quest,
            { priority = priority },
            zoneId,
            npcName,
            { onTrigger = handler })
    end

    before_each(function()
        bahamut.questDispatch.reset()
        bahamut.npc._byZoneId = {}
        bahamut._currentLoadingFile = nil
        oldCallClientFunction = _G.callClientFunction
    end)

    after_each(function()
        _G.callClientFunction = oldCallClientFunction
    end)

    describe('a held hook quest beside another quest on one NPC', function()
        local hookQuestId = 999101
        local classId = 999102
        local talked

        local function route(icon, sectionPriority, when, hasTopics)
            bahamut.questDispatch.reset()
            bahamut.questDispatch._topics[classId] = hasTopics and {} or nil
            local hookQuest =
            {
                questId = hookQuestId,
                onTalk = function() talked[#talked + 1] = 'hook' end,
                phases = { [5] = { enpcs = { { enpc = classId, icon = icon, when = when } } } },
            }
            local player = makePlayer({ quests = { [hookQuestId] = makeOwnedQuest(5) } })
            local other = makeQuest(999103, function() return true end)
            if sectionPriority == nil then
                registerOffer(other, 133, 'Alice', bahamut.questPriority.OFFER,
                    function() talked[#talked + 1] = 'offer' end)
            else
                player._quests[other.questId] = makeOwnedQuest(0)
                bahamut.questDispatch.registerSection(
                    other,
                    { priority = sectionPriority },
                    133,
                    'Alice',
                    { onTrigger = function() talked[#talked + 1] = 'section' end })
            end

            local npc = { getActorClassId = function() return classId end }
            local hooks = bahamut.questDispatch._engineHookQuests
            local saved = hooks[hookQuestId]
            hooks[hookQuestId] = hookQuest
            talked = {}
            local ok, err = pcall(bahamut.questDispatch.tryRouteEvent, player, npc, 'Alice')
            hooks[hookQuestId] = saved
            assert(ok, err)
            return table.concat(talked, ',')
        end

        it('answers a marked talk ahead of offers and lower sections', function()
            assert(route(bahamut.questIcon.MAP) == 'hook')
            assert(route(bahamut.questIcon.MAP, bahamut.questPriority.DEFAULT) == 'hook')
            assert(route(bahamut.questIcon.PLATE, bahamut.questPriority.FALLBACK) == 'hook')
        end)

        it('leaves a class with topics to its menu', function()
            assert(route(bahamut.questIcon.MAP, nil, nil, true) == 'offer')
        end)

        it('yields to an active section', function()
            assert(route(bahamut.questIcon.MAP, bahamut.questPriority.ACTIVE) == 'section')
        end)

        it('leaves an unmarked talk as the final fallback', function()
            assert(route(bahamut.questIcon.NONE) == 'offer')
            assert(route(bahamut.questIcon.NONE, bahamut.questPriority.DEFAULT) == 'section')
            assert(route(bahamut.questIcon.MAP, nil, false) == 'offer')
        end)
    end)

    it('requires numeric zone maps and rejects the old npcs key', function()
        local quest = Quest:new(999001)
        local ok = pcall(function()
            quest:addOffer({ npcs = { Alice = {} } })
        end)
        assert(not ok, 'the old npcs key must be rejected')

        quest:addOffer({ [133] = { Alice = {} } })
        assert(#bahamut.questDispatch._offers[133].alice == 1,
            'zone map should register a folded NPC bucket')
    end)

    it('accumulates section and offer wiring across repeated Quest calls', function()
        local quest = Quest:new(999018)
        quest:addSection({ priority = bahamut.questPriority.DEFAULT, [bahamut.zone.LIMSA_LOMINSA] = { Alice = { onTrigger = function() end } } })
        quest:addSection({ priority = bahamut.questPriority.OFFER, [bahamut.zone.LIMSA_LOMINSA] = { Alice = { onTrigger = function() end } } })
        quest:addOffer({ priority = bahamut.questPriority.DEFAULT, [bahamut.zone.LIMSA_LOMINSA] = { Carol = { onTrigger = function() end } } })
        assert(#bahamut.questDispatch._sections[133].alice == 2)
        assert(#bahamut.questDispatch._offers[133].carol == 1)
        assert(#quest.sections == 2 and #quest.offers == 1)
    end)

    it('routes a later higher-tier offer', function()
        local fired
        registerOffer(makeQuest(999002, function() return true end), 133, 'Liam',
            bahamut.questPriority.FALLBACK,
            function() fired = 'low' end)
        registerOffer(makeQuest(999003, function() return true end), 133, 'Liam',
            bahamut.questPriority.ACTIVE,
            function() fired = 'high' end)
        assert(bahamut.questDispatch.tryRouteEvent(makePlayer(), makeNpc(), 'Liam'))
        assert(fired == 'high', 'higher tier should win regardless of registration order')
    end)

    it('routes the higher-tier section when phases overlap', function()
        local fired
        local quest = makeQuest(999025)
        bahamut.questDispatch.registerSection(
            quest, { priority = bahamut.questPriority.DEFAULT, check = function() return true end }, 133, 'RankedSection',
            { onTrigger = function() fired = 'low' end })
        bahamut.questDispatch.registerSection(
            quest, { priority = bahamut.questPriority.ACTIVE, check = function() return true end }, 133, 'RankedSection',
            { onTrigger = function() fired = 'high' end })
        assert(bahamut.questDispatch.tryRouteEvent(
            makePlayer({ quests = { [999025] = makeOwnedQuest(0) } }),
            makeNpc(), 'RankedSection'))
        assert(fired == 'high')
    end)

    it('honors offer eligibility and explicit offer checks', function()
        local fired
        local quest = makeQuest(999015, function() return false end)
        registerOffer(quest, 133, 'Eligibility', bahamut.questPriority.DEFAULT,
            function() fired = true end)
        assert(not bahamut.questDispatch.tryRouteEvent(makePlayer(), makeNpc(), 'Eligibility'))
        bahamut.questDispatch.reset()
        quest.canAcceptQuest = function() return true end
        bahamut.questDispatch.registerOffer(
            quest, { priority = bahamut.questPriority.DEFAULT, check = function() return false end }, 133,
            'Eligibility', { onTrigger = function() fired = true end })
        assert(not bahamut.questDispatch.tryRouteEvent(makePlayer(), makeNpc(), 'Eligibility'))
        assert(fired == nil)
    end)

    it('honors section phase checks and passes the owned quest', function()
        local phase
        local quest = makeQuest(999016)
        bahamut.questDispatch.registerSection(
            quest,
            { priority = bahamut.questPriority.DEFAULT, check = function(_, owned) return owned:getPhase() == 2 end },
            133,
            'PhaseNpc',
            { onTrigger = function(_, _, owned) phase = owned:getPhase() end })
        assert(not bahamut.questDispatch.tryRouteEvent(
            makePlayer({ quests = { [999016] = makeOwnedQuest(1) } }), makeNpc(), 'PhaseNpc'))
        assert(bahamut.questDispatch.tryRouteEvent(
            makePlayer({ quests = { [999016] = makeOwnedQuest(2) } }), makeNpc(), 'PhaseNpc'))
        assert(phase == 2)
    end)

    it('does not route a section without the quest or when its check fails', function()
        local fired
        local quest = makeQuest(999019)
        bahamut.questDispatch.registerSection(
            quest,
            { priority = bahamut.questPriority.DEFAULT, check = function() return false end },
            133,
            'SectionNegative',
            { onTrigger = function() fired = true end })
        assert(not bahamut.questDispatch.tryRouteEvent(makePlayer(), makeNpc(), 'SectionNegative'))
        assert(not bahamut.questDispatch.tryRouteEvent(
            makePlayer({ quests = { [999019] = makeOwnedQuest(0) } }),
            makeNpc(), 'SectionNegative'))
        assert(fired == nil)
    end)

    it('routes event kinds to their dedicated handlers', function()
        local fired
        local quest = makeQuest(999017)
        bahamut.questDispatch.registerSection(quest, { priority = bahamut.questPriority.DEFAULT }, 133, 'Kinds',
            {
                onTrigger = function() fired = 'trigger' end,
                onPush = function() fired = 'push' end,
                onEmote = function(_, _, _, name) fired = 'emote:' .. name end,
            })
        assert(bahamut.questDispatch.tryRouteEvent(
            makePlayer({ zoneId = 133, eventType = 2, quests = { [999017] = makeOwnedQuest(0) } }),
            makeNpc(), 'Kinds'))
        assert(fired == 'push')
        assert(bahamut.questDispatch.tryRouteEvent(
            makePlayer({ zoneId = 133, eventType = 3, eventName = 'emoteDefault1', quests = { [999017] = makeOwnedQuest(0) } }),
            makeNpc(), 'Kinds'))
        assert(fired == 'emote:emoteDefault1')
    end)

    it('routes talk events and legacy players to onTrigger', function()
        local fired
        local quest = makeQuest(999020)
        bahamut.questDispatch.registerSection(quest, { priority = bahamut.questPriority.DEFAULT }, 133, 'TalkNpc',
            {
                onTrigger = function() fired = 'talk' end,
                onEmote = function() fired = 'emote' end,
            })
        local owned = { [999020] = makeOwnedQuest(0) }
        assert(bahamut.questDispatch.tryRouteEvent(
            makePlayer({ eventType = 1, quests = owned }), makeNpc(), 'TalkNpc'))
        assert(fired == 'talk')
        fired = nil
        local legacy = makePlayer({ quests = owned })
        assert(bahamut.questDispatch.tryRouteEvent(legacy, makeNpc(), 'TalkNpc'))
        assert(fired == 'talk')
    end)

    it('does not route a talk-only handler for emote events', function()
        local fired
        local quest = makeQuest(999021)
        bahamut.questDispatch.registerSection(quest, { priority = bahamut.questPriority.DEFAULT }, 133, 'TalkOnly',
            {
                onTrigger = function() fired = true end,
            })
        assert(not bahamut.questDispatch.tryRouteEvent(
            makePlayer({ eventType = 3, quests = { [999021] = makeOwnedQuest(0) } }),
            makeNpc(), 'TalkOnly'))
        assert(fired == nil)
    end)

    it('routes an emote offer with its event name', function()
        local fired
        local quest = makeQuest(999022, function() return true end)
        bahamut.questDispatch.registerOffer(quest, { priority = bahamut.questPriority.DEFAULT }, 133, 'OfferEmote',
            {
                onEmote = function(_, _, _, eventName) fired = eventName end,
            })
        assert(bahamut.questDispatch.tryRouteEvent(
            makePlayer({ eventType = 3, eventName = 'emoteDefault1' }),
            makeNpc(), 'OfferEmote'))
        assert(fired == 'emoteDefault1')
    end)

    it('defaults semantic tiers, orders them, and accepts tied tiers at registration', function()
        local priority = bahamut.questPriority
        assert(priority.FALLBACK == 1 and priority.DEFAULT == 10 and
            priority.OFFER == 20 and priority.ACTIVE == 50,
            'quest dispatch tiers should expose the four used role ranks')
        assert(priority.TURN_IN == nil and priority.CHAIN_HANDOFF == nil,
            'unused semantic tiers should not invite cargo-cult declarations')

        local fired
        registerOffer(makeQuest(999004, function() return true end), 133,
            'Ranked', nil, function() fired = 'default' end)
        assert(bahamut.questDispatch._offers[133].ranked[1].priority == priority.DEFAULT,
            'omitted priority should use the default semantic tier')
        registerOffer(makeQuest(999005, function() return true end), 133,
            'Ranked', priority.ACTIVE, function() fired = 'active' end)
        assert(bahamut.questDispatch.tryRouteEvent(makePlayer(), makeNpc(), 'Ranked'))
        assert(fired == 'active', 'higher semantic tier should win regardless of registration order')

        local defaultTie = pcall(function()
            registerOffer(makeQuest(999006, function() return true end), 133,
                'Ranked', nil, function() end)
        end)
        local tied = pcall(function()
            registerOffer(makeQuest(999007, function() return true end), 133,
                'Ranked', priority.ACTIVE, function() end)
        end)
        assert(defaultTie,
            'distinct quests may share an omitted default tier at registration')
        assert(tied, 'a tied semantic tier may register; only a simultaneous match errors')
        local invented = pcall(function()
            registerOffer(makeQuest(999010, function() return true end), 133,
                'InventedTier', math.huge, function() end)
        end)
        assert(not invented, 'unnamed numeric ranks must fail registration')

        local sharedIdFirst = Quest:new(999009)
        sharedIdFirst.canAcceptQuest = function() return true end
        local sharedIdSecond = Quest:new(999009)
        sharedIdSecond.canAcceptQuest = function() return true end
        registerOffer(sharedIdFirst, 133, 'Shared', nil, function() end)
        local sharedId = pcall(function()
            registerOffer(sharedIdSecond, 133, 'Shared', nil, function() end)
        end)
        assert(sharedId,
            'distinct entities sharing a quest id may still share a tier at registration')

        local oneQuest = makeQuest(999008, function() return true end)
        registerOffer(oneQuest, 133, 'Phased', nil, function() end)
        local repeatedQuest = pcall(function()
            registerOffer(oneQuest, 133, 'Phased', nil, function() end)
        end)
        assert(repeatedQuest,
            'one quest may reuse a tier for mutually exclusive phase checks')
    end)

    it('rejects non-string NPC names at registration', function()
        local ok = pcall(function()
            registerOffer(makeQuest(999009, function() return true end),
                133, 42, nil, function() end)
        end)
        assert(not ok, 'NPC names must remain non-empty strings')
    end)

    it('routes the same canonical NPC independently by zone', function()
        local fired
        registerOffer(makeQuest(999008, function() return true end), 133,
            'Twin-Npc', bahamut.questPriority.DEFAULT,
            function() fired = 'limsa' end)
        registerOffer(makeQuest(999009, function() return true end), 155,
            'Twin_Npc', bahamut.questPriority.DEFAULT,
            function() fired = 'gridania' end)
        bahamut.questDispatch.tryRouteEvent(makePlayer({ zoneId = 155 }), makeNpc(), 'TWIN-NPC')
        assert(fired == 'gridania', 'zone 155 should route its own canonical NPC bucket')
        bahamut.questDispatch.tryRouteEvent(makePlayer({ zoneId = 133 }), makeNpc(), 'twin_npc')
        assert(fired == 'limsa', 'zone 133 should route its own canonical NPC bucket')
    end)

    it('keeps section routing ahead of offer routing', function()
        local fired
        local sectionQuest = makeQuest(999010)
        bahamut.questDispatch.registerSection(
            sectionQuest, { priority = bahamut.questPriority.DEFAULT }, 133, 'Shared',
            { onTrigger = function() fired = 'section' end })
        registerOffer(makeQuest(999011, function() return true end), 133,
            'Shared', bahamut.questPriority.DEFAULT,
            function() fired = 'offer' end)
        local player = makePlayer({ quests = { [999010] = makeOwnedQuest(0) } })
        assert(bahamut.questDispatch.tryRouteEvent(player, makeNpc(), 'shared'))
        assert(fired == 'section', 'active section must be considered before offers')
    end)

    it('uses canonical lookup without iterating raw names', function()
        bahamut.npc.register(133, 'Case-Npc', { marker = 'canonical' })
        local entity = bahamut.npc.lookup(133, 'case_npc')
        assert(entity and entity.marker == 'canonical',
            'folded lookup should resolve through the canonical zone key')
    end)

    it('clears source entries across nested zone registries', function()
        bahamut._currentLoadingFile = 'scripts/quests/side/source.lua'
        registerOffer(makeQuest(999012, function() return true end), 133,
            'ClearMe', bahamut.questPriority.DEFAULT, function() end)
        registerOffer(makeQuest(999013, function() return true end), 155,
            'ClearMe', bahamut.questPriority.OFFER, function() end)
        bahamut._currentLoadingFile = nil
        assert(bahamut.questDispatch.clearFromSource('scripts/quests/side/source.lua') == 2)
        assert(bahamut.questDispatch._offers[133] == nil)
        assert(bahamut.questDispatch._offers[155] == nil)
    end)

    it('applies spawn graphics only from the concrete zone', function()
        local quest = makeQuest(999014)
        bahamut.questDispatch.registerSection(
            quest, { priority = bahamut.questPriority.DEFAULT }, 133, 'GraphicNpc',
            { onSpawnGraphic = 0x4 })
        local npc = makeNpc()
        assert(bahamut.questDispatch.applySpawnGraphic(
            makePlayer({ zoneId = 155, quests = { [999014] = makeOwnedQuest(0) } }),
            npc, 'GraphicNpc') == false)
        assert(npc._graphic == 0x0)
        assert(bahamut.questDispatch.applySpawnGraphic(
            makePlayer({ zoneId = 133, quests = { [999014] = makeOwnedQuest(0) } }),
            npc, 'GraphicNpc') == true)
        assert(npc._graphic == 0x4)
    end)

    it('applies offer graphics, clears unmatched graphics, and keeps decorative sections', function()
        local offerQuest = makeQuest(999023, function() return true end)
        bahamut.questDispatch.registerOffer(
            offerQuest, { priority = bahamut.questPriority.DEFAULT }, 133, 'OfferGraphic', { onSpawnGraphic = 0x2 })
        local npc = makeNpc()
        assert(bahamut.questDispatch.applySpawnGraphic(
            makePlayer(), npc, 'OfferGraphic'))
        assert(npc._graphic == 0x2)
        assert(not bahamut.questDispatch.applySpawnGraphic(makePlayer(), npc, 'UnknownGraphic'))
        assert(npc._graphic == 0x0)
        local templateNpc = makeNpc()
        assert(not bahamut.questDispatch.applySpawnGraphic(
            makePlayer(), templateNpc, 'UnknownGraphic', false))
        assert(templateNpc._graphic == nil,
            'default templates must not emit unmatched marker clears')

        local unmarkedQuest = makeQuest(999046)
        bahamut.questDispatch.registerSection(
            unmarkedQuest, { priority = bahamut.questPriority.DEFAULT },
            133, 'UnmarkedTemplate', { onTrigger = function() end })
        assert(bahamut.questDispatch.applySpawnGraphic(
            makePlayer({ quests = { [999046] = makeOwnedQuest(0) } }),
            templateNpc, 'UnmarkedTemplate', false))
        assert(templateNpc._graphic == nil,
            'default templates must not emit implicit zero graphics')

        local markedNpc = makeNpc()
        markedNpc._graphic = 0x2
        assert(bahamut.questDispatch.applySpawnGraphic(
            makePlayer({ quests = { [999046] = makeOwnedQuest(0) } }),
            markedNpc, 'UnmarkedTemplate', false))
        assert(markedNpc._graphic == 0x2,
            'a section without onSpawnGraphic must leave a set marker alone')

        -- In a menu NPC an outranking offer keeps its marker past an unmarked section.
        local reminderQuest = makeQuest(999047)
        bahamut.questDispatch.registerSection(
            reminderQuest, { priority = bahamut.questPriority.DEFAULT },
            133, 'MenuNpc', { onTrigger = function() end })
        bahamut.questDispatch.registerOffer(
            makeQuest(999048, function() return true end), { priority = bahamut.questPriority.OFFER },
            133, 'MenuNpc', { onSpawnGraphic = 0x2 })
        local holder = makePlayer({ quests = { [999047] = makeOwnedQuest(0) } })
        local menuNpc = makeNpc()
        assert(bahamut.questDispatch.applySpawnGraphic(holder, menuNpc, 'MenuNpc', false, true))
        assert(menuNpc._graphic == 0x2)
        local plainNpc = makeNpc()
        assert(bahamut.questDispatch.applySpawnGraphic(holder, plainNpc, 'MenuNpc', false))
        assert(plainNpc._graphic == nil, 'without a menu the section hides the offer')

        local stepQuest = makeQuest(999049)
        bahamut.questDispatch.registerSection(
            stepQuest, { priority = bahamut.questPriority.ACTIVE }, 133, 'MenuNpc', { onTrigger = function() end })
        local stepNpc = makeNpc()
        assert(bahamut.questDispatch.applySpawnGraphic(
            makePlayer({ quests = { [999049] = makeOwnedQuest(0) } }), stepNpc, 'MenuNpc', false, true))
        assert(stepNpc._graphic == nil, 'a step above the offer tier keeps its own marker')

        local decorativeQuest = makeQuest(999024)
        bahamut.questDispatch.registerSection(
            decorativeQuest, { priority = bahamut.questPriority.DEFAULT }, 133, 'Decorative', { onSpawnGraphic = 0x1 })
        local player = makePlayer({ quests = { [999024] = makeOwnedQuest(0) } })
        assert(bahamut.questDispatch.applySpawnGraphic(player, npc, 'Decorative'))
        assert(npc._graphic == 0x1)
        assert(not bahamut.questDispatch.tryRouteEvent(player, npc, 'Decorative'))
    end)

    it('routes an event-name keyed completion handler through the finish entry point', function()
        local calls = 0
        local seenName
        local seenCause
        bahamut.questDispatch.registerSection(
            makeQuest(999026),
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'KeyedFinish',
            {
                onFinish =
                {
                    finished = function(_, _, _, eventName, cause)
                        calls = calls + 1
                        seenName = eventName
                        seenCause = cause
                        return true
                    end,
                },
            })

        local result = bahamut.questDispatch.tryRouteEventFinish(
            makePlayer({ quests = { [999026] = makeOwnedQuest(0) } }),
            makeNpc(),
            'KeyedFinish',
            'finished')
        assert(result.kind == Action.Outcome.Handled and calls == 1 and
            seenName == 'finished' and seenCause == 'eventFinish',
            'a keyed completion hit must invoke its handler through production dispatch')
    end)

    it('returns NoAction for a completion table with no matching event name', function()
        local calls = 0
        bahamut.questDispatch.registerSection(
            makeQuest(999027),
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'WrongKeyFinish',
            {
                onFinish =
                {
                    finished = function() calls = calls + 1 end,
                },
            })

        local result = bahamut.questDispatch.tryRouteEventFinish(
            makePlayer({ quests = { [999027] = makeOwnedQuest(0) } }),
            makeNpc(),
            'WrongKeyFinish',
            'other')
        assert(result.kind == Action.Outcome.NoAction and calls == 0,
            'a missing completion key must be NoAction, not Fallback or a handler call')
    end)

    it('returns NoAction for a nil completion handler but Fallback without a section', function()
        bahamut.questDispatch.registerSection(
            makeQuest(999028),
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'NilFinish',
            {})
        local player = makePlayer({ quests = { [999028] = makeOwnedQuest(0) } })
        local noHandler = bahamut.questDispatch.tryRouteEventFinish(
            player, makeNpc(), 'NilFinish', 'finished')
        assert(noHandler.kind == Action.Outcome.NoAction,
            'an eligible section with no completion handler must be NoAction')

        bahamut.questDispatch.reset()
        local noSection = bahamut.questDispatch.tryRouteEventFinish(
            player, makeNpc(), 'NilFinish', 'finished')
        assert(noSection.kind == Action.Outcome.Fallback,
            'a missing active section must remain Fallback')
    end)

    it('maps nil returns from both completion forms to NoAction', function()
        local calls = 0
        bahamut.questDispatch.registerSection(
            makeQuest(999031),
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'NilFunctionFinish',
            {
                onFinish = function()
                    calls = calls + 1
                end,
            })
        local functionResult = bahamut.questDispatch.tryRouteEventFinish(
            makePlayer({ quests = { [999031] = makeOwnedQuest(0) } }),
            makeNpc(),
            'NilFunctionFinish',
            'finished')
        assert(functionResult.kind == Action.Outcome.NoAction and calls == 1,
            'a function completion returning nil must become NoAction')

        bahamut.questDispatch.reset()
        bahamut.questDispatch.registerSection(
            makeQuest(999032),
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'NilKeyedFinish',
            {
                onFinish =
                {
                    finished = function()
                        calls = calls + 1
                    end,
                },
            })
        local keyedResult = bahamut.questDispatch.tryRouteEventFinish(
            makePlayer({ quests = { [999032] = makeOwnedQuest(0) } }),
            makeNpc(),
            'NilKeyedFinish',
            'finished')
        assert(keyedResult.kind == Action.Outcome.NoAction and calls == 2,
            'a keyed completion returning nil must become NoAction')
    end)

    it('never lets a present completion handler emit Fallback', function()
        bahamut.questDispatch.registerSection(
            makeQuest(999037),
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'LambdaNilFinish',
            {
                onFinish = { lambda = function() return nil end },
            })
        local lambdaResult = bahamut.questDispatch.tryRouteEventFinish(
            makePlayer({ quests = { [999037] = makeOwnedQuest(0) } }),
            makeNpc(),
            'LambdaNilFinish',
            'finished')
        assert(lambdaResult.kind == Action.Outcome.NoAction,
            'an action-definition completion yielding nil must become NoAction,'
            .. ' not the reserved no-section Fallback')

        bahamut.questDispatch.reset()
        bahamut.questDispatch.registerSection(
            makeQuest(999038),
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'FalseFinish',
            { onFinish = function() return false end })
        local falseResult = bahamut.questDispatch.tryRouteEventFinish(
            makePlayer({ quests = { [999038] = makeOwnedQuest(0) } }),
            makeNpc(),
            'FalseFinish',
            'finished')
        assert(falseResult.kind == Action.Outcome.NoAction,
            'a function completion returning false must become NoAction,'
            .. ' not the reserved no-section Fallback')
    end)

    it('keeps function-form completion handlers backward compatible', function()
        local calls = 0
        local seenName
        local seenCause
        bahamut.questDispatch.registerSection(
            makeQuest(999029),
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'FunctionFinish',
            {
                onFinish = function(_, _, _, eventName, cause)
                    calls = calls + 1
                    seenName = eventName
                    seenCause = cause
                    return true
                end,
            })

        local result = bahamut.questDispatch.tryRouteEventFinish(
            makePlayer({ quests = { [999029] = makeOwnedQuest(0) } }),
            makeNpc(),
            'FunctionFinish',
            'finished')
        assert(result.kind == Action.Outcome.Handled and calls == 1 and
            seenName == 'finished' and seenCause == 'eventFinish',
            'function-form completion handlers must keep their existing behavior')
    end)

    it('keeps direct completion action definitions backward compatible', function()
        local calls = 0
        bahamut.questDispatch.registerSection(
            makeQuest(999034),
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'ActionFinish',
            {
                onFinish =
                {
                    lambda = function()
                        calls = calls + 1
                        return true
                    end,
                },
            })

        local result = bahamut.questDispatch.tryRouteEventFinish(
            makePlayer({ quests = { [999034] = makeOwnedQuest(0) } }),
            makeNpc(),
            'ActionFinish',
            'finished')
        assert(result.kind == Action.Outcome.Handled and calls == 1,
            'a direct completion action definition must not be read as an event map')
    end)

    it('routes keyed coroutine completion and rejects unmatched names', function()
        local calls = 0
        local causeSeen
        bahamut.questDispatch.registerSection(
            makeQuest(999035),
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'KeyedCoroutine',
            {
                onFinish =
                {
                    resumed = function(_, _, _, _, cause)
                        calls = calls + 1
                        causeSeen = cause
                    end,
                },
            })
        local player = makePlayer({ quests = { [999035] = makeOwnedQuest(0) } })

        local hit = bahamut.questDispatch.tryRouteCoroutineComplete(
            player, makeNpc(), 'KeyedCoroutine', 'resumed')
        local miss = bahamut.questDispatch.tryRouteCoroutineComplete(
            player, makeNpc(), 'KeyedCoroutine', 'other')
        assert(hit.kind == Action.Outcome.NoAction and calls == 1 and
            causeSeen == 'coroutineComplete',
            'a keyed coroutine completion must route with its fixed cause')
        assert(miss.kind == Action.Outcome.NoAction and calls == 1,
            'an unmatched coroutine completion name must return NoAction')
    end)

    it('routes shared completion handlers for both causes', function()
        local causes = {}
        local results = {}
        bahamut.questDispatch.registerSection(
            makeQuest(999042),
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'SharedFinish',
            {
                onFinish =
                {
                    completed = function(_, _, _, _, cause, result)
                        causes[#causes + 1] = cause
                        results[#results + 1] = result
                    end,
                },
            })
        local player = makePlayer(
            {
                quests = { [999042] = makeOwnedQuest(0) },
                eventResult = 1,
            })

        local finish = bahamut.questDispatch.tryRouteEventFinish(
            player, makeNpc(), 'SharedFinish', 'completed')
        local coroutineComplete = bahamut.questDispatch.tryRouteCoroutineComplete(
            makePlayer(
                {
                    quests = { [999042] = makeOwnedQuest(0) },
                    eventResult = 2,
                }),
            makeNpc(), 'SharedFinish', 'completed')
        assert(finish.kind == Action.Outcome.NoAction and
            coroutineComplete.kind == Action.Outcome.NoAction and
            causes[1] == 'eventFinish' and causes[2] == 'coroutineComplete' and
            results[1] == 1 and results[2] == 2,
            'onFinish must receive both server-owned causes and event results')
    end)

    it('keeps action definitions valid as shared completion handlers', function()
        local calls = 0
        bahamut.questDispatch.registerSection(
            makeQuest(999045),
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'SharedActionFinish',
            {
                onFinish =
                {
                    lambda = function()
                        calls = calls + 1
                        return true
                    end,
                },
            })
        local result = bahamut.questDispatch.tryRouteCoroutineComplete(
            makePlayer({ quests = { [999045] = makeOwnedQuest(0) } }),
            makeNpc(), 'SharedActionFinish', 'completed')
        assert(result.kind == Action.Outcome.Handled and calls == 1,
            'onFinish must preserve direct action-definition completion handlers')
    end)

    it('writes each changed completion flag immediately and refreshes ENpcs once', function()
        local calls = {}
        local flags = {}
        local quest
        local activeQuest =
        {
            getPhase = function() return 0 end,
            getQuestFlag = function(_, bit) return flags[bit] == true end,
            setQuestFlag = function(_, bit, value)
                flags[bit] = value
                calls[#calls + 1] = 'set:' .. tostring(bit)
            end,
            updateENpcs = function() calls[#calls + 1] = 'enpcs' end,
        }
        quest = Quest:new(999046)
        quest.flags = { A = 0, B = 1, C = 2 }
        bahamut.questDispatch.registerSection(
            quest,
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'DirtyFlags',
            {
                onFinish = function(_, _, owned)
                    quest:setFlag(owned, 0, true)
                    quest:setFlag(owned, 1, true)
                    assert(not quest:setFlag(owned, 1, true))
                    calls[#calls + 1] = 'handler'
                end,
            })

        bahamut.questDispatch.tryRouteEventFinish(
            makePlayer({ quests = { [999046] = activeQuest } }),
            makeNpc(), 'DirtyFlags', 'completed')
        assert(table.concat(calls, ',') == 'set:0,set:1,handler,enpcs',
            'each changed flag must write immediately, with one ENpc refresh after')

        calls = {}
        bahamut.questDispatch.tryRouteCoroutineComplete(
            makePlayer({ quests = { [999046] = activeQuest } }),
            makeNpc(), 'DirtyFlags', 'completed')
        assert(table.concat(calls, ',') == 'handler,enpcs',
            'a flag already set by an earlier completion must not write again')

        calls = {}
        bahamut.questDispatch.tryRouteEventFinish(
            makePlayer({ quests = { [999046] = activeQuest } }),
            makeNpc(), 'DirtyFlags', 'completed')
        assert(table.concat(calls, ',') == 'handler,enpcs',
            'unchanged flags must not write again, but ENpcs still refresh')

        assert(not pcall(function() quest:setFlag(activeQuest, -1, true) end) and
            not pcall(function() quest:setFlag(activeQuest, 32, true) end),
            'flag access must reject bits outside the runtime range')
    end)

    it('keeps nil and false trigger outcomes backward compatible', function()
        local completionCalls = 0
        bahamut.questDispatch.registerSection(
            makeQuest(999030),
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'NilTrigger',
            {
                onTrigger = function()
                    return nil
                end,
                onFinish = function() completionCalls = completionCalls + 1 end,
            })

        local routed = bahamut.questDispatch.tryRouteEvent(
            makePlayer({ quests = { [999030] = makeOwnedQuest(0) } }),
            makeNpc(),
            'NilTrigger')
        -- tryRouteEvent collapses Handled and NoAction to true, so this
        -- guards nil against regressing to Fallback/Error routing only.
        assert(routed == true and completionCalls == 0,
            'a trigger handler returning nil must not regress to Fallback or Error routing')

        bahamut.questDispatch.reset()
        bahamut.questDispatch.registerSection(
            makeQuest(999036),
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'FalseTrigger',
            { onTrigger = function() return false end })
        local rejected = bahamut.questDispatch.tryRouteEvent(
            makePlayer({ quests = { [999036] = makeOwnedQuest(0) } }),
            makeNpc(),
            'FalseTrigger')
        assert(rejected == false,
            'a trigger handler returning false must retain Fallback routing')

        bahamut.questDispatch.reset()
        bahamut.questDispatch.registerSection(
            makeQuest(999033),
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'MissingTrigger',
            { onFinish = function() completionCalls = completionCalls + 1 end })
        local missing = bahamut.questDispatch.tryRouteEvent(
            makePlayer({ quests = { [999033] = makeOwnedQuest(0) } }),
            makeNpc(),
            'MissingTrigger')
        assert(missing == false and completionCalls == 0,
            'a missing trigger handler must remain unrouted')
    end)

    it('returns false for an unknown NPC', function()
        assert(not bahamut.questDispatch.tryRouteEvent(makePlayer(), makeNpc(), 'Nobody'))
    end)

    it('accepts same-tier registration from distinct quests', function()
        local questA = makeQuest(999040)
        local questB = makeQuest(999041)
        bahamut.questDispatch.registerSection(
            questA, { priority = bahamut.questPriority.ACTIVE }, 133,
            'SharedNpc', { onTrigger = function() end })
        local ok = pcall(
            bahamut.questDispatch.registerSection,
            questB, { priority = bahamut.questPriority.ACTIVE }, 133,
            'SharedNpc', { onTrigger = function() end })
        assert(ok == true,
            'distinct quests may share a tier at registration; only a simultaneous match errors')
    end)

    it('routes the journal-active quest among same-tier registrations', function()
        local questA = makeQuest(999042)
        local questB = makeQuest(999043)
        local hits = {}
        bahamut.questDispatch.registerSection(
            questA, { priority = bahamut.questPriority.ACTIVE }, 133,
            'SharedNpc', { onTrigger = function() hits[#hits + 1] = 'A' end })
        bahamut.questDispatch.registerSection(
            questB, { priority = bahamut.questPriority.ACTIVE }, 133,
            'SharedNpc', { onTrigger = function() hits[#hits + 1] = 'B' end })

        assert(bahamut.questDispatch.tryRouteEvent(
            makePlayer({ quests = { [999043] = makeOwnedQuest(0) } }),
            makeNpc(), 'SharedNpc'))
        assert(#hits == 1 and hits[1] == 'B',
            'only the journal-active quest may route')

        assert(bahamut.questDispatch.tryRouteEvent(
            makePlayer({ quests = { [999042] = makeOwnedQuest(0) } }),
            makeNpc(), 'SharedNpc'))
        assert(#hits == 2 and hits[2] == 'A',
            'the other quest routes when it is the active one')
    end)

    it('falls back from each variant city zone to its base city section', function()
        local cityPairs =
        {
            { base = bahamut.zone.GRIDANIA,      variant = bahamut.zone.GRIDANIA_206 },
            { base = bahamut.zone.LIMSA_LOMINSA, variant = bahamut.zone.LIMSA_LOMINSA_230 },
            { base = bahamut.zone.ULDAH,         variant = bahamut.zone.ULDAH_209 },
        }
        for index, cityPair in ipairs(cityPairs) do
            bahamut.questDispatch.reset()
            local fired
            local questId = 999050 + index
            bahamut.questDispatch.registerSection(
                makeQuest(questId), { priority = bahamut.questPriority.DEFAULT },
                cityPair.base, 'CityNpc',
                { onTrigger = function() fired = true end })
            assert(bahamut.questDispatch.tryRouteEvent(
                makePlayer(
                    {
                        zoneId = cityPair.variant,
                        quests = { [questId] = makeOwnedQuest(0) },
                    }),
                makeNpc(), 'CityNpc'))
            assert(fired == true, string.format(
                'zone %d must reach the base city %d route',
                cityPair.variant, cityPair.base))
        end
    end)

    it('prefers an explicit variant entry over the base fallback', function()
        local fired
        local quest = makeQuest(999054)
        bahamut.questDispatch.registerSection(
            quest, { priority = bahamut.questPriority.DEFAULT },
            bahamut.zone.ULDAH, 'SplitNpc',
            { onTrigger = function() fired = 'base' end })
        bahamut.questDispatch.registerSection(
            quest, { priority = bahamut.questPriority.DEFAULT },
            bahamut.zone.ULDAH_209, 'SplitNpc',
            { onTrigger = function() fired = 'variant' end })
        local owned = { [999054] = makeOwnedQuest(0) }
        assert(bahamut.questDispatch.tryRouteEvent(
            makePlayer({ zoneId = bahamut.zone.ULDAH_209, quests = owned }),
            makeNpc(), 'SplitNpc'))
        assert(fired == 'variant', 'an explicit variant entry must win')
        assert(bahamut.questDispatch.tryRouteEvent(
            makePlayer({ zoneId = bahamut.zone.ULDAH, quests = owned }),
            makeNpc(), 'SplitNpc'))
        assert(fired == 'base', 'the base city must never read variant entries')
    end)

    it('falls back for offers and spawn graphics but never toward a variant', function()
        local fired
        registerOffer(makeQuest(999055, function() return true end),
            bahamut.zone.LIMSA_LOMINSA, 'OfferCityNpc',
            bahamut.questPriority.DEFAULT, function() fired = true end)
        assert(bahamut.questDispatch.tryRouteEvent(
            makePlayer({ zoneId = bahamut.zone.LIMSA_LOMINSA_230 }),
            makeNpc(), 'OfferCityNpc'))
        assert(fired == true, 'offers must serve the variant city too')

        bahamut.questDispatch.registerSection(
            makeQuest(999056), { priority = bahamut.questPriority.DEFAULT },
            bahamut.zone.GRIDANIA, 'GraphicCityNpc',
            { onSpawnGraphic = 0x2 })
        local npc = makeNpc()
        assert(bahamut.questDispatch.applySpawnGraphic(
            makePlayer(
                {
                    zoneId = bahamut.zone.GRIDANIA_206,
                    quests = { [999056] = makeOwnedQuest(0) },
                }),
            npc, 'GraphicCityNpc') == true)
        assert(npc._graphic == 0x2, 'spawn graphics must serve the variant city too')

        bahamut.questDispatch.registerSection(
            makeQuest(999057), { priority = bahamut.questPriority.DEFAULT },
            bahamut.zone.ULDAH_209, 'VariantOnlyNpc',
            { onTrigger = function() end })
        assert(not bahamut.questDispatch.tryRouteEvent(
                makePlayer(
                    {
                        zoneId = bahamut.zone.ULDAH,
                        quests = { [999057] = makeOwnedQuest(0) },
                    }),
                makeNpc(), 'VariantOnlyNpc'),
            'a variant-only entry must stay invisible from the base city')
    end)

    it('hard-errors when two distinct quests match simultaneously', function()
        local questA = makeQuest(999044)
        local questB = makeQuest(999045)
        bahamut.questDispatch.registerSection(
            questA, { priority = bahamut.questPriority.ACTIVE }, 133,
            'SharedNpc', { onTrigger = function() end })
        bahamut.questDispatch.registerSection(
            questB, { priority = bahamut.questPriority.ACTIVE }, 133,
            'SharedNpc', { onTrigger = function() end })
        local ok, err = pcall(
            bahamut.questDispatch.tryRouteEvent,
            makePlayer(
                {
                    quests =
                    {
                        [999044] = makeOwnedQuest(0),
                        [999045] = makeOwnedQuest(0),
                    },
                }),
            makeNpc(), 'SharedNpc')
        assert(ok == false and tostring(err):find('simultaneous same%-tier matches'),
            'two quests matching at once must hard-error, never pick by load order')
    end)

    it('registers an alias group under every listed name', function()
        local fired = {}
        local quest = Quest:new(999058)
        quest.npcAliases = { Baderon = { 'Baderon', 'Man0l1_Baderon' } }
        quest:addSection(
            {
                priority = bahamut.questPriority.DEFAULT,
                [133] = { Baderon = { onTrigger = function() fired[#fired + 1] = true end } },
            })
        local player = makePlayer({ quests = { [999058] = makeOwnedQuest(0) } })
        assert(bahamut.questDispatch.tryRouteEvent(player, makeNpc(), 'Baderon'))
        assert(bahamut.questDispatch.tryRouteEvent(player, makeNpc(), 'Man0l1_Baderon'))
        assert(#fired == 2, 'both alias names must reach the same hook table')
    end)

    it('does not leak an alias group across quests using the same group-key name', function()
        local questA = Quest:new(999059)
        questA.npcAliases = { Group = { 'Alpha', 'Beta' } }
        questA:addSection(
            {
                priority = bahamut.questPriority.DEFAULT,
                [133] = { Group = { onTrigger = function() end } },
            })

        local questB = Quest:new(999060)
        questB:addSection(
            {
                priority = bahamut.questPriority.FALLBACK,
                [133] = { Group = { onTrigger = function() end } },
            })

        -- questB never declared quest.npcAliases, so its own Group entry must
        -- register under the literal name instead of expanding into Alpha/Beta.
        assert(#bahamut.questDispatch._sections[133].group == 1,
            'questB has no alias declaration, so its own Group entry stays literal')
        assert(#bahamut.questDispatch._sections[133].alpha == 1,
            'only questA alias expansion should reach Alpha')
    end)

    it('leaves a concrete name that is not a group key unexpanded', function()
        local quest = Quest:new(999061)
        quest.npcAliases = { Group = { 'Alpha', 'Beta' } }
        quest:addSection(
            {
                priority = bahamut.questPriority.DEFAULT,
                [133] = { Alpha = { onTrigger = function() end } },
            })
        -- 'Alpha' is a member name, not the group key, so writing it directly
        -- must register only itself.
        assert(#bahamut.questDispatch._sections[133].alpha == 1)
        assert(bahamut.questDispatch._sections[133].beta == nil)
    end)

    it('rejects quest.npcAliases declared after sections', function()
        local quest = Quest:new(999062)
        quest:addSection(
            {
                priority = bahamut.questPriority.DEFAULT,
                [133] = { SoloNpc = { onTrigger = function() end } },
            })
        local ok = pcall(function()
            quest.npcAliases = { Group = { 'Alpha', 'Beta' } }
        end)
        assert(not ok, 'npcAliases must be declared before any section')
    end)

    it('rejects a zone table declaring both an alias group key and one of its members', function()
        local quest = Quest:new(999063)
        quest.npcAliases = { Group = { 'Alpha', 'Beta' } }
        local ok = pcall(function()
            quest:addSection(
                {
                    priority = bahamut.questPriority.DEFAULT,
                    [133] =
                    {
                        Group = { onTrigger = function() end },
                        Alpha = { onTrigger = function() end },
                    },
                })
        end)
        assert(not ok, 'declaring both the group key and a member name must raise')
    end)

    it('rejects NPC-only completion keys placed directly in a zone table', function()
        local quest = Quest:new(999070)
        for _, key in ipairs({ 'onEventFinish', 'onCoroutineComplete' }) do
            local ok, err = pcall(function()
                quest:addSection(
                    {
                        priority = bahamut.questPriority.DEFAULT,
                        [133] = { [key] = { processEvent_010 = function() end } },
                    })
            end)
            assert(ok == false and tostring(err):find(key .. ' belongs on an NPC', 1, true),
                key .. ' in a zone table must raise instead of registering an NPC')
        end
    end)

    it('rejects a second quest.npcAliases declaration', function()
        local quest = Quest:new(999064)
        quest.npcAliases = { Group = { 'Alpha', 'Beta' } }
        local ok = pcall(function()
            quest.npcAliases = { Other = { 'Charlie', 'Delta' } }
        end)
        assert(not ok, 'a second npcAliases literal must not silently replace the first')
    end)

    it('rejects an offer keyed by a declared npcAliases group', function()
        local quest = Quest:new(999065)
        quest.npcAliases = { Group = { 'Alpha', 'Beta' } }
        local ok = pcall(function()
            quest:addOffer(
                {
                    priority = bahamut.questPriority.DEFAULT,
                    [133] = { Group = { onTrigger = function() end } },
                })
        end)
        assert(not ok,
            'an offer never expands a group key, so it must not accept a declared alias group name')
    end)

    it('derives NONE for an icon-less push row and keeps an explicit HIDE', function()
        dofile('scripts/enum/quest_icon.lua')
        dofile('scripts/enum/enpc_class.lua')
        local icon = bahamut.questIcon
        local enpc = bahamut.enpcClass

        local quest = Quest:new(999066)
        quest.phases =
        {
            [0] =
            {
                enpcs =
                {
                    { enpc = enpc.ADVENTURER, talk = false, push = true },
                    { enpc = enpc.BADERON,    talk = false, push = true, icon = icon.HIDE },
                    { enpc = enpc.WAEKBYRT,   talk = true },
                },
            },
        }

        local recorded = {}
        local owned =
        {
            getPhase = function() return 0 end,
            setENpc = function(_self, classId, state) recorded[classId] = state end,
        }
        quest.onStateChange(makePlayer(), owned)

        assert(recorded[enpc.ADVENTURER] == icon.NONE,
            'an icon-less push row derives NONE; a push row states its icon explicitly')
        assert(recorded[enpc.BADERON] == icon.HIDE,
            'an explicit HIDE icon is kept')
        assert(recorded[enpc.WAEKBYRT] == icon.NONE,
            'a talk row with no explicit icon still derives NONE')
    end)

    it('closes a declined section without completion or default talk', function()
        local quest = Quest:new(999069)
        local completions = 0
        bahamut.questDispatch.registerSection(
            quest, { priority = bahamut.questPriority.DEFAULT }, 133, 'DeclinedSection',
            {
                onTrigger = quest:event('processEvent_005'):actor({}):expect(1),
                onFinish = function() completions = completions + 1 end,
            })
        local player = makePlayer({ quests = { [999069] = makeOwnedQuest(0) } })
        player.runEventFunction = function() end
        local function finishScene(choice)
            _G.callClientFunction = function() return coroutine.yield() end
            local scene = coroutine.create(function()
                return bahamut.questDispatch.tryRouteEvent(player, makeNpc(), 'DeclinedSection')
            end)
            assert(coroutine.resume(scene))
            local ok, handled = coroutine.resume(scene, choice)
            assert(ok and handled and coroutine.status(scene) == 'dead')
        end

        finishScene(0)
        assert(completions == 0, 'declining must not run the section completion')

        finishScene(1)
        assert(completions == 1, 'accepting must run the section completion once')

        bahamut.questDispatch.reset()
        bahamut.questDispatch.registerSection(
            quest, { priority = bahamut.questPriority.DEFAULT }, 133, 'DeclinedSection',
            { onTrigger = function() return Action.makeOutcome(Action.Outcome.Fallback) end })
        assert(not bahamut.questDispatch.tryRouteEvent(player, makeNpc(), 'DeclinedSection'),
            'an unmatched section action must still allow default talk')
    end)

    it('does not let a declined offer scene fall through to a second default talk', function()
        local stubActor = { name = 'stubActor' }
        local lambdaRan = false

        local quest = Quest:new(999067)
        local function onTrigger()
            return quest:sequence(
                quest:event('processEventXStart'):actor(stubActor):expect(1),
                quest:lambda(function()
                    lambdaRan = true
                    return true
                end))
        end
        registerOffer(quest, 133, 'DeclinedOffer', bahamut.questPriority.DEFAULT, onTrigger)

        local player = makePlayer()
        player.runEventFunction = function() end
        local npc = makeNpc()

        _G.callClientFunction = function() return 0 end
        assert(bahamut.questDispatch.tryRouteEvent(player, npc, 'DeclinedOffer') == true,
            'a declined offer scene must count as routed so the caller does not fall through to default talk')
        assert(lambdaRan == false, 'a declined offer must never run the post-confirm lambda')

        _G.callClientFunction = function() return 1 end
        assert(bahamut.questDispatch.tryRouteEvent(player, npc, 'DeclinedOffer') == true,
            'an accepted offer scene must still count as routed')
        assert(lambdaRan == true, 'an accepted offer must run the post-confirm lambda')

        bahamut.questDispatch.reset()
        local noMatchQuest = makeQuest(999068, function() return true end)
        registerOffer(noMatchQuest, 133, 'NoMatchOffer', bahamut.questPriority.DEFAULT,
            function() return Action.makeOutcome(Action.Outcome.Fallback) end)
        assert(bahamut.questDispatch.tryRouteEvent(
                makePlayer(), makeNpc(), 'NoMatchOffer') == false,
            'a Fallback with no decline flag must still fall through')
    end)
end)
