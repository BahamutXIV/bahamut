-----------------------------------
-- Spec: Quest Grammar
-----------------------------------

dofile('scripts/enum/enpc_class.lua')

dofile('scripts/enum/quest_icon.lua')

describe('quest declaration grammar', function()
    local zone = bahamut.zone.LIMSA_LOMINSA

    -- A live owned quest is host userdata whose flag methods come from the
    -- registered handle surface. The double stands in for the userdata lookup
    -- only: getFlag and setFlag run the registered closures themselves, and a
    -- real handle drives them in the map runtime handle-flag tests.
    local function makeOwnedQuest(spec)
        spec = spec or {}
        local values = spec.values or {}
        local vars = spec.charVars or {}
        local record = spec.record or {}
        return
            {
                characterId = spec.characterId or 0x300,
                questId = spec.questId,
                getPhase = function() return spec.phase or 0 end,
                getQuestFlag = function(_, bit) return values[bit] == true end,
                setQuestFlag = function(_, bit, value) values[bit] = value end,
                getCharVar = function(_, name) return vars[name] or 0 end,
                setCharVar = function(_, name, value) vars[name] = value end,
                incrementCharVar = function(self, name, delta)
                    self:setCharVar(name, self:getCharVar(name) + delta)
                end,
                getFlag = bahamut.handleMethods.quest.getFlag,
                setFlag = bahamut.handleMethods.quest.setFlag,
                saveData = function() record[#record + 1] = 'save' end,
                updateENpcs = function() record[#record + 1] = 'enpcs' end,
                setENpc = function(_, ...) record[#record + 1] = { ... } end,
            }, vars, record
    end

    local function makePlayer(spec)
        spec = spec or {}
        local vars = spec.vars or {}
        local reads = spec.reads or {}
        return
        {
            getID = function() return spec.characterId or 0x300 end,
            hasQuest = function(_, questId) return spec.quests[questId] ~= nil end,
            getQuest = function(_, questId) return spec.quests[questId] end,
            getZoneId = function() return spec.zoneId or zone end,
            getEventName = function() return spec.eventName end,
            getEventResult = function() return spec.eventResult end,
            getCharVar = function(_, name)
                reads[#reads + 1] = name
                return vars[name] or 0
            end,
        }
    end

    local function newQuest(questId)
        local quest = Quest:new(questId)
        quest.flags = { DONE = 0, SECOND = 1 }
        return quest
    end

    before_each(function()
        bahamut.questDispatch.reset()
        bahamut._currentLoadingFile = nil
    end)

    it('registers a sections literal in order at the active tier', function()
        local quest = newQuest(997001)
        local first =
        {
            check = function() return true end,
            [zone] = { Alpha = { onTrigger = function() end } },
        }
        local second =
        {
            [zone] = { Beta = { onTrigger = function() end } },
        }
        local third =
        {
            priority = bahamut.questPriority.DEFAULT,
            [zone] = { Gamma = { onTrigger = function() end } },
        }

        quest.sections = { first, second, third }

        assert(#quest.sections == 3 and quest.sections[1] == first and
            quest.sections[2] == second and quest.sections[3] == third,
            'the literal must register in declaration order')
        local sections = bahamut.questDispatch._sections[zone]
        assert(sections.alpha[1].priority == bahamut.questPriority.ACTIVE and
            sections.beta[1].priority == bahamut.questPriority.ACTIVE,
            'a literal section is an active-quest route')
        assert(sections.gamma[1].priority == bahamut.questPriority.DEFAULT,
            'a declared priority must survive the literal')

        local ok = pcall(function()
            newQuest(997002).sections = { check = function() end }
        end)
        assert(not ok, 'a stray key in the literal must fail loudly')

        -- Assigning the literal over registered sections would drop every
        -- route the earlier calls made, so it is rejected instead.
        local mixed = newQuest(997012)
        mixed:addSection(
            {
                priority = bahamut.questPriority.ACTIVE,
                [zone] = { Solo = { onTrigger = function() end } },
            })
        assert(#mixed.sections == 1, 'addSection sections read back through the name')
        local mixedOk = pcall(function()
            mixed.sections = { { [zone] = { Other = { onTrigger = function() end } } } }
        end)
        assert(not mixedOk and #mixed.sections == 1,
            'a literal after addSection must fail instead of dropping routes')

        -- The other order is just as lossy: a later addSection check would be
        -- handed the literal form arguments and never match.
        local afterLiteral = newQuest(997014)
        afterLiteral.sections =
        {
            { [zone] = { First = { onTrigger = function() end } } },
        }
        local lateOk = pcall(function()
            afterLiteral:addSection(
                {
                    priority = bahamut.questPriority.ACTIVE,
                    [zone] = { Late = { onTrigger = function() end } },
                })
        end)
        assert(not lateOk and #afterLiteral.sections == 1,
            'addSection after the literal must fail instead of splitting contracts')

        local emptyList = newQuest(997013).sections
        assert(#emptyList == 0, 'a quest with no sections still reads an empty list')
        emptyList[#emptyList + 1] = 'stray'
        assert(#newQuest(997015).sections == 0,
            'an empty read must not hand out a table another quest shares')
    end)

    it('registers an offers literal the way addOffer registers one', function()
        local declared = newQuest(997029)
        local added = newQuest(997030)
        local routed = {}
        local function record(name)
            return function()
                routed[#routed + 1] = name
                return true
            end
        end

        local open = { [zone] = { Recruiter = { onTrigger = record('literal') } } }
        local gated =
        {
            check = function(player) return player.welcome == true end,
            [zone] = { Herald = { onTrigger = record('gated') } },
        }
        declared.offers = { open, gated }
        added:addOffer({ [zone] = { Scout = { onTrigger = record('added') } } })

        assert(#declared.offers == 2 and declared.offers[1] == open and
            declared.offers[2] == gated,
            'the literal must register in declaration order')

        local offers = bahamut.questDispatch._offers[zone]
        assert(offers.recruiter[1].offer == open,
            'the declared table itself is the registered offer spec')
        assert(offers.recruiter[1].priority == offers.scout[1].priority,
            'both declaration forms register at the offer tier')

        local stranger = makePlayer({ quests = {} })
        assert(bahamut.questDispatch.tryRouteEvent(stranger, {}, 'Recruiter'),
            'a literal offer must route for a player without the quest')
        assert(not bahamut.questDispatch.tryRouteEvent(stranger, {}, 'Herald'),
            'a literal offer check still gates its route')
        stranger.welcome = true
        assert(bahamut.questDispatch.tryRouteEvent(stranger, {}, 'Herald') and
            bahamut.questDispatch.tryRouteEvent(stranger, {}, 'Scout'),
            'the gated literal offer and the addOffer form both route')
        assert(table.concat(routed, ',') == 'literal,gated,added',
            'each form must reach its own declared handler')

        local ok = pcall(function()
            newQuest(997031).offers = { check = function() end }
        end)
        assert(not ok, 'a stray key in the literal must fail loudly')

        local emptyList = newQuest(997032).offers
        assert(#emptyList == 0, 'a quest with no offers still reads an empty list')
        emptyList[#emptyList + 1] = 'stray'
        assert(#newQuest(997033).offers == 0,
            'an empty read must not hand out a table another quest shares')
    end)

    it('takes a bare action in an offers literal', function()
        local quest = newQuest(997034)
        local offerActor = {}
        quest.offers =
        {
            { [zone] = { Broker = quest:event('processEventBroker'):actor(offerActor) } },
        }

        local started = {}
        local stranger = makePlayer({ quests = {} })
        stranger.runEventFunction = function(_, functionName, _player, actor, eventId)
            assert(functionName == 'delegateEvent',
                'an offer action must delegate its event')
            started[#started + 1] = { actor = actor, eventId = eventId }
        end

        local routed
        local co = coroutine.create(function()
            routed = bahamut.questDispatch.tryRouteEvent(stranger, {}, 'Broker')
        end)
        local parked, waitKind = coroutine.resume(co)
        assert(parked and waitKind == '_WAIT_EVENT',
            'a bare offer action must park on the production event wait: ' ..
            tostring(waitKind))
        assert(coroutine.resume(co, true), 'the parked offer route must resume')
        assert(routed == true and started[1].eventId == 'processEventBroker' and
            started[1].actor == offerActor,
            'a literal bare action keeps the offer static actor')
    end)

    it('rejects mixing the offers literal with addOffer', function()
        local mixed = newQuest(997035)
        mixed:addOffer({ [zone] = { Solo = { onTrigger = function() end } } })
        assert(#mixed.offers == 1, 'addOffer offers read back through the name')
        local mixedOk = pcall(function()
            mixed.offers = { { [zone] = { Other = { onTrigger = function() end } } } }
        end)
        assert(not mixedOk and #mixed.offers == 1,
            'a literal after addOffer must fail instead of dropping routes')

        local afterLiteral = newQuest(997036)
        afterLiteral.offers =
        {
            { [zone] = { First = { onTrigger = function() end } } },
        }
        local lateOk = pcall(function()
            afterLiteral:addOffer({ [zone] = { Late = { onTrigger = function() end } } })
        end)
        assert(not lateOk and #afterLiteral.offers == 1,
            'addOffer after the literal must fail instead of splitting the read')
    end)

    it('feeds a literal check its progress once per lookup', function()
        local quest = newQuest(997003)
        local seen = {}
        local function record(name)
            return function(player, prog, activeQuest)
                seen[#seen + 1] = { name = name, prog = prog, owned = activeQuest }
                return name == 'match'
            end
        end
        quest.sections =
        {
            { check = record('skip'),  [zone] = { Yda = { onTrigger = function() end } } },
            { check = record('match'), [zone] = { Yda = { onTrigger = function() return true end } } },
        }

        local owned = makeOwnedQuest()
        local reads = {}
        local player = makePlayer(
            {
                quests = { [997003] = owned },
                vars = { ['Quest[997003]Prog'] = 10 },
                reads = reads,
            })

        assert(bahamut.questDispatch.tryRouteEvent(player, {}, 'Yda'),
            'the matching literal section must route')
        assert(#seen == 2 and seen[1].prog == 10 and seen[2].prog == 10,
            'a literal check reads progress as its second argument')
        assert(seen[1].owned == owned and seen[2].owned == owned,
            'a literal check reads the owned quest as its third argument')
        assert(#reads == 1 and reads[1] == 'Quest[997003]Prog',
            'progress is one store read per lookup, not one per section')
    end)

    it('keeps addSection callers on the two-argument check', function()
        local quest = newQuest(997004)
        local second
        quest:addSection(
            {
                priority = bahamut.questPriority.ACTIVE,
                check = function(_player, activeQuest)
                    second = activeQuest
                    return true
                end,
                [zone] = { Legacy = { onTrigger = function() return true end } },
            })

        local owned = makeOwnedQuest()
        local player = makePlayer({ quests = { [997004] = owned } })
        assert(bahamut.questDispatch.tryRouteEvent(player, {}, 'Legacy'))
        assert(second == owned,
            'an addSection check must still receive the owned quest second')
    end)

    it('reads and writes flags through the owned-quest handle', function()
        local quest = newQuest(997005)
        local observed
        quest.sections =
        {
            {
                check = function(_player, _prog, activeQuest)
                    return not activeQuest:getFlag('DONE')
                end,
                [zone] =
                {
                    Tkebbe = { onTrigger = function() return true end },
                    onFinish =
                    {
                        eventA = function(_player, _npc, activeQuest)
                            observed = activeQuest:getFlag('DONE')
                            activeQuest:setFlag('DONE', true)
                        end,
                    },
                },
            },
        }

        local record = {}
        local owned, vars = makeOwnedQuest(
            {
                questId = 997005,
                record = record,
            })
        local player = makePlayer({ quests = { [997005] = owned }, eventName = 'eventA' })

        bahamut.questDispatch.tryRouteEventFinish(player, {}, 'Tkebbe', 'eventA')
        assert(observed == false and vars['Quest[997005]DONE'] == 1,
            'the handle methods must resolve the declared flag name')
        assert(table.concat(record, ',') == 'enpcs',
            'a handle write must still reach the completion ENpc refresh')

        -- The id the handle carries is what finds the definition, so a handle
        -- whose quest died fails with the definition-side requirement.
        local dead = makeOwnedQuest({})
        local ok, err = pcall(function() dead:setFlag('DONE', true) end)
        assert(not ok and tostring(err):find('requires an owned quest', 1, true),
            'a handle whose quest died must refuse the write')

        -- A live handle for a quest no file declared is a different fault and
        -- says so rather than blaming the handle.
        local unknown = makeOwnedQuest({ questId = 997999 })
        local unknownOk, unknownErr = pcall(function()
            unknown:getFlag('DONE')
        end)
        assert(not unknownOk and
            tostring(unknownErr):find('no quest definition for 997999', 1, true),
            'an unregistered quest id must name the missing definition')
    end)

    it('resolves the player form of a flag to the owned quest', function()
        local quest = newQuest(997019)
        local owned, vars = makeOwnedQuest({ questId = 997019 })
        local player = makePlayer({ quests = { [997019] = owned } })

        assert(quest:getFlag(player, 'DONE') == false,
            'the player form reads the flag off the owned quest')
        assert(quest:setFlag(player, 'DONE', true) and vars['Quest[997019]DONE'] == 1,
            'the player form writes the declared CharVar')
        assert(not quest:setFlag(player, 'DONE', true),
            'an unchanged player-form write stays a no-op')
        assert(quest:getFlag(player, 'DONE') and quest:getFlag(owned, 'DONE') and
            owned:getFlag('DONE'),
            'all three call shapes must read one bit')

        -- Dispatch only reaches a section for a quest the player owns, so this
        -- is the misuse path and it has to name the quest it wanted.
        local stranger = makePlayer({ quests = {} })
        local ok, err = pcall(function() quest:getFlag(stranger, 'DONE') end)
        assert(not ok and tostring(err):find('own quest 997019', 1, true),
            'a player without the quest must fail naming it')
        local writeOk = pcall(function() quest:setFlag(stranger, 'DONE', true) end)
        assert(not writeOk, 'the write form must refuse a player without the quest')
        local neitherOk, neitherErr = pcall(function()
            quest:setFlag({}, 'DONE', true)
        end)
        assert(not neitherOk and
            tostring(neitherErr):find('requires an owned quest', 1, true),
            'a subject that is neither must still name the owned-quest requirement')
    end)

    it('takes a bare action on an NPC key like the wrapped form', function()
        local quest = newQuest(997020)
        local finished = {}
        quest.sections =
        {
            {
                [zone] =
                {
                    Bare = quest:progressEvent('processEventBare'),
                    Wrapped = { onTrigger = quest:progressEvent('processEventWrapped') },

                    onFinish =
                    {
                        processEventBare = function() finished[#finished + 1] = 'bare' end,
                    },
                },
            },
        }

        local owned = makeOwnedQuest({ questId = 997020 })
        local player = makePlayer({ quests = { [997020] = owned } })
        local started = {}
        player.runEventFunction = function(_, functionName, _player, actor, eventId)
            assert(functionName == 'delegateEvent',
                'an NPC action must delegate its event')
            started[#started + 1] = { actor = actor, eventId = eventId }
        end

        local function route(routePlayer, npcName)
            local routed
            local co = coroutine.create(function()
                routed = bahamut.questDispatch.tryRouteEvent(routePlayer, {}, npcName)
            end)
            local parked, waitKind = coroutine.resume(co)
            assert(parked and waitKind == '_WAIT_EVENT',
                'an NPC action must park on the production event wait: ' ..
                tostring(waitKind))
            assert(coroutine.resume(co, true), 'the parked route must resume')
            return routed
        end

        assert(route(player, 'Bare') == true,
            'a bare action must route as its own trigger')
        assert(started[1].eventId == 'processEventBare' and
            started[1].actor == owned,
            'a bare action must resolve the owned-quest actor')
        assert(table.concat(finished, ',') == 'bare',
            'the zone completion table must serve a bare action event')

        assert(route(player, 'Wrapped') == true, 'the wrapped form must keep routing')
        assert(started[2].eventId == 'processEventWrapped' and
            started[2].actor == owned,
            'both NPC forms must reach the same delegation')

        -- An offer reads the same hook table a section does, so the same sugar
        -- has to arrive there as a trigger rather than as a hookless table.
        local offerActor = {}
        local offering = newQuest(997021)
        offering:addOffer(
            {
                [zone] = { Recruiter = offering:event('processEventOffer'):actor(offerActor) },
            })
        local stranger = makePlayer({ quests = {} })
        stranger.runEventFunction = player.runEventFunction

        assert(route(stranger, 'Recruiter') == true,
            'a bare action must route from an offer too')
        assert(started[3].eventId == 'processEventOffer' and
            started[3].actor == offerActor,
            'an offer keeps its own static actor')
    end)

    it('routes completion through the zone table and setFlagAction', function()
        local quest = newQuest(997007)
        local zoneCalls = {}
        quest.sections =
        {
            {
                [zone] =
                {
                    Yda = { onTrigger = function() return true end },
                    Papalymo =
                    {
                        onTrigger = function() return true end,
                        onFinish =
                        {
                            eventA = function() zoneCalls[#zoneCalls + 1] = 'npc' end,
                        },
                    },
                    onFinish =
                    {
                        eventA = quest:setFlagAction('DONE'),
                        eventB = function() zoneCalls[#zoneCalls + 1] = 'zoneB' end,
                    },
                },
            },
        }

        -- A lower tier on the same NPC: nothing the active section leaves
        -- unhandled may reach it.
        local lower = newQuest(997017)
        lower.sections =
        {
            {
                priority = bahamut.questPriority.DEFAULT,
                [zone] =
                {
                    Yda = { onTrigger = function() return true end },
                    onFinish =
                    {
                        eventA = function() zoneCalls[#zoneCalls + 1] = 'lower' end,
                        unknownEvent = function() zoneCalls[#zoneCalls + 1] = 'lower' end,
                    },
                },
            },
        }

        local owned, vars = makeOwnedQuest({ questId = 997007 })
        local player = makePlayer(
            {
                quests = { [997007] = owned, [997017] = makeOwnedQuest({ questId = 997017 }) },
            })
        local doneVar = 'Quest[997007]DONE'

        local outcome = bahamut.questDispatch.tryRouteEventFinish(
            player, {}, 'Yda', 'eventA')
        assert(vars[doneVar] == 1, 'the zone table must serve an NPC without one')
        assert(Action.isOutcome(outcome) and
            outcome.kind == Action.Outcome.NoAction,
            'a flag-setting completion reports no further action')

        vars[doneVar] = nil
        bahamut.questDispatch.tryRouteEventFinish(player, {}, 'Papalymo', 'eventA')
        assert(vars[doneVar] == nil and table.concat(zoneCalls, ',') == 'npc',
            'an NPC completion table still wins over the zone table')

        bahamut.questDispatch.tryRouteEventFinish(player, {}, 'Yda', 'unknownEvent')
        assert(vars[doneVar] == nil and #zoneCalls == 1,
            'an unkeyed event must not fall through to another entry')

        bahamut.questDispatch.tryRouteCoroutineComplete(
            player, {}, 'Yda', 'eventB')
        assert(zoneCalls[2] == 'zoneB',
            'a delegated completion name must key the zone table')
    end)

    it('derives ENpc icons and journal markers from one phase declaration', function()
        local quest = newQuest(997008)
        local flag = bahamut.questIcon
        local function talked(_player, _prog, activeQuest)
            return activeQuest:getFlag('DONE')
        end
        quest.phases =
        {
            [0] =
            {
                enpcs =
                {
                    { enpc = 11, icon = flag.MAP, when = talked, push = talked },
                    { enpc = 12, talk = false,    emote = true },
                },
                markers =
                {
                    { marker = 5001, when = talked },
                    5002,
                },
            },
            [10] =
            {
                enpcs = function(_player, _prog, activeQuest)
                    activeQuest:setENpc(99, flag.HIDE, false, false, true)
                end,
            },
        }

        local record = {}
        local owned, vars = makeOwnedQuest(
            {
                questId = 997008,
                record = record,
            })
        local player = makePlayer({ quests = { [997008] = owned } })

        quest.onStateChange(player, owned)
        assert(#record == 2, 'every declared ENpc emits one row')
        assert(record[1][1] == 11 and record[1][2] == flag.NONE and
            record[1][3] == true and record[1][4] == false and record[1][5] == false,
            'an inactive entry keeps its icon and conditional fields clear')
        assert(record[2][1] == 12 and record[2][2] == flag.NONE and
            record[2][3] == false and record[2][4] == true and record[2][5] == false,
            'declared talk and emote values pass through unchanged')
        assert(quest.getJournalMarkers(player, owned) == 5002,
            'an inactive marker is withheld')

        vars['Quest[997008]DONE'] = 1
        record = {}
        local activeOwned = makeOwnedQuest(
            {
                questId = 997008,
                charVars = vars,
                record = record,
            })
        quest.onStateChange(player, activeOwned)
        assert(record[1][2] == flag.MAP and record[1][5] == true,
            'the same condition drives the icon and the conditional fields')
        local first, second = quest.getJournalMarkers(player, activeOwned)
        assert(first == 5001 and second == 5002,
            'markers emit in declaration order')

        record = {}
        local phase10 = makeOwnedQuest({ phase = 10, record = record })
        quest.onStateChange(player, phase10)
        assert(record[1][1] == 99 and record[1][2] == flag.HIDE,
            'a phase may escape to a function for its own derivation')
        assert(quest.getJournalMarkers(player, phase10) == nil,
            'a phase without markers emits none')

        local function rejects(declaration)
            return not pcall(function()
                newQuest(997009).phases = declaration
            end)
        end
        assert(rejects({ [0] = { enpcs = { { enpc = 1, icons = 2 } } } }),
            'an unknown entry field must fail loudly')
        assert(rejects({ [0] = { enpc = { { enpc = 1 } } } }),
            'a misspelled container must fail loudly')
        assert(rejects({ [0] = { markers = { { marker = 5001, icon = 3 } } } }),
            'a marker entry must reject ENpc fields')
        assert(rejects({ [0] = { enpcs = { { enpc = 9, marker = 5001 } } } }),
            'an ENpc entry must reject marker fields')
        assert(rejects({ [0] = { markers = function() return {} end } }),
            'a marker list must be a list, not a function')
        assert(rejects({ [0] = { enpcs = { { icon = flag.MAP } } } }),
            'an ENpc entry with a mistyped enum path must fail loudly')
        assert(rejects({ [0] = { markers = { { when = talked } } } }),
            'a marker entry with a mistyped enum path must fail loudly')
        assert(rejects({ [0] = { markers = { 'MARKER_YDA' } } }),
            'a marker list must carry ids, not names')
        assert(rejects({ [0] = { enpcs = { 'MOMODI' } } }),
            'a bare ENpc entry must still be a bahamut.enpcClass member, not a name')
    end)

    it('accepts a bare enum value for an option-less ENpc row', function()
        local quest = newQuest(997019)
        quest.phases =
        {
            [0] =
            {
                enpcs =
                {
                    { enpc = 31, icon = bahamut.questIcon.MAP },
                    32,
                    33,
                },
            },
        }

        local record = {}
        local owned = makeOwnedQuest({ questId = 997019, record = record })
        local player = makePlayer({ quests = { [997019] = owned } })

        quest.onStateChange(player, owned)
        assert(#record == 3, 'a bare entry emits one setENpc row, same as a wrapped one')
        assert(record[2][1] == 32 and record[2][2] == bahamut.questIcon.NONE and
            record[2][3] == true and record[2][4] == false and record[2][5] == false,
            'a bare entry defaults exactly like an option-less wrapped entry')
        assert(record[3][1] == 33 and record[3][2] == bahamut.questIcon.NONE,
            'a second bare entry routes independently of the first')

        -- A bare entry and the equivalent wrapped
        -- { enpc = ... } entry must produce identical setENpc arguments.
        local wrapped = newQuest(997020)
        wrapped.phases = { [0] = { enpcs = { { enpc = 32 } } } }
        local wrappedRecord = {}
        local wrappedOwned = makeOwnedQuest({ questId = 997020, record = wrappedRecord })
        local wrappedPlayer = makePlayer({ quests = { [997020] = wrappedOwned } })
        wrapped.onStateChange(wrappedPlayer, wrappedOwned)

        assert(#wrappedRecord == 1 and
            record[2][1] == wrappedRecord[1][1] and
            record[2][2] == wrappedRecord[1][2] and
            record[2][3] == wrappedRecord[1][3] and
            record[2][4] == wrappedRecord[1][4] and
            record[2][5] == wrappedRecord[1][5],
            'a bare row must route identically to the wrapped form')
    end)

    it('derives every conditional ENpc field from a predicate', function()
        local quest = newQuest(997018)
        local flag = bahamut.questIcon
        local function emoteDone(_player, _prog, activeQuest)
            return activeQuest:getFlag('DONE')
        end
        local function pending(player, prog, activeQuest)
            return not emoteDone(player, prog, activeQuest)
        end
        quest.phases =
        {
            [0] =
            {
                enpcs =
                {
                    -- The emote argument tracks the same beat as the icon on
                    -- the quests that teach an emote per NPC.
                    { enpc = 21, icon = flag.MAP, when = pending,   emote = pending },
                    { enpc = 22, talk = pending,  push = emoteDone, when = false },
                },
            },
        }

        local record = {}
        local owned, vars = makeOwnedQuest(
            {
                questId = 997018,
                record = record,
            })
        local player = makePlayer({ quests = { [997018] = owned } })

        quest.onStateChange(player, owned)
        assert(record[1][2] == flag.MAP and record[1][4] == true,
            'a predicate emote must reach the wire argument as its result')
        assert(record[2][2] == flag.NONE and record[2][3] == true and
            record[2][5] == false,
            'a literal false when must gate without being called')

        vars['Quest[997018]DONE'] = 1
        record = {}
        local doneOwned = makeOwnedQuest(
            {
                questId = 997018,
                charVars = vars,
                record = record,
            })
        quest.onStateChange(player, doneOwned)
        assert(record[1][2] == flag.NONE and record[1][4] == false,
            'the same predicate clears the icon and the emote together')
        assert(record[2][3] == false and record[2][5] == true,
            'talk and push follow their own predicates')
    end)

    it('leaves a declared state-change callback in place', function()
        local quest = newQuest(997010)
        local called = false
        quest.onStateChange = function() called = true end
        quest.phases = { [0] = { enpcs = { { enpc = 11 } } } }

        local record = {}
        local owned = makeOwnedQuest({ record = record })
        quest.onStateChange(makePlayer({ quests = { [997010] = owned } }), owned)
        assert(called and #record == 0,
            'a hand-written callback outranks the derived one')
    end)

    -- The whole opening hook is the framework's, so the declaration is the only
    -- thing a city writes: the shared flow, the GM instance skip and the
    -- completion all have to come off it.
    it('installs the tutorial event hook from its declaration', function()
        local quest = newQuest(997030)
        local left = {}
        local owned = makeOwnedQuest({ questId = 997030 })
        owned.transition = function(_, spec)
            left[#left + 1] = 'transition:' .. spec.milestone .. ':' .. tostring(spec.cause)
            return 'applied'
        end
        quest.openingTutorial =
        {
            finalEvent = 'processEvent020_1',
            flow = 'grid',
            milestone = 'tutorial:complete',
            prog = { to = 10 },
            journal = { phase = 10 },
            onLeave = function() left[#left + 1] = 'leave' end,
        }
        assert(type(quest.onEventStarted) == 'function',
            'a tutorial declaration must install the framework event hook')

        local player = makePlayer(
            {
                quests = { [997030] = owned },
                vars = { ['Quest[997030]Prog'] = 0 },
            })
        player.abandonQuest = function() left[#left + 1] = 'abandon' end
        player.setCharVar = function(_, name, value)
            left[#left + 1] = 'setCharVar:' .. name .. ':' .. tostring(value)
        end

        local previousDirector = bahamut.tutorial
        bahamut.tutorial =
        {
            runOpening = function(runPlayer, _actor, tutorial)
                bahamut.quest.armCompletion(runPlayer, owned, 'coroutineComplete')
                return tutorial.getQuest(runPlayer)
            end,
        }
        local previousVar = bahamut.instance.gmTutorialQuestVar
        bahamut.instance.gmTutorialQuestVar = nil
        bahamut.quest.clearCompletions(0x300)
        quest.onEventStarted(player, {}, 'noticeEvent')

        -- The GM instance command marks the quest it granted, so the skip has to
        -- abandon that quest rather than finish it.
        bahamut.instance.gmTutorialQuestVar = 'gm_instance_tutorial_quest'
        player.getCharVar = function(_, name)
            return name == 'gm_instance_tutorial_quest' and 997030 or 0
        end
        bahamut.quest.clearCompletions(0x300)
        quest.onEventStarted(player, {}, 'noticeEvent')
        bahamut.tutorial = previousDirector
        bahamut.instance.gmTutorialQuestVar = previousVar

        assert(left[1] == 'transition:tutorial:complete:coroutineComplete' and
            left[2] == 'leave',
            'the hook must apply the armed completion and then leave; got ' ..
            table.concat(left, ','))
        assert(left[3] == 'abandon' and
            left[4] == 'setCharVar:gm_instance_tutorial_quest:0' and
            left[5] == 'leave' and left[6] == nil,
            'the GM skip must abandon, clear its var and leave without a transition')

        -- A file with its own hook keeps it; the default only fills a gap.
        local declared = newQuest(997031)
        local ownHook = function() end
        declared.onEventStarted = ownHook
        declared.openingTutorial = { finalEvent = 'processEvent020_1' }
        assert(declared.onEventStarted == ownHook,
            'a declared event hook outranks the framework default')

        local ok, err = pcall(function()
            newQuest(997032).openingTutorial = { finalEvnet = 'typo' }
        end)
        assert(not ok and tostring(err):find('unknown field', 1, true),
            'an unknown opening-tutorial field must fail at the declaration')
    end)

    it('grants a declared reward once at its own transition', function()
        local quest = newQuest(997023)
        local declared = { gil = 3000 }
        quest.rewards =
        {
            ['botanists:return'] = declared,
            ['completion:event'] = { exp = 200, gil = 6000 },
        }

        local granted = {}
        local results = { 'applied', 'alreadyApplied' }
        local applied = {}
        local owned = makeOwnedQuest({ questId = 997023 })
        owned.transition = function(_, spec)
            applied[#applied + 1] = spec.milestone
            return table.remove(results, 1) or 'alreadyApplied'
        end
        local player = makePlayer(
            {
                quests = { [997023] = owned },
                vars = { ['Quest[997023]Prog'] = 70 },
            })

        -- The grant path is a global the whole suite shares, so the double is
        -- taken back even when an assertion below stops the body.
        local previous = bahamut.questReward
        bahamut.questReward =
        {
            grant = function(grantPlayer, rewards)
                granted[#granted + 1] = { player = grantPlayer, rewards = rewards }
            end,
        }
        local ok, err = pcall(function()
            local advance = quest:transition(
                {
                    milestone = 'botanists:return',
                    prog = { to = 75 },
                    journal = { phase = 75 },
                })

            assert(advance(player, {}, owned, 'processEvent185', 'eventFinish') == 'applied',
                'the shorthand must still report its transition result')
            assert(#granted == 1 and granted[1].player == player and
                granted[1].rewards == declared,
                'the declared reward must reach the grant path unchanged')
            assert(advance(player, {}, owned, 'processEvent185', 'eventFinish') ==
                'alreadyApplied' and #granted == 1,
                'a replayed milestone must not pay a second time')

            -- The explicit form is the same beat written out, so it pays the same.
            results = { 'applied' }
            assert(quest:transition(player,
                {
                    milestone = 'completion:event',
                    prog = { from = 92, to = 93 },
                    cause = 'eventFinish',
                }) == 'applied')
            assert(#granted == 2 and granted[2].rewards.exp == 200 and
                granted[2].rewards.gil == 6000,
                'the explicit form must pay its declared reward')

            results = { 'applied' }
            assert(quest:transition(player,
                {
                    milestone = 'stump:exited',
                    prog = { from = 71, to = 72 },
                    cause = 'eventFinish',
                }) == 'applied')
            assert(#granted == 2, 'an undeclared milestone must pay nothing')
            assert(table.concat(applied, ',') ==
                'botanists:return,botanists:return,completion:event,stump:exited',
                'the reward path must not disturb the transitions themselves')
        end)
        bahamut.questReward = previous
        assert(ok, err)

        local function rejects(rewards)
            return not pcall(function()
                newQuest(997024).rewards = rewards
            end)
        end
        assert(rejects({ botanists = { gil = 1 } }),
            'a reward key must be a namespaced milestone')
        assert(rejects({ ['a:b'] = { gill = 1 } }),
            'an unknown reward field must fail loudly')
        assert(not rejects({ ['a:b'] = { items = { { itemId = 1 } } } }),
            'a declared item reward list must be accepted')
        assert(not rejects({ ['a:b'] = { items = { { itemId = 1, quantity = 2, quality = 1 } } } }),
            'item reward entries may carry quantity and quality')
        assert(rejects({ ['a:b'] = { items = { { item = 1 } } } }),
            'an unknown item reward field must fail loudly')
        assert(rejects({ ['a:b'] = { items = { { quantity = 2 } } } }),
            'an item reward entry without an itemId must fail loudly')
        assert(rejects({ ['a:b'] = { items = 5 } }),
            'a non-list items reward must fail loudly')
        assert(rejects({ ['a:b'] = { items = {} } }),
            'an empty items reward list must fail loudly')
        assert(rejects({ ['a:b'] = { items = { itemId = 1 } } }),
            'a map-shaped items reward must fail loudly')
    end)

    it('defaults the opening tutorial lookup and delegate', function()
        local quest = newQuest(997011)
        quest.openingTutorial = { finalEvent = 'processEvent020_1' }

        local owned = makeOwnedQuest()
        local player = makePlayer({ quests = { [997011] = owned } })
        assert(quest.openingTutorial.getQuest(player) == owned,
            'the default lookup reads the declared quest id')

        local calls
        local previous = _G.callClientFunction
        _G.callClientFunction = function(...) calls = { select('#', ...), ... } end
        quest.openingTutorial.delegate(player, owned, 'processTtrBtl001')
        _G.callClientFunction = previous
        assert(calls[1] == 8 and calls[2] == player and calls[3] == 'delegateEvent' and
            calls[4] == player and calls[5] == owned and
            calls[6] == 'processTtrBtl001' and calls[7] == nil,
            'the default delegate keeps the owned-quest event shape')

        local declared = function() end
        local other = newQuest(997012)
        other.openingTutorial = { getQuest = declared, delegate = declared }
        assert(other.openingTutorial.getQuest == declared and
            other.openingTutorial.delegate == declared,
            'a declared lookup or delegate is never replaced')
    end)

    it('resolves handle operations from the acting player', function()
        local quest = newQuest(997025)
        local owned, _values, record = makeOwnedQuest({ questId = 997025 })
        owned.clearQuestData = function() record[#record + 1] = 'clear' end
        local player = makePlayer({ quests = { [997025] = owned } })

        quest:clearQuestData(player)
        quest:updateENpcs(player)
        assert(table.concat(record, ',') == 'clear,enpcs',
            'the player form must reach the owned handle operations')

        quest:clearQuestData(owned)
        quest:updateENpcs(owned)
        assert(table.concat(record, ',') == 'clear,enpcs,clear,enpcs',
            'the handle form must keep working unchanged')

        local strangerOk, strangerErr = pcall(function()
            quest:updateENpcs(makePlayer({ quests = {} }))
        end)
        local _flagOk, flagErr = pcall(function()
            quest:getFlag(makePlayer({ quests = {} }), 'DONE')
        end)
        assert(not strangerOk and
            strangerErr:find('requires the player to own quest 997025', 1, true) ~= nil and
            flagErr:find('requires the player to own quest 997025', 1, true) ~= nil,
            'a player without the quest fails the way the flag form fails')
        assert(not pcall(function() quest:clearQuestData(nil) end),
            'an operation with no subject fails loudly')
    end)

    it('threads completion provenance from the dispatch to the transition', function()
        local quest = newQuest(997026)
        local advance = quest:transition(
            {
                milestone = 'tutorial:content',
                prog = { to = 5 },
                journal = { phase = 5 },
            })
        local trailing = {}
        quest.sections =
        {
            {
                [zone] =
                {
                    Yda = { onTrigger = function() end },

                    onFinish =
                    {
                        eventA = advance,
                        eventB = advance:andThen(function(player)
                            trailing[#trailing + 1] = player
                        end),
                        eventC = function(player)
                            return advance(player)
                        end,
                    },
                },
            },
        }

        local applied = {}
        local results = { 'applied', 'applied', 'replayed' }
        local owned = makeOwnedQuest({ questId = 997026 })
        owned.transition = function(_self, spec)
            applied[#applied + 1] = spec
            return table.remove(results, 1)
        end
        local player = makePlayer(
            {
                quests = { [997026] = owned },
                vars =
                {
                    ['Quest[997026]Prog'] = 3,
                },
            })

        bahamut.questDispatch.tryRouteEventFinish(player, {}, 'Yda', 'eventA')
        assert(#applied == 1 and applied[1].cause == 'eventFinish' and
            applied[1].prog.from == 3 and applied[1].prog.to == 5,
            'an event-finish completion reaches the engine as eventFinish')

        bahamut.questDispatch.tryRouteCoroutineComplete(player, {}, 'Yda', 'eventB')
        assert(#applied == 2 and applied[2].cause == 'coroutineComplete',
            'a delegated completion reaches the engine as coroutineComplete')
        assert(#trailing == 1 and trailing[1] == player,
            'a composed continuation runs on the applying transition')

        bahamut.questDispatch.tryRouteCoroutineComplete(player, {}, 'Yda', 'eventB')
        assert(#applied == 3 and #trailing == 1,
            'a replayed transition stops before its continuation')

        results = { 'applied' }
        assert(bahamut.questDispatch.tryRouteEventFinish(
                player, {}, 'Yda', 'eventC') ~= nil and #applied == 4 and
            applied[4].cause == 'eventFinish',
            'a hand-written handler reads the same record')

        -- A trigger is an event start, which cannot advance Prog, so no
        -- record may survive into one.
        quest.sections[1][zone].Yda.onTrigger = function(routedPlayer)
            advance(routedPlayer)
        end
        bahamut.quest.armCompletion(player, owned, 'coroutineComplete')
        local startOk = pcall(function()
            bahamut.questDispatch.tryRouteEvent(player, {}, 'Yda')
        end)
        assert(not startOk and #applied == 4,
            'an event start has no completion to borrow')
    end)

    it('routes a bare transition value the way its result always routed', function()
        local quest = newQuest(997027)
        quest.sections =
        {
            {
                [zone] =
                {
                    Yda =
                    {
                        onTrigger = function() end,

                        onFinish =
                        {
                            eventA = quest:transition(
                                {
                                    milestone = 'step:done',
                                    prog = { to = 2 },
                                }),
                            eventB = function()
                                return 'applied'
                            end,
                        },
                    },
                },
            },
        }

        local owned = makeOwnedQuest({ questId = 997027 })
        owned.transition = function() return 'applied' end
        local player = makePlayer({ quests = { [997027] = owned } })

        local action = bahamut.questDispatch.tryRouteEventFinish(
            player, {}, 'Yda', 'eventA')
        local closure = bahamut.questDispatch.tryRouteEventFinish(
            player, {}, 'Yda', 'eventB')
        assert(Action.isOutcome(action) and action.kind == closure.kind and
            action.value == closure.value,
            'a declared transition routes as the closure that returns its result')
        assert(action.kind == Action.Outcome.Handled and action.value == 'applied',
            'the completion result reaches the routing outcome unchanged')
    end)

    it('leaves no completion record behind when a handler raises', function()
        local quest = newQuest(997028)
        quest.sections =
        {
            {
                [zone] =
                {
                    Yda =
                    {
                        onTrigger = function() error('trigger fault', 0) end,

                        onFinish =
                        {
                            eventA = function() error('completion fault', 0) end,
                        },
                    },
                },
            },
        }

        local owned = makeOwnedQuest({ questId = 997028 })
        local player = makePlayer({ quests = { [997028] = owned } })

        local finishOk, finishErr = pcall(
            bahamut.questDispatch.tryRouteEventFinish, player, {}, 'Yda', 'eventA')
        assert(not finishOk and finishErr == 'completion fault',
            'a raising completion handler must keep raising')
        assert(bahamut.quest.takeCompletion(player) == nil,
            'a raised completion leaves no record for the next call')

        bahamut.quest.armCompletion(player, owned, 'coroutineComplete')
        local triggerOk = pcall(
            bahamut.questDispatch.tryRouteEvent, player, {}, 'Yda')
        assert(not triggerOk and bahamut.quest.takeCompletion(player) == nil,
            'a raising trigger handler restores nothing it cleared')
    end)

    it('admits a consume reward only on a native settlement', function()
        local native = newQuest(997037)
        native.settlement = 'native'
        native.rewards =
        {
            ['completion:event'] = { exp = 1, consume = { { itemId = 11000251, quantity = 1, package = 100 } } },
        }
        assert(native.rewards['completion:event'].consume[1].itemId == 11000251)

        local function rejects(settlement, consume, expected)
            local ok, err = pcall(function()
                local quest = newQuest(997038)
                if settlement ~= nil then
                    quest.settlement = settlement
                end

                quest.rewards = { ['completion:event'] = { consume = consume } }
            end)
            assert(not ok and tostring(err):find(expected, 1, true),
                'expected a consume rejection naming ' .. expected .. ', got ' .. tostring(err))
        end

        rejects(nil, { { itemId = 1, quantity = 1, package = 100 } }, 'quest.settlement')
        rejects('native', {}, 'one to four')
        rejects('native',
            {
                { itemId = 1, quantity = 1, package = 100 },
                { itemId = 2, quantity = 1, package = 100 },
                { itemId = 3, quantity = 1, package = 100 },
                { itemId = 4, quantity = 1, package = 100 },
                { itemId = 5, quantity = 1, package = 100 },
            }, 'one to four')
        rejects('native', { { itemId = 1, quantity = 1 } }, 'package')
        rejects('native', { { itemId = 1, quantity = 0, package = 100 } }, 'positive integer')
        rejects('native', { { itemId = 1, quantity = 1, package = 100, quality = 1 } }, 'unknown field')
    end)
end)
