-----------------------------------
-- Dispatch fixture: Limsa Lominsa
-----------------------------------

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/quest_icon.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/journal_marker.lua')

local loadDispatchQuest = bahamut.test.dispatch.loadQuest

if not (bahamut and bahamut.test and bahamut.test.msq and bahamut.test.msq.loadFixtureScript) then
    dofile('scripts/tests/helpers/msq_sandbox.lua')
end

local callsContain = bahamut.test.msq.entity.callsContain
local callIndex = bahamut.test.msq.handoff.callIndex

local dispatchRows =
{
    {
        name = 'Shapeless Melody',
        questPath = 'scripts/quests/main_scenario/Limsa_Lominsa/01_Shapeless_Melody.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: Shapeless Melody
            -----------------------------------

            -- Loaded once, before any reset() call below, so the director registry
            -- stays empty for the rest of this row's tests (reset() clears it and
            -- nothing here reloads it).
            dofile('scripts/globals/tutorial.lua')

            local npcRoute = bahamut.test.dispatch.npcRoute

            local function completionFor(quest, zoneId, name, eventName)
                for _, section in ipairs(quest.sections or {}) do
                    local npcs = section[zoneId]
                    if npcs and npcs[name] then
                        local entry = npcs[name]
                        local onFinish = type(entry) == 'table' and entry.onFinish or nil
                        onFinish = onFinish or npcs.onFinish
                        if onFinish and onFinish[eventName] then
                            return onFinish[eventName]
                        end
                    end
                end
            end

            describe('Quest dispatch', function()
                it('owns the ship conversations and tutorial flag completions', function()
                    local quest = loadDispatchQuest(row)
                    for _, name in ipairs(
                        {
                            'Anxious_Adventurer', 'Astute_Merchant', 'Austere_Adventurer',
                            'Baby_Faced_Adventurer', 'Cultivated_Tender', 'Exit_Door',
                            'Grinning_Adventurer', 'Indifferent_Passerby', 'Lanky_Traveler',
                            'Prattling_Adventurer', 'Rostnsthal', 'Shadowy_Traveler',
                            'Tipsy_Adventurer', 'Undignified_Adventurer',
                            'Voluptuous_Vixen', 'Well_Traveled_Merchant',
                        }) do
                        assert(npcRoute(quest, bahamut.zone.RHOTANO_SEA_193, name),
                            name .. ' must be quest-owned')
                    end

                    local rost = npcRoute(quest, bahamut.zone.RHOTANO_SEA_193, 'Rostnsthal')
                    assert(rost.onPush and rost.onTrigger and completionFor(
                            quest, bahamut.zone.RHOTANO_SEA_193, 'Rostnsthal', 'processTtrNomal003'),
                        'Rostnsthal must preserve push, talk, and completion routes')
                    -- Each mini-tutorial records its own flag through the framework action.
                    for _, event in ipairs(
                        {
                            'processTtrMini001', 'processTtrMini002', 'processTtrMini003',
                        }) do
                        local npcName = event == 'processTtrMini001' and 'Rostnsthal'
                            or (event == 'processTtrMini002' and 'Voluptuous_Vixen'
                                or 'Baby_Faced_Adventurer')
                        assert(completionFor(
                                quest, bahamut.zone.RHOTANO_SEA_193, npcName, event),
                            event .. ' must own a flag completion')
                    end
                end)

                it('derives phase-zero icons and markers from the mini-tutorial flags', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon
                    local marker = bahamut.journalMarker.shapelessMelody

                    local function drive(phase, flags)
                        local recorded = {}
                        local talked = {}
                        local pushed = {}
                        local owned =
                        {
                            questId = bahamut.quest.mainScenario.SHAPELESS_MELODY,
                            getPhase = function() return phase end,
                            getQuestFlag = function(_self, bit) return flags[bit] == true end,
                            getFlag = bahamut.handleMethods.quest.getFlag,
                            setENpc = function(_self, classId, state, talk, emote, push)
                                recorded[classId] = state
                                talked[classId] = talk
                                pushed[classId] = push
                            end,
                        }
                        -- The opener moves Prog and the journal phase together, so the
                        -- seeded phase is the honest answer for a Prog read.
                        local player =
                        {
                            getQuest = function() return owned end,
                            getCharVar = function(_self, name)
                                return name:match('Prog$') and phase or 0
                            end,
                        }
                        quest.onStateChange(player, owned)
                        local markers = {}
                        local ordered = { quest.getJournalMarkers(player, owned) }
                        for _, id in ipairs(ordered) do
                            markers[id] = true
                        end

                        return recorded, markers, pushed, talked, ordered
                    end

                    local recorded, markers, pushed = drive(0, {})
                    assert(recorded[enpc.ROSTNSTHAL] == icon.MAP and pushed[enpc.ROSTNSTHAL] == true,
                        'a fresh crossing marks Rostnsthal and lets him be walked into')
                    assert(recorded[enpc.VOLUPTUOUS_VIXEN] == icon.NONE
                        and recorded[enpc.BABYFACED_ADVENTURER] == icon.NONE,
                        'the two mini-tutors stay dark until Rostnsthal has spoken')
                    assert(markers[marker.ROSTNSTHAL] and not markers[marker.VIXEN]
                        and not markers[marker.EXIT_DOOR],
                        'a fresh crossing marks Rostnsthal only')

                    recorded, markers, pushed = drive(0, { [0] = true })
                    assert(recorded[enpc.ROSTNSTHAL] == icon.NONE
                        and pushed[enpc.ROSTNSTHAL] == false,
                        'Rostnsthal goes dark and stops pushing once he has been talked to')
                    assert(recorded[enpc.VOLUPTUOUS_VIXEN] == icon.MAP
                        and recorded[enpc.BABYFACED_ADVENTURER] == icon.MAP,
                        'both mini-tutors light up after the first talk')
                    assert(markers[marker.VIXEN] and markers[marker.BABYFACED]
                        and not markers[marker.ROSTNSTHAL],
                        'the journal points at the two mini-tutors')

                    recorded, markers = drive(0, { [0] = true, [8] = true, [16] = true })
                    assert(recorded[enpc.ROSTNSTHAL] == icon.MAP,
                        'Rostnsthal takes the objective back for his own mini-tutorial')
                    assert(markers[marker.ROSTNSTHAL] and not markers[marker.EXIT_DOOR],
                        'the exit door stays unmarked while a mini-tutorial is owed')

                    recorded, markers, pushed = drive(0, { [0] = true, [4] = true, [8] = true, [16] = true })
                    assert(recorded[enpc.LIMSA_EXIT_TRIGGER] == icon.HIDE
                        and pushed[enpc.LIMSA_EXIT_TRIGGER] == true,
                        'all three mini-tutorials done opens the Wench door')
                    assert(markers[marker.EXIT_DOOR] and not markers[marker.ROSTNSTHAL],
                        'the journal points at the exit door once the tutorials are done')

                    local talked, ordered
                    recorded, markers, pushed, talked, ordered = drive(10, {})
                    assert(recorded[enpc.HOB] == icon.MAP, 'Hob owns the phase-ten objective')
                    assert(talked[enpc.PRIVAREA_PAST_EXIT] == false
                        and pushed[enpc.PRIVAREA_PAST_EXIT] == true,
                        'the private-area exit is a push-only trigger')
                    assert(#ordered == 1 and ordered[1] == marker.HOB,
                        'phase ten marks Hob alone')
                end)

                it('gates Hob and Exit Door accepted and declined results', function()
                    local quest = loadDispatchQuest(row)
                    local exitDoor = completionFor(quest, bahamut.zone.RHOTANO_SEA_193,
                        'Exit_Door', 'processEventNewRectAsk')
                    local hob = completionFor(quest, bahamut.zone.LIMSA_LOMINSA,
                        'Hob', 'processEvent020_9')
                    local hobPast = completionFor(quest, bahamut.zone.LIMSA_LOMINSA_230,
                        'Hob_MasterPast_1', 'processEvent020_9')
                    assert(exitDoor, 'Exit_Door must own the shared completion route')
                    assert(hob and hobPast,
                        'Hob and MasterPast Hob must own shared completion routes')

                    local function makeFixture()
                        local calls =
                        {
                            events = {},
                            transition = nil,
                            contentArea = false,
                            director = false,
                            zoneContent = false,
                            completedOld = false,
                            addedNew = false,
                        }
                        local director =
                        {
                            startDirector = function() calls.director = true end,
                        }
                        local area =
                        {
                            getContentDirector = function() return director end,
                        }
                        local zone =
                        {
                            createContentArea = function()
                                calls.contentArea = true
                                return area
                            end,
                        }
                        local owned =
                        {
                            transition = function(_self, value)
                                calls.transition = value
                                return 'applied'
                            end,
                        }
                        local player =
                        {
                            getQuest = function() return owned end,
                            getZone = function() return zone end,
                            completeQuest = function(_self, id) calls.completedOld = id end,
                            addQuest = function(_self, id) calls.addedNew = id end,
                            sendGameMessage = function() end,
                            endEvent = function() end,
                            addDirector = function() end,
                            kickEvent = function() end,
                            setLoginDirector = function() end,
                        }
                        return calls, owned, player
                    end

                    local oldGetStaticActor = _G.getStaticActor
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    _G.getStaticActor = function(name) return { name = name } end
                    local activeCalls
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                        activeCalls.events[#activeCalls.events + 1] = eventName
                        return true
                    end
                    _G.getWorldManager = function()
                        return
                        {
                            changeZoneContent = function() activeCalls.zoneContent = true end,
                            changeZone = function() activeCalls.zoneContent = true end,
                        }
                    end

                    local calls, owned, player = makeFixture()
                    activeCalls = calls
                    exitDoor(player, {}, owned, 'processEventNewRectAsk', 'coroutineComplete', 1)
                    assert(calls.transition and calls.transition.prog.from == 0
                        and calls.transition.prog.to == 5
                        and calls.transition.cause == 'coroutineComplete',
                        'accepted Exit Door must transition Prog 0 -> 5 at its own provenance')
                    assert(calls.events[1] == 'processEvent000_2'
                        and calls.contentArea and calls.director and calls.zoneContent,
                        'accepted Exit Door must run the full content startup sequence')

                    calls, owned, player = makeFixture()
                    activeCalls = calls
                    exitDoor(player, {}, owned, 'processEventNewRectAsk', 'eventFinish', 0)
                    assert(calls.transition == nil and not calls.contentArea and not calls.zoneContent,
                        'declined Exit Door must not advance or start content')

                    calls, owned, player = makeFixture()
                    activeCalls = calls
                    hob(player, {}, owned, 'processEvent020_9', 'eventFinish', 1)
                    assert(calls.completedOld == bahamut.quest.mainScenario.SHAPELESS_MELODY
                        and calls.addedNew == bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN
                        and calls.zoneContent,
                        'accepted Hob must hand off to Treasures')

                    calls, owned, player = makeFixture()
                    activeCalls = calls
                    hobPast(player, {}, owned, 'processEvent020_9', 'coroutineComplete', nil)
                    assert(not calls.completedOld and not calls.addedNew and not calls.zoneContent,
                        'declined Hob must leave the quest and zone unchanged')

                    _G.getStaticActor = oldGetStaticActor
                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldManager = oldGetWorldManager
                end)
            end)
        end,
    },
    {
        name = 'Legends Adrift',
        questPath = 'scripts/quests/main_scenario/Limsa_Lominsa/03_Legends_Adrift.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: Legends Adrift
            -----------------------------------

            dofile('scripts/enum/message_type.lua')

            local LEGENDS_ADRIFT = bahamut.quest.mainScenario.LEGENDS_ADRIFT

            local function makeFixture(phase)
                local rec =
                {
                    calls = {},
                    phase = phase,
                    markers = {},
                    icons = {},
                    talked = {},
                    pushed = {},
                }
                local owned
                owned =
                {
                    questId = LEGENDS_ADRIFT,
                    getPhase = function() return rec.phase end,
                    getQuestFlag = function() return false end,
                    transition = function(_self, spec)
                        rec.transition = spec
                        rec.calls[#rec.calls + 1] = 'transition:' .. tostring(spec.milestone)
                        rec.phase = spec.prog.to
                        return 'applied'
                    end,
                    newNpcLsMsg = function(_self, sheetRow)
                        rec.calls[#rec.calls + 1] = 'newNpcLsMsg:' .. tostring(sheetRow)
                    end,
                    readNpcLsMsg = function() rec.calls[#rec.calls + 1] = 'readNpcLsMsg' end,
                    endOfNpcLsMsgs = function() rec.calls[#rec.calls + 1] = 'endOfNpcLsMsgs' end,
                    updateENpcs = function() rec.calls[#rec.calls + 1] = 'updateENpcs' end,
                    setENpc = function(_self, classId, state, talk, emote, push)
                        rec.icons[classId] = state
                        rec.talked[classId] = talk
                        rec.pushed[classId] = push
                    end,
                }
                local player =
                {
                    getQuest = function() return owned end,
                    getCharVar = function(_self, name)
                        return name:match('Prog$') and rec.phase or 0
                    end,
                    endEvent = function() rec.calls[#rec.calls + 1] = 'endEvent' end,
                    addQuest = function(_self, id) rec.addedQuest = id end,
                    completeQuest = function(_self, target) rec.completed = target end,
                    sendGameMessageLocalizedDisplayName = function(_self, _owner, textId, channel, displayId)
                        rec.calls[#rec.calls + 1] = 'npcLs:' .. tostring(textId)
                        rec.channel = channel
                        rec.displayId = displayId
                    end,
                }
                return rec, player, owned
            end

            local function npcAt(classId)
                return { getActorClassId = function() return classId end }
            end

            describe('Phases and engine beats', function()
                it('derives its per-phase icons and markers from one declaration', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon
                    local marker = bahamut.journalMarker.legendsAdrift

                    local function drive(phase)
                        local rec, player, owned = makeFixture(phase)
                        quest.onStateChange(player, owned)
                        rec.journal = { quest.getJournalMarkers(player, owned) }
                        return rec
                    end

                    local rec = drive(0)
                    assert(rec.icons[enpc.BADERON] == icon.NONE,
                        'Baderon goes dark once the Echo is the objective')
                    assert(rec.talked[enpc.TRIGGER_ADVGUILD] == false
                        and rec.pushed[enpc.TRIGGER_ADVGUILD] == true
                        and rec.icons[enpc.TRIGGER_ADVGUILD] == icon.HIDE,
                        'the Wench Echo trigger is push-only and states HIDE explicitly')
                    assert(#rec.journal == 1
                        and rec.journal[1] == marker.TRIGGER_ADVGUILD,
                        'phase zero marks the Wench Echo trigger')

                    rec = drive(30)
                    assert(rec.pushed[enpc.TRIGGER_MRD] == true
                        and rec.icons[enpc.TRIGGER_MRD] == icon.HIDE
                        and rec.icons[enpc.WAEKBYRT] == icon.NONE,
                        'the Astalicia hold is reached by walking into its trigger')
                    assert(rec.journal[1] == marker.TRIGGER_MRD_LOWER,
                        'phase thirty marks the Astalicia hold')

                    rec = drive(60)
                    assert(rec.pushed[enpc.TRIGGER_FSH] == true
                        and rec.icons[enpc.TRIGGER_FSH] == icon.HIDE,
                        'the fisherman trigger is push-only and states HIDE explicitly')

                    rec = drive(70)
                    assert(rec.pushed[enpc.TRIGGER_SEAFLD] == true
                        and rec.icons[enpc.TRIGGER_SEAFLD] == icon.HIDE,
                        'the sea-field trigger is push-only and states HIDE explicitly')

                    rec = drive(90)
                    assert(rec.icons[enpc.PTAHJHA] == icon.MAP
                        and rec.icons[enpc.NNMULIKA] == icon.NONE,
                        "P'tahjha owns the Mealvaan's Gate objective")
                    assert(rec.journal[1] == marker.PTAHJHA, 'phase ninety marks P\'tahjha')

                    rec = drive(100)
                    assert(rec.pushed[enpc.TRIGGER_ACN_LOWER] == true
                        and rec.icons[enpc.TRIGGER_ACN_LOWER] == icon.HIDE,
                        'the lower arcanist trigger is push-only and states HIDE explicitly')

                    rec = drive(110)
                    assert(rec.pushed[enpc.TRIGGER_ACN_UPPER] == true
                        and rec.icons[enpc.TRIGGER_ACN_UPPER] == icon.HIDE,
                        'the upper arcanist trigger is push-only and states HIDE explicitly')

                    rec = drive(120)
                    assert(#rec.journal == 0,
                        'the pearl call before the reward carries no map marker')

                    rec = drive(122)
                    assert(rec.icons[enpc.BADERON] == icon.PLATE,
                        'the reward turn-in shows Baderon the plate icon')
                    assert(rec.journal[1] == marker.BADERON,
                        'the reward phase marks Baderon')
                end)

                it('advances the Wench Echo push beat and closes the event', function()
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned = makeFixture(0)
                    local delegated = {}
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                        delegated[#delegated + 1] = eventName
                    end
                    _G.getWorldManager = function()
                        return
                        {
                            warpToPublicArea = function() end,
                            warpToPosition = function() end,
                            warpToPrivateArea = function() end,
                        }
                    end

                    quest.onPush(player, owned, npcAt(bahamut.enpcClass.TRIGGER_ADVGUILD))

                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldManager = oldGetWorldManager
                    assert(delegated[1] == 'processEvent210',
                        'the Echo trigger delegates processEvent210')
                    assert(rec.transition and rec.transition.prog.from == 0
                        and rec.transition.prog.to == 10
                        and rec.transition.cause == 'coroutineComplete'
                        and rec.transition.milestone == 'adventurers:guild',
                        'the Echo trigger advances Prog 0 -> 10 on its completing slice')
                    assert(callsContain(rec, 'endEvent') and callsContain(rec, 'updateENpcs'),
                        'a push beat still closes its event and refreshes the ENpc list')
                end)

                it('reads each linkpearl pack and advances only where the pack ends a phase', function()
                    local quest = loadDispatchQuest(row)

                    local function readPack(phase, step)
                        local rec, player, owned = makeFixture(phase)
                        quest.onNpcLS(player, owned, 1, step)
                        return rec
                    end

                    local rec = readPack(50, 1)
                    assert(callsContain(rec, 'npcLs:57') and callsContain(rec, 'readNpcLsMsg'),
                        'the first pearl line keeps the pack open')
                    assert(rec.channel == bahamut.messageType.NPC_LINKSHELL
                        and rec.displayId == 1000015,
                        'pearl lines are sent on the NPC linkshell with the sender display id')
                    -- Answering the call is what advances the phase, so the first line of the
                    -- pack carries the journal write and the rest of the pack re-reads at 60.
                    assert(rec.transition and rec.transition.prog.to == 60
                        and rec.transition.milestone == 'linkshell:060',
                        'the SEQ_050 pearl read advances to the Fishermen\'s guild')

                    rec = readPack(50, 3)
                    assert(callsContain(rec, 'npcLs:59') and callsContain(rec, 'endOfNpcLsMsgs'),
                        'the last line of a pack ends the pack')

                    rec = readPack(60, 1)
                    assert(callsContain(rec, 'npcLs:57') and rec.transition == nil,
                        'the same pack re-reads at the phase it advanced to, without advancing')

                    rec = readPack(80, 1)
                    assert(callsContain(rec, 'npcLs:92'), 'phase eighty reads the second pack')
                    rec = readPack(80, 3)
                    assert(rec.transition and rec.transition.prog.to == 90
                        and rec.transition.milestone == 'linkshell:090',
                        'the SEQ_080 pearl read advances to P\'tahjha')

                    rec = readPack(120, 2)
                    assert(callsContain(rec, 'npcLs:141') and callsContain(rec, 'endOfNpcLsMsgs'),
                        'the closing pack is two lines long')
                    assert(rec.transition and rec.transition.prog.to == 122
                        and rec.transition.milestone == 'linkshell:122',
                        'the SEQ_120 pearl read opens the reward turn-in')

                    rec = readPack(70, 1)
                    assert(rec.transition == nil and not callsContain(rec, 'readNpcLsMsg'),
                        'a phase with no pack armed reads nothing')
                end)

                it('cannot be accepted until Treasures of the Main is complete', function()
                    local quest = loadDispatchQuest(row)
                    local function playerWith(completed, level)
                        return
                        {
                            hasQuest = function() return false end,
                            hasCompletedQuest = function(_self, id)
                                return completed[id] == true
                            end,
                            getClassLevel = function() return level end,
                        }
                    end
                    local previous = bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN
                    assert(quest.canAcceptQuest(playerWith({}, 50)) == false,
                        'the offer must stay hidden while Treasures of the Main is unfinished')
                    assert(quest.canAcceptQuest(playerWith({ [previous] = true }, 7)) == false,
                        'the offer requires level 8')
                    assert(quest.canAcceptQuest(playerWith({ [previous] = true }, 8)) == true,
                        'completing Treasures of the Main at level 8 opens the offer')
                end)

                it('turns the tale in at the public Baderon section route', function()
                    local quest = loadDispatchQuest(row)
                    local completion
                    for _, section in ipairs(quest.sections or {}) do
                        local zoneTable = section[bahamut.zone.LIMSA_LOMINSA]
                        local onFinish = zoneTable and zoneTable.onFinish
                        completion = completion or (onFinish and onFinish['processEventComplete'])
                        if zoneTable then
                            assert(zoneTable['Baderon'] ~= nil,
                                'the reward section routes the public Baderon actor')
                        end
                    end

                    assert(completion, 'the reward section owns its completion')

                    local rec, player, owned = makeFixture(122)
                    local graphic
                    local npc = { setQuestGraphic = function(_self, _player, value) graphic = value end }
                    bahamut.quest.clearCompletions(0)
                    bahamut.quest.armCompletion(player, owned, 'eventFinish')
                    local paid = {}
                    local savedQuestReward = bahamut.questReward
                    bahamut.questReward =
                    {
                        grant = function(_player, reward) paid[#paid + 1] = reward end,
                    }
                    local oldCallClientFunction = _G.callClientFunction
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName, ...)
                        rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                    end
                    completion(player, npc, owned, 'processEventComplete', 'eventFinish', nil)
                    _G.callClientFunction = oldCallClientFunction
                    bahamut.questReward = savedQuestReward
                    local sqrwaAt, transitionAt
                    for index, call in ipairs(rec.calls) do
                        if call == 'delegateEvent:sqrwa' then sqrwaAt = sqrwaAt or index end

                        if call:match('^transition:completion') then transitionAt = transitionAt or index end
                    end

                    assert(sqrwaAt ~= nil and transitionAt ~= nil and sqrwaAt < transitionAt,
                        'the reward dialog must park before completion:event records')
                    assert(#paid == 1 and paid[1].exp == 300 and paid[1].gil == 15000,
                        'the turn-in pays the declared reward once')
                    assert(rec.transition and rec.transition.prog.from == 122
                        and rec.transition.prog.to == 123
                        and rec.transition.journal.phase == 123
                        and rec.transition.cause == 'eventFinish',
                        'the turn-in advances Prog 122 -> 123 at its recorded provenance')
                    assert(rec.completed == bahamut.quest.mainScenario.LEGENDS_ADRIFT,
                        'the turn-in completes the quest by its id')
                    assert(graphic == nil,
                        'the turn-in handler makes no quest graphic write of its own')
                end)

                it('accepts from the public Baderon offer on the resumed scene', function()
                    local quest = loadDispatchQuest(row)

                    local offers = rawget(quest, '_offerList')
                    assert(offers and #offers == 1,
                        'Legends Adrift should declare exactly one offer group')
                    local zoneTable = offers[1][bahamut.zone.LIMSA_LOMINSA]
                    local npcSpec = zoneTable and zoneTable['Baderon']
                    assert(npcSpec and type(npcSpec.onTrigger) == 'function',
                        'the offer must key the public Baderon actor with an onTrigger')
                    assert(npcSpec.onSpawnGraphic == bahamut.questGraphic.AVAILABLE,
                        'the offer marker comes from onSpawnGraphic, not a phase declaration')

                    local oldGetStaticActor = _G.getStaticActor
                    local oldCallClientFunction = _G.callClientFunction
                    _G.getStaticActor = function(name) return { name = name } end
                    local calls = {}
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                        calls[#calls + 1] = 'delegateEvent:' .. tostring(eventName)
                        return true
                    end

                    local addedQuest
                    local startTransition
                    local owned =
                    {
                        getCharVar = function() return 0 end,
                        transition = function(_self, value)
                            startTransition = value
                            calls[#calls + 1] = 'transition:' .. tostring(value.milestone)
                            return 'applied'
                        end,
                    }
                    local player =
                    {
                        runEventFunction = function() end,
                        addQuest = function(_self, id) addedQuest = id end,
                        getQuest = function() return owned end,
                        getCharVar = function() return 0 end,
                        endEvent = function() calls[#calls + 1] = 'endEvent' end,
                    }
                    local savedWorldManager = _G.getWorldManager
                    _G.getWorldManager = function()
                        return
                        {
                            warpToPrivateArea = function() calls[#calls + 1] = 'warpToPrivateArea' end,
                        }
                    end
                    local action = npcSpec.onTrigger(player, {})
                    action:perform(player)
                    _G.getWorldManager = savedWorldManager

                    _G.getStaticActor = oldGetStaticActor
                    _G.callClientFunction = oldCallClientFunction
                    assert(calls[1] == 'delegateEvent:processEvent200', 'accepting delegates processEvent200')
                    assert(addedQuest == quest.questId, 'accepting grants the quest by its own id')
                    assert(startTransition and startTransition.milestone == 'quest:start'
                        and startTransition.prog.to == 0
                        and startTransition.cause == 'coroutineComplete',
                        'accepting seeds the start milestone at Prog 0 on the resumed coroutine')

                    local transitionAt, endEventAt, warpAt
                    for index, call in ipairs(calls) do
                        if call == 'transition:quest:start' then transitionAt = transitionAt or index end

                        if call == 'endEvent' then endEventAt = endEventAt or index end

                        if call == 'warpToPrivateArea' then warpAt = warpAt or index end
                    end

                    assert(transitionAt and endEventAt and warpAt
                        and endEventAt < transitionAt and transitionAt < warpAt,
                        'onStart ends the event, transitions, then warps in that order')
                end)
            end)
        end,
    },
    {
        name = 'Never the Twain Shall Meet',
        questPath = 'scripts/quests/main_scenario/Limsa_Lominsa/04_Never_the_Twain_Shall_Meet.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: Never the Twain Shall Meet
            -----------------------------------

            dofile('scripts/enum/message_type.lua')
            dofile('scripts/enum/class_name.lua')
            dofile('scripts/enum/command.lua')

            local NEVER_THE_TWAIN_SHALL_MEET = bahamut.quest.mainScenario.NEVER_THE_TWAIN_SHALL_MEET

            -- The duelist classes are literals here: a missing bnpcClass member
            -- would otherwise pass the kill check as nil == nil.
            local EMERICK_CLASS_ID = 2290011
            local MERODAULYN_CLASS_ID = 2290012

            local function makeFixture(phase, area)
                area = area or {}
                local rec =
                {
                    calls = {},
                    phase = phase,
                    markers = {},
                    icons = {},
                    talked = {},
                    pushed = {},
                }
                local owned
                owned =
                {
                    questId = NEVER_THE_TWAIN_SHALL_MEET,
                    getPhase = function() return rec.phase end,
                    getQuestFlag = function() return false end,
                    transition = function(_self, spec)
                        rec.transition = spec
                        rec.calls[#rec.calls + 1] = 'transition:' .. tostring(spec.milestone)
                        rec.phase = spec.prog.to
                        return 'applied'
                    end,
                    newNpcLsMsg = function(_self, sheetRow)
                        rec.calls[#rec.calls + 1] = 'newNpcLsMsg:' .. tostring(sheetRow)
                    end,
                    readNpcLsMsg = function() rec.calls[#rec.calls + 1] = 'readNpcLsMsg' end,
                    endOfNpcLsMsgs = function() rec.calls[#rec.calls + 1] = 'endOfNpcLsMsgs' end,
                    updateENpcs = function() rec.calls[#rec.calls + 1] = 'updateENpcs' end,
                    setENpc = function(_self, classId, state, talk, emote, push)
                        rec.icons[classId] = state
                        rec.talked[classId] = talk
                        rec.pushed[classId] = push
                    end,
                }
                local player =
                {
                    getQuest = function() return owned end,
                    getCharVar = function(_self, name)
                        return name:match('Prog$') and rec.phase or 0
                    end,
                    getZoneId = function() return area.zoneId or bahamut.zone.LIMSA_LOMINSA_230 end,
                    getPrivateArea = function() return area.inEcho and {} or nil end,
                    endEvent = function() rec.calls[#rec.calls + 1] = 'endEvent' end,
                    addQuest = function(_self, id) rec.addedQuest = id end,
                    completeQuest = function(_self, target) rec.completed = target end,
                    sendGameMessageLocalizedDisplayName = function(_self, _owner, textId, channel, displayId)
                        rec.calls[#rec.calls + 1] = 'npcLs:' .. tostring(textId)
                        rec.channel = channel
                        rec.displayId = displayId
                    end,
                }
                return rec, player, owned
            end

            local function npcAt(classId)
                return { getActorClassId = function() return classId end }
            end

            -- A warping handler ends the routed event first, records its
            -- transition, and warps last (docs/scripting/quest-framework.md).
            local function assertWarpOrder(rec, milestone, warp, label)
                local endEventAt = callIndex(rec, 'endEvent')
                local warpAt = callIndex(rec, warp)
                assert(endEventAt and warpAt and endEventAt < warpAt,
                    label .. ' must end the event before it warps; calls: '
                    .. table.concat(rec.calls, ','))
                if milestone ~= nil then
                    local transitionAt = callIndex(rec, 'transition:' .. milestone)
                    assert(transitionAt and endEventAt < transitionAt and transitionAt < warpAt,
                        label .. ' must end the event, transition, then warp; calls: '
                        .. table.concat(rec.calls, ','))
                end
            end

            describe('Phases and engine beats', function()
                it('derives its per-phase icons and markers, splitting by echo state', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon
                    local marker = bahamut.journalMarker.neverTheTwainShallMeet

                    local function drive(phase, area)
                        local rec, player, owned = makeFixture(phase, area)
                        quest.onStateChange(player, owned)
                        rec.journal = { quest.getJournalMarkers(player, owned) }
                        return rec
                    end

                    local rec = drive(65535)
                    assert(rec.icons[enpc.BADERON] == icon.MAP,
                        'the unaccepted offer marks Baderon')
                    assert(#rec.journal == 0, 'an unaccepted quest emits no journal marker')

                    rec = drive(0)
                    assert(rec.icons[enpc.HOB] == icon.MAP, 'Hob owns the phase-zero objective')
                    assert(rec.talked[enpc.TRIGGER_DOCKS] == false
                        and rec.pushed[enpc.TRIGGER_DOCKS] == true,
                        'the docks re-entry trigger is push-only')
                    assert(#rec.journal == 1 and rec.journal[1] == marker.HOB,
                        'phase zero marks Hob')

                    rec = drive(10, { inEcho = true })
                    assert(rec.pushed[enpc.EVENTDOOR_SHIP1] == true,
                        'the hold door is a push trigger inside the echo')
                    assert(rec.journal[1] == marker.HOLD_DOOR,
                        'phase ten marks the hold door inside the echo')

                    rec = drive(10, { inEcho = false })
                    assert(rec.journal[1] == marker.HOB,
                        'phase ten marks Hob outside the echo')

                    rec = drive(15, { inEcho = true })
                    assert(rec.pushed[enpc.TRIGGER_DUTYSTART] == true,
                        'the duty push is armed at phase fifteen')
                    assert(rec.journal[1] == marker.DECK_DOOR,
                        'phase fifteen marks the deck door inside the echo')

                    rec = drive(15, { inEcho = false })
                    assert(rec.journal[1] == marker.HOB,
                        'phase fifteen marks Hob outside the echo')

                    -- The journal sits at 20 from the first duty start through
                    -- any retry, so every phase-fifteen route stays live there.
                    rec = drive(20, { inEcho = true })
                    assert(rec.pushed[enpc.TRIGGER_DOCKS] == true
                        and rec.pushed[enpc.EVENTDOOR_SHIP2] == true
                        and rec.pushed[enpc.TRIGGER_DUTYSTART] == true,
                        'phase twenty keeps the docks, deck door, and duty pushes armed for a retry')
                    assert(rec.talked[enpc.HOB] == true
                        and rec.talked[enpc.BARRACUDA_KNIGHT1] == true
                        and rec.talked[enpc.BARRACUDA_KNIGHT2] == true,
                        'phase twenty keeps Hob and both knights talkable')
                    assert(rec.journal[1] == marker.DECK_DOOR,
                        'phase twenty marks the deck door inside the echo')

                    rec = drive(20, { inEcho = false })
                    assert(rec.journal[1] == marker.HOB,
                        'phase twenty marks Hob outside the echo')

                    rec = drive(35)
                    assert(rec.icons[enpc.BADERON] == icon.MAP,
                        'phase thirty-five marks Baderon for the briefing')
                    assert(rec.journal[1] == marker.BADERON)

                    rec = drive(37)
                    assert(rec.pushed[enpc.TRIGGER_SEAFLD] == true)
                    assert(rec.journal[1] == marker.SEAFIELD_OUTCROP)

                    rec = drive(40)
                    assert(#rec.journal == 0, 'the pearl wait carries no map marker')
                    assert(next(rec.icons) == nil,
                        'the pearl wait sets no fresh ENpc state, leaving SEQ_037 to persist')

                    rec = drive(42)
                    assert(rec.pushed[enpc.ECHO_EXIT_TRIGGER] == true)
                    assert(rec.journal[1] == marker.MSK_GUILD)

                    rec = drive(45)
                    assert(rec.icons[enpc.ISAUDOREL] == icon.MAP)
                    assert(rec.journal[1] == marker.ISAUDOREL)

                    rec = drive(50)
                    assert(rec.pushed[enpc.TRIGGER_SEAFLD2] == true)
                    assert(rec.talked[enpc.ISAUDOREL] == true
                        and rec.icons[enpc.ISAUDOREL] == icon.NONE,
                        'phase fifty lists Isaudorel for his re-talk without an icon')
                    assert(rec.journal[1] == marker.GODS_GRIP)

                    rec = drive(55, { inEcho = true })
                    assert(rec.pushed[enpc.TRIGGER_SEAFLD3] == true)
                    assert(rec.journal[1] == marker.SEA_ECHO,
                        'phase fifty-five marks the sea echo inside the echo')

                    rec = drive(55, { inEcho = false })
                    assert(rec.journal[1] == marker.GODS_GRIP,
                        'phase fifty-five marks Gods Grip outside the echo')

                    rec = drive(70)
                    assert(rec.icons[enpc.BADERON] == icon.PLATE,
                        'the reward turn-in shows Baderon the plate icon')
                    assert(rec.journal[1] == marker.BADERON)
                end)

                it('states an icon on every push row: NONE on the docks re-entry, HIDE elsewhere', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon
                    local phases = rawget(quest, 'phases')
                    assert(type(phases) == 'table', 'the quest must declare its phase table')

                    local pushRows = 0
                    for phase, declaration in pairs(phases) do
                        for _, entry in ipairs(declaration.enpcs or {}) do
                            if type(entry) == 'table' and entry.push == true then
                                pushRows = pushRows + 1
                                assert(entry.icon ~= nil,
                                    'the push row for ENpc ' .. tostring(entry.enpc)
                                    .. ' at phase ' .. tostring(phase) .. ' must state its icon')
                                -- Docks re-entry remains icon-less across the
                                -- boarding span; every other push uses HIDE.
                                local docksReentry = entry.enpc == enpc.TRIGGER_DOCKS
                                    and (phase == 10 or phase == 15 or phase == 20)
                                local expected = docksReentry and icon.NONE or icon.HIDE
                                assert(entry.icon == expected,
                                    'the push row for ENpc ' .. tostring(entry.enpc)
                                    .. ' at phase ' .. tostring(phase) .. ' should carry icon '
                                    .. tostring(expected) .. ', got ' .. tostring(entry.icon))
                            end
                        end
                    end

                    assert(pushRows == 14,
                        'the phase table should carry 14 push rows, got ' .. pushRows)

                    local rec, player, owned = makeFixture(15)
                    quest.onStateChange(player, owned)
                    assert(rec.icons[enpc.TRIGGER_DOCKS] == icon.NONE
                        and rec.icons[enpc.EVENTDOOR_SHIP2] == icon.HIDE
                        and rec.icons[enpc.TRIGGER_DUTYSTART] == icon.HIDE,
                        'the derived phase-fifteen icons must follow the declared push rows')

                    rec, player, owned = makeFixture(0)
                    quest.onStateChange(player, owned)
                    assert(rec.icons[enpc.TRIGGER_DOCKS] == icon.HIDE,
                        'the phase-zero docks push is a push-trigger flag')
                end)

                it('boards the ship on the first Hob talk', function()
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned = makeFixture(0, { inEcho = true })
                    local delegated = {}
                    local zoneCalls = {}
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                        delegated[#delegated + 1] = eventName
                    end
                    _G.getWorldManager = function()
                        return
                        {
                            changeZone = function(_self, _player, area, level, spawnType, x, y, z, _rotation, zoneId)
                                zoneCalls[#zoneCalls + 1] =
                                { zoneId = zoneId, area = area, level = level, x = x, y = y, z = z }
                                rec.calls[#rec.calls + 1] = 'changeZone'
                            end,
                        }
                    end

                    quest.onTalk(player, owned, npcAt(bahamut.enpcClass.HOB))

                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldManager = oldGetWorldManager
                    assert(delegated[1] == 'processEvent010',
                        'the first Hob talk delegates processEvent010')
                    assert(rec.transition and rec.transition.prog.from == 0
                        and rec.transition.prog.to == 10
                        and rec.transition.cause == 'coroutineComplete'
                        and rec.transition.milestone == 'hob:aboard',
                        'boarding advances Prog 0 -> 10 on its completing slice')
                    assert(#zoneCalls == 1 and zoneCalls[1].zoneId == bahamut.zone.RHOTANO_SEA
                        and zoneCalls[1].area == 'PrivateAreaMasterPast' and zoneCalls[1].level == 0
                        and zoneCalls[1].x == 1831.541 and zoneCalls[1].z == 1834.920,
                        'boarding warps into the ship echo at the deck spawn')
                    assertWarpOrder(rec, 'hob:aboard', 'changeZone', 'boarding')
                end)

                it('enters the hold on EVENTDOOR_SHIP1', function()
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned
                    local warps = 0
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    _G.callClientFunction = function() end
                    _G.getWorldManager = function()
                        return
                        {
                            warpToPrivateArea = function()
                                warps = warps + 1
                                rec.calls[#rec.calls + 1] = 'warpToPrivateArea'
                            end,
                        }
                    end

                    rec, player, owned = makeFixture(10)
                    quest.onPush(player, owned, npcAt(bahamut.enpcClass.EVENTDOOR_SHIP1))
                    assert(rec.transition and rec.transition.prog.to == 15
                        and rec.transition.milestone == 'hob:hold',
                        'entering the hold advances Prog 10 -> 15')
                    assert(warps == 1, 'entering the hold warps into the hold level')
                    assertWarpOrder(rec, 'hob:hold', 'warpToPrivateArea', 'the hold door')

                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldManager = oldGetWorldManager
                end)

                -- The duty launch is an engine-hook push: the confirm answer is
                -- read inline, the content area comes from the player's current
                -- area, and the duel:start transition records once, after the
                -- fight-start scene resumes.
                local function driveDutyConfirm(phase, answer, pushedEnpc)
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned = makeFixture(phase)
                    local delegates = {}
                    local areas = {}
                    local kicks = {}
                    local zoneCalls = {}
                    local director =
                    {
                        startDirector = function(_self, flag)
                            rec.calls[#rec.calls + 1] = 'startDirector:' .. tostring(flag)
                        end,
                    }
                    rec.director = director
                    player.currentArea =
                    {
                        createContentArea = function(_self, _player, path, actor, content, directorPath, zoneId)
                            areas[#areas + 1] =
                            {
                                path = path,
                                actor = actor,
                                content = content,
                                director = directorPath,
                                zoneId = zoneId,
                            }
                            rec.calls[#rec.calls + 1] = 'createContentArea'
                            return { getContentDirector = function() return director end }
                        end,
                    }
                    player.addDirector = function(_self, added)
                        rec.calls[#rec.calls + 1] = added == director and 'addDirector' or 'addDirector:other'
                    end
                    player.setLoginDirector = function(_self, added)
                        rec.calls[#rec.calls + 1] = added == director and 'setLoginDirector' or 'setLoginDirector:other'
                    end
                    player.kickEvent = function(_self, target, trigger, flag)
                        kicks[#kicks + 1] = { target = target, trigger = trigger, flag = flag }
                        rec.calls[#rec.calls + 1] = 'kickEvent'
                    end

                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    _G.callClientFunction = function(_player, _name, _target, _quest, eventName, ...)
                        delegates[#delegates + 1] = { name = eventName, args = { ... } }
                        rec.calls[#rec.calls + 1] = 'delegate:' .. tostring(eventName)
                        if eventName == 'contentsJoinAskInBasaClass' then return answer end

                        return nil
                    end
                    rec.warps = {}
                    _G.getWorldManager = function()
                        return
                        {
                            changeZoneContent = function(_self, _player, area, x, y, z, rot, spawnType)
                                zoneCalls[#zoneCalls + 1] =
                                { area = area, x = x, y = y, z = z, rot = rot, spawnType = spawnType }
                                rec.calls[#rec.calls + 1] = 'changeZoneContent'
                            end,
                            changeZone = function(_self, _player, _privateArea, _privateAreaType, _spawnType, _x, _y, _z, _rotation, zoneId)
                                rec.calls[#rec.calls + 1] = 'changeZone:' .. tostring(zoneId)
                            end,
                            warpToPrivateArea = function(_self, _player, area, level, x, y, z)
                                rec.warps[#rec.warps + 1] = { area = area, level = level, x = x, y = y, z = z }
                                rec.calls[#rec.calls + 1] = 'warpToPrivateArea'
                            end,
                        }
                    end

                    local ok, err = pcall(function()
                        quest.onPush(player, owned, npcAt(pushedEnpc or bahamut.enpcClass.TRIGGER_DUTYSTART))
                    end)
                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldManager = oldGetWorldManager
                    assert(ok, err)
                    return rec, delegates, areas, kicks, zoneCalls
                end

                it('starts the deck duel on an accepted TRIGGER_DUTYSTART confirm', function()
                    local rec, delegates, areas, kicks, zoneCalls = driveDutyConfirm(15, 1)
                    assert(#delegates == 2 and delegates[1].name == 'contentsJoinAskInBasaClass'
                        and delegates[2].name == 'processEvent013',
                        'an accepted confirm plays only the fight-start scene; got '
                        .. tostring(delegates[1] and delegates[1].name) .. ','
                        .. tostring(delegates[2] and delegates[2].name))
                    assert(#areas == 1
                        and areas[1].path == '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent'
                        and areas[1].actor == 'Man2l001'
                        and areas[1].content == 'SimpleContentMan2l001'
                        and areas[1].director == 'Quest/QuestDirectorMan2l001'
                        and areas[1].zoneId == bahamut.zone.RHOTANO_SEA,
                        'the duel content area is SimpleContentMan2l001 under QuestDirectorMan2l001 in zone 192')
                    assert(rec.transition and rec.transition.milestone == 'duel:start'
                        and rec.transition.prog.from == 15 and rec.transition.prog.to == 20
                        and rec.transition.journal.phase == 20
                        and rec.transition.cause == 'coroutineComplete',
                        'the first duty start moves Prog and journal 15 -> 20 together at duel:start')

                    local sceneAt = callIndex(rec, 'delegate:processEvent013')
                    local transitionAt = callIndex(rec, 'transition:duel:start')
                    local endEventAt = callIndex(rec, 'endEvent')
                    local kickAt = callIndex(rec, 'kickEvent')
                    local warpAt = callIndex(rec, 'changeZoneContent')
                    assert(sceneAt and transitionAt and endEventAt and kickAt and warpAt,
                        'the launch must record the scene, transition, endEvent, kick, and warp; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(sceneAt < transitionAt,
                        'duel:start must record after processEvent013 resumes; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(transitionAt < endEventAt and endEventAt < kickAt and kickAt < warpAt,
                        'the launch order is transition, endEvent, kickEvent, changeZoneContent; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(callsContain(rec, 'addDirector') and callsContain(rec, 'startDirector:false')
                        and callsContain(rec, 'setLoginDirector'),
                        'the launch adds, starts, and pins the content director; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(#kicks == 1 and kicks[1].target == rec.director
                        and kicks[1].trigger == 'noticeEvent' and kicks[1].flag == true,
                        'the noticeEvent kick rides the warp flush')
                    assert(#zoneCalls == 1 and zoneCalls[1].x == 1829.296 and zoneCalls[1].y == 16.347
                        and zoneCalls[1].z == 1825.281 and zoneCalls[1].rot == -0.023
                        and zoneCalls[1].spawnType == 16,
                        'the launch warps into the content area at the open top deck spawn')
                    assert(not callsContain(rec, 'changeZone:' .. bahamut.zone.LIMSA_LOMINSA_230),
                        'the launch no longer returns the player to the docks by itself')

                    -- A retry after a fail already holds journal 20: the launch
                    -- repeats without recording duel:start again.
                    rec, delegates, areas, kicks, zoneCalls = driveDutyConfirm(20, 1)
                    assert(rec.transition == nil,
                        'a retry at journal 20 must not record duel:start again')
                    assert(#areas == 1 and #kicks == 1 and #zoneCalls == 1
                        and delegates[2] and delegates[2].name == 'processEvent013',
                        'a retry still creates the area, plays the scene, kicks, and warps')
                    endEventAt = callIndex(rec, 'endEvent')
                    kickAt = callIndex(rec, 'kickEvent')
                    warpAt = callIndex(rec, 'changeZoneContent')
                    assert(endEventAt and kickAt and warpAt and endEventAt < kickAt and kickAt < warpAt,
                        'a retry keeps the endEvent, kickEvent, changeZoneContent order; calls: '
                        .. table.concat(rec.calls, ','))
                end)

                it('declines the deck duel confirm cleanly', function()
                    local rec, delegates, areas, kicks, zoneCalls = driveDutyConfirm(15, 0)
                    assert(#delegates == 1 and delegates[1].name == 'contentsJoinAskInBasaClass',
                        'a declined confirm plays nothing after the ask; got '
                        .. tostring(#delegates) .. ' delegates')
                    assert(#areas == 0 and #kicks == 0 and #zoneCalls == 0,
                        'a declined confirm must not create the duty area, kick, or warp; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(rec.transition == nil, 'a declined duty confirm must not advance the journal')
                    assert(callsContain(rec, 'endEvent'), 'a declined duty confirm still closes the window')
                end)

                it('starts the deck duel on an accepted EVENTDOOR_SHIP2 confirm from the hold', function()
                    local rec, delegates, areas, kicks, zoneCalls =
                        driveDutyConfirm(15, 1, bahamut.enpcClass.EVENTDOOR_SHIP2)
                    assert(#delegates == 2 and delegates[1].name == 'contentsJoinAskInBasaClass'
                        and delegates[2].name == 'processEvent013',
                        'the hold stairs push pops the same confirm and fight-start scene as TRIGGER_DUTYSTART')
                    assert(#areas == 1, 'the hold stairs push creates the duel content area')
                    assert(rec.transition and rec.transition.milestone == 'duel:start'
                        and rec.transition.prog.from == 15 and rec.transition.prog.to == 20
                        and rec.transition.journal.phase == 20,
                        'the hold stairs push moves Prog and journal 15 -> 20 at duel:start')
                    assert(#kicks == 1 and kicks[1].trigger == 'noticeEvent' and kicks[1].flag == true,
                        'the hold stairs push kicks noticeEvent on the warp flush')
                    assert(#zoneCalls == 1, 'the hold stairs push warps into the duel content area')
                    assert(#rec.warps == 0, 'an accepted hold stairs confirm never returns to the interior deck')

                    -- A retry at journal 20 already holds the duel phase.
                    rec, delegates, areas, kicks, zoneCalls =
                        driveDutyConfirm(20, 1, bahamut.enpcClass.EVENTDOOR_SHIP2)
                    assert(rec.transition == nil,
                        'a hold stairs retry at journal 20 must not record duel:start again')
                end)

                it('declines the deck duel confirm from the hold stairs cleanly', function()
                    local rec, delegates, areas, kicks, zoneCalls =
                        driveDutyConfirm(15, 0, bahamut.enpcClass.EVENTDOOR_SHIP2)
                    assert(#delegates == 1 and delegates[1].name == 'contentsJoinAskInBasaClass',
                        'a declined hold stairs confirm plays nothing after the ask')
                    assert(#areas == 0 and #kicks == 0 and #zoneCalls == 0,
                        'a declined hold stairs confirm must not create the duty area, kick, or start the duel; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(rec.transition == nil, 'a declined hold stairs confirm must not advance the journal')
                    assert(callsContain(rec, 'endEvent'), 'a declined hold stairs confirm still closes the window')
                    assert(#rec.warps == 1 and rec.warps[1].area == 'PrivateAreaMasterPast' and rec.warps[1].level == 0
                        and rec.warps[1].x == 1821.675 and rec.warps[1].y == 10.352 and rec.warps[1].z == 1814.964,
                        'a declined hold stairs confirm walks the player back out to the interior deck')

                    -- The interior trigger has the deck around it, so a decline there stays put.
                    rec = driveDutyConfirm(15, 0)
                    assert(#rec.warps == 0, 'a declined TRIGGER_DUTYSTART confirm leaves the player where they stood')
                end)

                it('keeps Hob and the knights live at journal twenty and returns to the deck', function()
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned
                    local delegated = {}
                    local zoneCalls = {}
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                        delegated[#delegated + 1] = eventName
                        if eventName == 'processEvent010_2' then return 1 end

                        return nil
                    end
                    _G.getWorldManager = function()
                        return
                        {
                            changeZone = function(_self, _player, area, level, spawnType, x, y, z, _rotation, zoneId)
                                zoneCalls[#zoneCalls + 1] =
                                { zoneId = zoneId, area = area, level = level, x = x, y = y, z = z }
                                rec.calls[#rec.calls + 1] = 'changeZone'
                            end,
                        }
                    end

                    for _, phase in ipairs({ 15, 20 }) do
                        delegated = {}
                        zoneCalls = {}
                        rec, player, owned = makeFixture(phase, { inEcho = true })
                        quest.onTalk(player, owned, npcAt(bahamut.enpcClass.HOB))
                        assert(delegated[1] == 'processEvent010_2',
                            'Hob at the docks echo offers the ship round trip at phase ' .. phase)
                        assert(#zoneCalls == 1 and zoneCalls[1].zoneId == bahamut.zone.RHOTANO_SEA
                            and zoneCalls[1].area == 'PrivateAreaMasterPast' and zoneCalls[1].level == 0
                            and zoneCalls[1].x == 1828.785 and zoneCalls[1].y == 11.852
                            and zoneCalls[1].z == 1829.200,
                            'an accepted round trip at phase ' .. phase .. ' lands on the deck, not the boarding spot')
                        assert(rec.transition == nil, 'the round trip never moves the journal')
                        assertWarpOrder(rec, nil, 'changeZone', 'the Hob round trip')
                    end

                    delegated = {}
                    rec, player, owned = makeFixture(20)
                    quest.onTalk(player, owned, npcAt(bahamut.enpcClass.BARRACUDA_KNIGHT1))
                    rec, player, owned = makeFixture(20)
                    quest.onTalk(player, owned, npcAt(bahamut.enpcClass.BARRACUDA_KNIGHT2))
                    assert(delegated[1] == 'processEvent011_3' and delegated[2] == 'processEvent011_4',
                        'both knights keep their flavor lines at journal twenty; got '
                        .. table.concat(delegated, ','))

                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldManager = oldGetWorldManager
                end)

                it('closes a declined Hob round trip without a warp on either shore', function()
                    local quest = loadDispatchQuest(row)
                    local zoneCalls = 0
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    -- The client's answer to either confirm is anything but 1.
                    _G.callClientFunction = function() return 0 end
                    _G.getWorldManager = function()
                        return { changeZone = function() zoneCalls = zoneCalls + 1 end }
                    end

                    for _, shore in ipairs(
                        {
                            { zoneId = bahamut.zone.LIMSA_LOMINSA_230, inEcho = true },
                            { zoneId = bahamut.zone.RHOTANO_SEA,       inEcho = true },
                        }) do
                        local rec, player, owned = makeFixture(20, shore)
                        quest.onTalk(player, owned, npcAt(bahamut.enpcClass.HOB))
                        assert(callsContain(rec, 'endEvent'),
                            'a declined round trip still closes the window in zone ' .. shore.zoneId)
                        assert(rec.transition == nil,
                            'a declined round trip never moves the journal in zone ' .. shore.zoneId)
                    end

                    assert(zoneCalls == 0, 'a declined round trip never warps')

                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldManager = oldGetWorldManager
                end)

                it('re-enters the docks instance from TRIGGER_DOCKS across its whole span without moving the journal', function()
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned
                    local warps = 0
                    local oldGetWorldManager = _G.getWorldManager
                    _G.getWorldManager = function()
                        return
                        {
                            warpToPrivateArea = function()
                                warps = warps + 1
                                rec.calls[#rec.calls + 1] = 'warpToPrivateArea'
                            end,
                        }
                    end

                    for _, phase in ipairs({ 0, 10, 15, 20 }) do
                        rec, player, owned = makeFixture(phase)
                        quest.onPush(player, owned, npcAt(bahamut.enpcClass.TRIGGER_DOCKS))
                        assert(rec.transition == nil,
                            'TRIGGER_DOCKS must never move the journal at phase ' .. phase)
                        assertWarpOrder(rec, nil, 'warpToPrivateArea',
                            'the docks re-entry at phase ' .. phase)
                    end

                    assert(warps == 4, 'TRIGGER_DOCKS must re-enter the instance at every phase in its span')

                    _G.getWorldManager = oldGetWorldManager
                end)

                it('advances the outcrop, guild, and sea-field pushes with their milestones and warps', function()
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned
                    local delegated, zoneCalls
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                        delegated[#delegated + 1] = eventName
                    end
                    _G.getWorldManager = function()
                        return
                        {
                            changeZone = function(_self, _player, area, level, _spawnType, _x, _y, _z, _rotation, zoneId)
                                zoneCalls[#zoneCalls + 1] = { zoneId = zoneId, area = area, level = level }
                                rec.calls[#rec.calls + 1] = 'changeZone'
                            end,
                        }
                    end

                    delegated, zoneCalls = {}, {}
                    rec, player, owned = makeFixture(37)
                    quest.onPush(player, owned, npcAt(bahamut.enpcClass.TRIGGER_SEAFLD))
                    assert(delegated[1] == 'processEvent060', 'the outcrop push delegates processEvent060')
                    assert(callsContain(rec, 'newNpcLsMsg:1'), 'the outcrop push arms the pearl')
                    assert(rec.transition and rec.transition.prog.to == 40
                        and rec.transition.milestone == 'seafield:report',
                        'the outcrop push advances Prog 37 -> 40')
                    assert(#zoneCalls == 0, 'the outcrop push has no scripted zone change')

                    delegated = {}
                    rec, player, owned = makeFixture(42)
                    quest.onPush(player, owned, npcAt(bahamut.enpcClass.ECHO_EXIT_TRIGGER))
                    assert(delegated[1] == 'processEvent070', 'the guild push delegates processEvent070')
                    assert(rec.transition and rec.transition.prog.to == 45
                        and rec.transition.milestone == 'msk:guild',
                        'the guild push advances Prog 42 -> 45')

                    delegated, zoneCalls = {}, {}
                    rec, player, owned = makeFixture(50)
                    quest.onPush(player, owned, npcAt(bahamut.enpcClass.TRIGGER_SEAFLD2))
                    assert(rec.transition and rec.transition.prog.to == 55
                        and rec.transition.milestone == 'seafield:echo',
                        'the Gods Grip push advances Prog 50 -> 55')
                    assert(#zoneCalls == 1 and zoneCalls[1].zoneId == bahamut.zone.LOWER_LA_NOSCEA
                        and zoneCalls[1].area == 'PrivateAreaMasterPast' and zoneCalls[1].level == 3,
                        'the Gods Grip push warps into the sub-echo')
                    assertWarpOrder(rec, 'seafield:echo', 'changeZone', 'the Gods Grip push')

                    delegated, zoneCalls = {}, {}
                    rec, player, owned = makeFixture(55)
                    quest.onPush(player, owned, npcAt(bahamut.enpcClass.TRIGGER_SEAFLD3))
                    assert(rec.transition and rec.transition.prog.to == 70
                        and rec.transition.milestone == 'seafield:closing',
                        'the closing push advances Prog 55 -> 70')
                    assert(#zoneCalls == 1 and zoneCalls[1].zoneId == bahamut.zone.LIMSA_LOMINSA,
                        'the closing push returns the player to public Limsa')
                    assertWarpOrder(rec, 'seafield:closing', 'changeZone', 'the closing push')

                    delegated, zoneCalls = {}, {}
                    rec, player, owned = makeFixture(55)
                    quest.onPush(player, owned, npcAt(bahamut.enpcClass.TRIGGER_SEAFLD2))
                    assert(rec.transition == nil,
                        'the recovery push at SEQ_055 must not move the journal')
                    assert(#zoneCalls == 1 and zoneCalls[1].zoneId == bahamut.zone.LOWER_LA_NOSCEA,
                        'the recovery push re-enters the sub-echo')
                    assertWarpOrder(rec, nil, 'changeZone', 'the recovery push')

                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldManager = oldGetWorldManager
                end)

                -- Texts 66, 67 and 116 play back to back inside the tower chain
                -- with the journal line after 116 (byo1iCZaLM8 00:05:41-00:06:11,
                -- LkI5T2Jx608 00:00:20).
                it('plays the tower scene and Reyner verdict at Isaudorel before advancing to the Gods Grip phase', function()
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned = makeFixture(45)
                    local delegated = {}
                    local oldCallClientFunction = _G.callClientFunction
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                        delegated[#delegated + 1] = eventName
                        rec.calls[#rec.calls + 1] = 'delegate:' .. tostring(eventName)
                    end
                    quest.onTalk(player, owned, npcAt(bahamut.enpcClass.ISAUDOREL))
                    _G.callClientFunction = oldCallClientFunction
                    assert(#delegated == 2 and delegated[1] == 'processEvent075'
                        and delegated[2] == 'processEvent075_2',
                        'Isaudorel at phase forty-five delegates processEvent075 then processEvent075_2; got '
                        .. table.concat(delegated, ','))
                    assert(rec.transition and rec.transition.prog.from == 45
                        and rec.transition.prog.to == 50
                        and rec.transition.milestone == 'isaudorel:briefing',
                        'the Isaudorel talk advances Prog 45 -> 50 on isaudorel:briefing')
                    local sceneAt = callIndex(rec, 'delegate:processEvent075')
                    local verdictAt = callIndex(rec, 'delegate:processEvent075_2')
                    local transitionAt = callIndex(rec, 'transition:isaudorel:briefing')
                    assert(sceneAt and verdictAt and transitionAt
                        and sceneAt < verdictAt and verdictAt < transitionAt,
                        'the transition must follow both scenes; calls: ' .. table.concat(rec.calls, ','))
                    assert(callsContain(rec, 'endEvent'), 'the Isaudorel talk closes its event')
                end)

                -- byo1iCZaLM8 00:06:21-00:06:26: Isaudorel speaks texts 139/140
                -- after the tower journal update.
                it('lets Isaudorel be re-talked at the Gods Grip phase without moving the journal', function()
                    local quest = loadDispatchQuest(row)
                    local delegated = {}
                    local oldCallClientFunction = _G.callClientFunction
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                        delegated[#delegated + 1] = eventName
                    end
                    local rec, player, owned = makeFixture(50)
                    quest.onTalk(player, owned, npcAt(bahamut.enpcClass.ISAUDOREL))
                    _G.callClientFunction = oldCallClientFunction
                    assert(delegated[1] == 'processEvent075_3',
                        'Isaudorel at phase fifty delegates processEvent075_3; got '
                        .. tostring(delegated[1]))
                    assert(rec.transition == nil, 'the Isaudorel re-talk must not move the journal')
                    assert(callsContain(rec, 'endEvent'), 'the Isaudorel re-talk closes its event')
                end)

                it('reads the outcrop pearl pack and advances only where it ends the phase', function()
                    local quest = loadDispatchQuest(row)

                    local function readPack(phase, step)
                        local rec, player, owned = makeFixture(phase)
                        quest.onNpcLS(player, owned, 1, step)
                        return rec
                    end

                    local rec = readPack(40, 1)
                    assert(callsContain(rec, 'npcLs:40') and callsContain(rec, 'readNpcLsMsg'),
                        'the first pearl line keeps the pack open')
                    assert(rec.channel == bahamut.messageType.NPC_LINKSHELL
                        and rec.displayId == 1000015,
                        'pearl lines are sent on the NPC linkshell with Baderon\'s sender display id')
                    -- Only the first line of the pack advances the phase.
                    assert(rec.transition and rec.transition.prog.to == 42
                        and rec.transition.milestone == 'linkshell:042',
                        'the SEQ_040 pearl read advances to the MSK guild wait')

                    rec = readPack(40, 2)
                    assert(callsContain(rec, 'npcLs:41') and callsContain(rec, 'endOfNpcLsMsgs'),
                        'the last line of the pack ends it')

                    rec = readPack(42, 1)
                    assert(callsContain(rec, 'npcLs:40') and rec.transition == nil,
                        'the same pack re-reads at the phase it advanced to, without advancing')

                    rec = readPack(37, 1)
                    assert(rec.transition == nil and not callsContain(rec, 'readNpcLsMsg'),
                        'a phase with no pack armed reads nothing')
                end)

                it('leaves duelist kill EXP to the native reward owner', function()
                    local quest = loadDispatchQuest(row)
                    assert(bahamut.bnpcClass.EMERICK == EMERICK_CLASS_ID
                        and bahamut.bnpcClass.MERODAULYN == MERODAULYN_CLASS_ID,
                        'bnpc_class.lua must pin EMERICK 2290011 and MERODAULYN 2290012')

                    local function kill(phase, classId)
                        local _, player, owned = makeFixture(phase)
                        local paid = 0
                        player.addExp = function(_self, amount) paid = paid + amount end
                        if quest.onKillBNpc then
                            quest.onKillBNpc(player, owned, classId)
                        end

                        return paid
                    end

                    assert(kill(20, EMERICK_CLASS_ID) == 0,
                        'Emerick has no additional fixed quest kill award')
                    assert(kill(20, MERODAULYN_CLASS_ID) == 0,
                        'Merodaulyn has no additional fixed quest kill award')
                    assert(kill(15, EMERICK_CLASS_ID) == 0,
                        'a duelist kill outside Prog 20 pays nothing')
                    assert(kill(20, bahamut.bnpcClass.ANKLE_BITER) == 0,
                        'an unrelated kill during the duel pays nothing')
                end)

                -- The director waiter parks on the duel signal, re-fetches the
                -- owned quest after every yield, and plays the survivor's scene.
                local function driveDuelWaiter(opts)
                    local quest = loadDispatchQuest(row)
                    local rec =
                    {
                        calls = {},
                        signals = {},
                        waits = {},
                        delegates = {},
                        zoneCalls = {},
                        lookups = 0,
                    }
                    local stale = {}
                    local fresh = {}
                    local function installOwned(handle)
                        handle.questId = NEVER_THE_TWAIN_SHALL_MEET
                        handle.getPhase = function() return opts.journal or 20 end
                        handle.updateENpcs = function()
                            rec.calls[#rec.calls + 1] = 'updateENpcs'
                        end
                        handle.transition = function(_self, spec)
                            rec.transition = spec
                            rec.transitionOn = handle
                            rec.calls[#rec.calls + 1] = 'transition:' .. tostring(spec.milestone)
                            return 'applied'
                        end
                    end
                    installOwned(stale)
                    installOwned(fresh)
                    rec.stale = stale
                    rec.fresh = fresh

                    local player =
                    {
                        getQuest = function(_self, id)
                            assert(id == NEVER_THE_TWAIN_SHALL_MEET,
                                'the waiter must look up its own quest id')
                            rec.lookups = rec.lookups + 1
                            if opts.absent then return nil end

                            if opts.lostAfterPark and rec.lookups > 1 then return nil end

                            return rec.lookups == 1 and stale or fresh
                        end,
                        -- The winner channel is the Quest[110004]DuelWinner CharVar
                        -- the content script wrote on the starter player.
                        getCharVar = function(_self, name)
                            if name == 'Quest[110004]DuelWinner' then return opts.winner or 0 end

                            if name:match('Prog$') then return opts.prog or 20 end

                            return 0
                        end,
                        endEvent = function() rec.calls[#rec.calls + 1] = 'endEvent' end,
                        sendGameMessage = function(_self, _owner, textId)
                            rec.calls[#rec.calls + 1] = 'sendGameMessage:' .. tostring(textId)
                        end,
                        getZone = function()
                            return
                            {
                                contentFinished = function()
                                    rec.calls[#rec.calls + 1] = 'contentFinished'
                                end,
                            }
                        end,
                    }

                    local oldWaitForSignal = _G.waitForSignal
                    local oldWait = _G.wait
                    local oldKickEventContinue = _G.kickEventContinue
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    local oldGetWorldMaster = _G.getWorldMaster
                    _G.waitForSignal = function(signal)
                        rec.signals[#rec.signals + 1] = signal
                        rec.calls[#rec.calls + 1] = 'waitForSignal:' .. tostring(signal)
                        return coroutine.yield('signal:' .. tostring(signal))
                    end
                    _G.wait = function(seconds)
                        rec.waits[#rec.waits + 1] = seconds
                        rec.calls[#rec.calls + 1] = 'wait:' .. tostring(seconds)
                        return coroutine.yield('wait:' .. tostring(seconds))
                    end
                    _G.kickEventContinue = function(_player, _actor, trigger)
                        rec.calls[#rec.calls + 1] = 'kickEventContinue:' .. tostring(trigger)
                        return coroutine.yield('kick')
                    end
                    _G.callClientFunction = function(_player, _name, _target, targetQuest, eventName, ...)
                        rec.delegates[#rec.delegates + 1] =
                        { name = eventName, args = { ... }, handle = targetQuest }
                        rec.calls[#rec.calls + 1] = 'delegate:' .. tostring(eventName)
                    end
                    _G.getWorldManager = function()
                        return
                        {
                            changeZone = function(_self, _player, area, level, spawnType, x, y, z, rot, zoneId)
                                rec.zoneCalls[#rec.zoneCalls + 1] =
                                {
                                    zoneId = zoneId,
                                    area = area,
                                    level = level,
                                    spawnType = spawnType,
                                    x = x,
                                    y = y,
                                    z = z,
                                    rot = rot,
                                }
                                rec.calls[#rec.calls + 1] = 'changeZone:' .. tostring(zoneId)
                            end,
                        }
                    end
                    _G.getWorldMaster = function() return {} end

                    local ok, err = pcall(function()
                        local co = coroutine.create(function()
                            quest.onEventStarted(player, {}, 'noticeEvent')
                        end)
                        local resumed, failure = coroutine.resume(co)
                        assert(resumed, failure)
                        while coroutine.status(co) ~= 'dead' do
                            resumed, failure = coroutine.resume(co)
                            assert(resumed, failure)
                        end
                    end)
                    _G.waitForSignal = oldWaitForSignal
                    _G.wait = oldWait
                    _G.kickEventContinue = oldKickEventContinue
                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldManager = oldGetWorldManager
                    _G.getWorldMaster = oldGetWorldMaster
                    assert(ok, err)
                    return rec
                end

                local function assertWaiterBailed(rec, label)
                    assert(#rec.waits == 0,
                        label .. ' must not wait after a bail; calls: ' .. table.concat(rec.calls, ','))
                    assert(rec.transition == nil,
                        label .. ' must not transition; calls: ' .. table.concat(rec.calls, ','))
                    assert(#rec.zoneCalls == 0,
                        label .. ' must not change zone; calls: ' .. table.concat(rec.calls, ','))
                    assert(not callsContain(rec, 'delegate:processEvent020')
                        and not callsContain(rec, 'kickEventContinue:noticeEvent')
                        and not callsContain(rec, 'contentFinished'),
                        label .. ' must play none of the completion beat; calls: '
                        .. table.concat(rec.calls, ','))
                end

                it('re-fetches the owned quest across the duel waiter yields and plays the survivor scene', function()
                    local rec = driveDuelWaiter({ winner = 1 })
                    assert(#rec.signals == 1 and rec.signals[1] == 'duelFought',
                        'the waiter parks on duelFought as its only signal; got '
                        .. table.concat(rec.signals, ','))
                    assert(#rec.waits == 1 and rec.waits[1] == 2,
                        'the waiter waits 2 seconds exactly once after the signal')
                    assert(rec.delegates[1] and rec.delegates[1].name == 'questBaseRewardSeting',
                        'the waiter dismisses the Now Loading veil first')
                    local veilAt = callIndex(rec, 'delegate:questBaseRewardSeting')
                    local firstEndAt = callIndex(rec, 'endEvent')
                    assert(veilAt and firstEndAt and veilAt < firstEndAt,
                        'the veil dismissal precedes the first endEvent')
                    assert(rec.delegates[2] and rec.delegates[2].name == 'processEvent020'
                        and rec.delegates[2].args[1] == 1,
                        'an Emerick win plays processEvent020 with 1; got '
                        .. tostring(rec.delegates[2] and rec.delegates[2].name) .. ':'
                        .. tostring(rec.delegates[2] and rec.delegates[2].args[1]))
                    assert(rec.delegates[2].handle == rec.fresh,
                        'the survivor scene must use the post-yield quest handle')
                    assert(#rec.delegates == 2,
                        'the waiter delegates only the veil and the survivor scene; got '
                        .. tostring(#rec.delegates))
                    assert(rec.lookups >= 5, 'the waiter should refresh after each yield, got '
                        .. rec.lookups .. ' lookups')
                    assert(rec.transition and rec.transition.milestone == 'duel:outcome'
                        and rec.transition.prog.from == 20 and rec.transition.prog.to == 35
                        and rec.transition.journal.phase == 35
                        and rec.transition.cause == 'coroutineComplete',
                        'the waiter moves Prog and journal 20 -> 35 at duel:outcome on its completing slice')

                    local kickAt = callIndex(rec, 'kickEventContinue:noticeEvent')
                    local sceneAt = callIndex(rec, 'delegate:processEvent020')
                    local transitionAt = callIndex(rec, 'transition:duel:outcome')
                    local refreshAt = callIndex(rec, 'updateENpcs')
                    local unboundAt = callIndex(rec, 'sendGameMessage:' .. bahamut.gameMessage.UNBOUND_FROM_DUTY)
                    local finishedAt = callIndex(rec, 'contentFinished')
                    local warpAt = callIndex(rec, 'changeZone:' .. bahamut.zone.LIMSA_LOMINSA_230)
                    assert(kickAt and sceneAt and transitionAt and refreshAt and unboundAt
                        and finishedAt and warpAt,
                        'the completion beat must record the kick, scene, transition, refresh, '
                        .. '50012, contentFinished, and changeZone; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(kickAt < sceneAt and sceneAt < transitionAt and transitionAt < refreshAt
                        and refreshAt < unboundAt and unboundAt < finishedAt and finishedAt < warpAt,
                        'the completion beat order is kick, scene, transition, refresh, 50012, '
                        .. 'contentFinished, changeZone; calls: ' .. table.concat(rec.calls, ','))
                    local closingEndAt
                    for index = unboundAt, finishedAt do
                        if rec.calls[index] == 'endEvent' then closingEndAt = index end
                    end

                    assert(closingEndAt ~= nil,
                        'the closing endEvent sits between 50012 and contentFinished; calls: '
                        .. table.concat(rec.calls, ','))
                    local docks = rec.zoneCalls[1]
                    assert(#rec.zoneCalls == 1 and docks.zoneId == bahamut.zone.LIMSA_LOMINSA_230
                        and docks.area == nil and docks.level == 0 and docks.spawnType == 15
                        and docks.x == -639.325 and docks.y == 1.000 and docks.z == 403.967
                        and docks.rot == 1.655,
                        'the waiter wakes the player at the public Limsa docks')
                end)

                it('plays the Merodaulyn variant on winner 2 and falls back to it on an unset winner', function()
                    local rec = driveDuelWaiter({ winner = 2 })
                    assert(rec.delegates[2] and rec.delegates[2].name == 'processEvent020'
                        and rec.delegates[2].args[1] == 2,
                        'a Merodaulyn win plays processEvent020 with 2')
                    assert(rec.transition and rec.transition.prog.to == 35,
                        'a Merodaulyn win still advances to 35')

                    rec = driveDuelWaiter({ winner = 0 })
                    assert(rec.delegates[2] and rec.delegates[2].name == 'processEvent020'
                        and rec.delegates[2].args[1] == 2,
                        'an unset DuelWinner falls back to the Merodaulyn variant')
                end)

                it('bails out of the duel waiter when the quest is gone or Prog has left 20', function()
                    local rec = driveDuelWaiter({ winner = 1, lostAfterPark = true })
                    assert(#rec.signals == 1 and rec.signals[1] == 'duelFought',
                        'the waiter still parks on duelFought before the quest vanishes')
                    assert(rec.delegates[1] and rec.delegates[1].name == 'questBaseRewardSeting',
                        'the veil is dismissed before the park')
                    assertWaiterBailed(rec, 'a waiter whose quest vanished')

                    -- The guard reads Prog, not the journal: a journal still at 20
                    -- with Prog elsewhere is a stale resume.
                    rec = driveDuelWaiter({ winner = 1, prog = 15, journal = 20 })
                    assert(#rec.signals == 1, 'the waiter still parks before the Prog guard')
                    assertWaiterBailed(rec, 'a waiter resumed outside Prog 20')

                    rec = driveDuelWaiter({ winner = 1, absent = true })
                    assert(#rec.delegates == 0 and #rec.signals == 0 and #rec.calls == 0,
                        'a waiter with no owned quest does nothing at all; calls: '
                        .. table.concat(rec.calls, ','))
                end)

                it('offers itself in the same Baderon bucket Legends Adrift already holds OFFER in', function()
                    local quest = loadDispatchQuest(row)

                    local offers = rawget(quest, '_offerList')
                    assert(offers and #offers == 1,
                        'Never the Twain should declare exactly one offer group')
                    -- What a Pirate Wants holds DEFAULT on this same Baderon bucket
                    -- from level 15, and Legends Adrift's OFFER stops matching once
                    -- it is complete, so this offer takes OFFER too.
                    assert(offers[1].priority == bahamut.questPriority.OFFER,
                        'the offer group declares the OFFER priority')
                    local zoneTable = offers[1][bahamut.zone.LIMSA_LOMINSA]
                    local npcSpec = zoneTable and zoneTable['Baderon']
                    assert(npcSpec and type(npcSpec.onTrigger) == 'function',
                        'the offer must key the public Baderon actor with an onTrigger')

                    local oldGetStaticActor = _G.getStaticActor
                    local oldCallClientFunction = _G.callClientFunction
                    _G.getStaticActor = function(name) return { name = name } end
                    local calls = {}
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                        calls[#calls + 1] = 'delegateEvent:' .. tostring(eventName)
                        return true
                    end

                    local addedQuest
                    local startTransition
                    local owned =
                    {
                        getCharVar = function() return 0 end,
                        transition = function(_self, value)
                            startTransition = value
                            calls[#calls + 1] = 'transition:' .. tostring(value.milestone)
                            return 'applied'
                        end,
                        updateENpcs = function() calls[#calls + 1] = 'updateENpcs' end,
                    }
                    local player =
                    {
                        runEventFunction = function() end,
                        addQuest = function(_self, id) addedQuest = id end,
                        getQuest = function() return owned end,
                        getCharVar = function() return 0 end,
                        endEvent = function() calls[#calls + 1] = 'endEvent' end,
                    }
                    local action = npcSpec.onTrigger(player, {})
                    action:perform(player)

                    _G.getStaticActor = oldGetStaticActor
                    _G.callClientFunction = oldCallClientFunction
                    assert(calls[1] == 'delegateEvent:processEvent000', 'accepting delegates processEvent000')
                    assert(addedQuest == quest.questId, 'accepting grants the quest by its own id')
                    assert(startTransition and startTransition.milestone == 'quest:start'
                        and startTransition.prog.to == 0
                        and startTransition.cause == 'coroutineComplete',
                        'accepting seeds the start milestone at Prog 0 on the resumed coroutine')

                    local transitionAt, endEventAt, refreshAt
                    for index, call in ipairs(calls) do
                        if call == 'transition:quest:start' then transitionAt = transitionAt or index end

                        if call == 'endEvent' then endEventAt = endEventAt or index end

                        if call == 'updateENpcs' then refreshAt = refreshAt or index end
                    end

                    assert(transitionAt and endEventAt and refreshAt
                        and endEventAt < transitionAt and transitionAt < refreshAt,
                        'onStart ends the event, transitions, then refreshes the ENpcs; calls: '
                        .. table.concat(calls, ','))
                end)

                it('starts by ending the event, transitioning, then refreshing the ENpcs', function()
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned = makeFixture(65535)
                    quest.onStart(player, owned)
                    assert(rec.transition and rec.transition.milestone == 'quest:start'
                        and rec.transition.prog.to == 0 and rec.transition.journal.phase == 0
                        and rec.transition.cause == 'coroutineComplete',
                        'onStart seeds quest:start at Prog 0 on the resumed coroutine')
                    local endEventAt = callIndex(rec, 'endEvent')
                    local transitionAt = callIndex(rec, 'transition:quest:start')
                    local refreshAt = callIndex(rec, 'updateENpcs')
                    assert(endEventAt and transitionAt and refreshAt
                        and endEventAt < transitionAt and transitionAt < refreshAt,
                        'onStart ends the event, transitions, then refreshes; calls: '
                        .. table.concat(rec.calls, ','))
                end)

                it('cannot be accepted until Legends Adrift is complete', function()
                    local quest = loadDispatchQuest(row)
                    local function playerWith(completed, level)
                        return
                        {
                            hasQuest = function() return false end,
                            hasCompletedQuest = function(_self, id)
                                return completed[id] == true
                            end,
                            getClassLevel = function() return level end,
                        }
                    end
                    local previous = bahamut.quest.mainScenario.LEGENDS_ADRIFT
                    -- canAcceptQuest gates both the offer and its graphic.
                    assert(quest.canAcceptQuest(playerWith({}, 50)) == false,
                        'the offer must stay hidden while Legends Adrift is unfinished')
                    assert(quest.canAcceptQuest(playerWith({ [previous] = true }, 12)) == false,
                        'the offer requires level 13')
                    assert(quest.canAcceptQuest(playerWith({ [previous] = true }, 13)) == true,
                        'completing Legends Adrift at level 13 opens the offer')
                end)

                it('hands Baderon the highest class level for the reward scene', function()
                    local quest = loadDispatchQuest(row)
                    local entry = bahamut.test.dispatch.npcRoute(quest, bahamut.zone.LIMSA_LOMINSA, 'Baderon')
                    assert(entry and type(entry.onTrigger) == 'function',
                        'the turn-in must build its progressEvent per player')

                    local levels = { [bahamut.classId.MRD] = 18, [bahamut.classId.PUG] = 7 }
                    local asked = {}
                    local player =
                    {
                        getClassLevel = function(_self, classId)
                            asked[#asked + 1] = classId
                            return levels[classId] or 1
                        end,
                    }
                    local _, _, owned = makeFixture(70)
                    local action = entry.onTrigger(player, npcAt(bahamut.enpcClass.BADERON), owned, nil, nil, nil)
                    assert(type(action) == 'table' and action.id == 'processEvent081_2',
                        'the turn-in route returns the processEvent081_2 event; got '
                        .. tostring(type(action) == 'table' and action.id or action))
                    assert(action.options[1] == 18,
                        'the reward scene argument must be the highest class level, got '
                        .. tostring(action.options[1]))
                    assert(#asked > 1,
                        'the level must be read per class id, not from the active class alone')
                end)

                it('turns the tale in at the public Baderon section route', function()
                    local quest = loadDispatchQuest(row)
                    local completion
                    local sectionPriority
                    for _, section in ipairs(quest.sections or {}) do
                        local zoneTable = section[bahamut.zone.LIMSA_LOMINSA]
                        local onFinish = zoneTable and zoneTable.onFinish
                        if onFinish and onFinish['processEvent081_2'] then
                            completion = onFinish['processEvent081_2']
                            sectionPriority = section.priority
                        end

                        if zoneTable then
                            assert(zoneTable['Baderon'] ~= nil,
                                'the reward section routes the public Baderon actor')
                        end
                    end

                    assert(completion, 'the reward section owns its completion')
                    -- What a Pirate Wants holds DEFAULT on this same Baderon
                    -- bucket, so the turn-in has to outrank it.
                    assert(sectionPriority == bahamut.questPriority.ACTIVE,
                        'the turn-in section declares the ACTIVE priority')

                    local rec, player, owned = makeFixture(70)
                    local graphic
                    local npc = { setQuestGraphic = function(_self, _player, value) graphic = value end }
                    bahamut.quest.clearCompletions(0)
                    bahamut.quest.armCompletion(player, owned, 'eventFinish')
                    local paid = {}
                    local savedQuestReward = bahamut.questReward
                    bahamut.questReward =
                    {
                        grant = function(_player, reward) paid[#paid + 1] = reward end,
                    }
                    local oldCallClientFunction = _G.callClientFunction
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName, ...)
                        rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                    end
                    completion(player, npc, owned, 'processEvent081_2', 'eventFinish', nil)
                    _G.callClientFunction = oldCallClientFunction
                    bahamut.questReward = savedQuestReward
                    local sqrwaAt, transitionAt
                    for index, call in ipairs(rec.calls) do
                        if call == 'delegateEvent:sqrwa' then sqrwaAt = sqrwaAt or index end

                        if call:match('^transition:completion') then transitionAt = transitionAt or index end
                    end

                    assert(sqrwaAt ~= nil and transitionAt ~= nil and sqrwaAt < transitionAt,
                        'the reward dialog must park before completion:event records')
                    assert(#paid == 1 and paid[1].exp == 500 and paid[1].gil == 30000,
                        'the turn-in pays the declared reward once')
                    -- Parley rides the same reward: the client sheet grants it
                    -- from quest_new_reward.csv slot 4 of row 110004.
                    assert(type(paid[1].commands) == 'table' and #paid[1].commands == 1
                        and paid[1].commands[1] == bahamut.command.PARLEY,
                        'the turn-in teaches Parley with the reward')
                    assert(rec.transition and rec.transition.prog.from == 70
                        and rec.transition.prog.to == 71
                        and rec.transition.journal.phase == 71
                        and rec.transition.cause == 'eventFinish',
                        'the turn-in advances Prog 70 -> 71 at its recorded provenance')
                    assert(rec.completed == bahamut.quest.mainScenario.NEVER_THE_TWAIN_SHALL_MEET,
                        'the turn-in completes the quest by its id')
                    assert(graphic == nil,
                        'the turn-in handler makes no quest graphic write of its own')
                end)
            end)

            -- A client push reaches the quest through the actor template, so
            -- these drive the real template's onEventStarted and the real
            -- dispatcher rather than calling quest.onPush directly.
            describe('Template-path pushes', function()
                local DOOR_TEMPLATE = 'scripts/actor_templates/object/ObjectEventDoor.lua'
                local POPULACE_TEMPLATE = 'scripts/actor_templates/populace/PopulaceStandard.lua'
                local PUSH_EVENT_TYPE = 2

                local function loadTemplate(path)
                    for _, enumPath in ipairs(
                        {
                            'scripts/enum/item.lua',
                            'scripts/enum/actor_state.lua',
                            'scripts/enum/spawn.lua',
                            'scripts/data/teleports.lua',
                            'scripts/globals/teleports.lua',
                        }) do
                        dofile(enumPath)
                    end

                    return dofile(path)
                end

                -- The refresh mirrors the engine: it re-derives the ENpc rows
                -- from the journal phase the transition just wrote.
                local function pushThroughTemplate(templatePath, phase, classId, actorName, answer)
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned = makeFixture(phase,
                        { inEcho = true, zoneId = bahamut.zone.RHOTANO_SEA })
                    owned.updateENpcs = function()
                        rec.calls[#rec.calls + 1] = 'updateENpcs'
                        quest.onStateChange(player, owned)
                    end
                    player.hasQuest = function(_self, questId) return questId == NEVER_THE_TWAIN_SHALL_MEET end
                    player.getEventType = function() return PUSH_EVENT_TYPE end
                    player.getEventName = function() return 'pushDefault' end
                    rec.delegated = {}
                    rec.warps = {}
                    rec.endEvents = 0
                    local endEvent = player.endEvent
                    player.endEvent = function(...)
                        rec.endEvents = rec.endEvents + 1
                        return endEvent(...)
                    end
                    local npc =
                    {
                        actorName = actorName,
                        getName = function() return actorName end,
                        getActorClassId = function() return classId end,
                    }

                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    _G.callClientFunction = function(_player, verb, _target, _owner, eventName)
                        if verb == 'eventDoorMoveAsk' then
                            rec.calls[#rec.calls + 1] = 'eventDoorMoveAsk'
                            return 0
                        end

                        rec.delegated[#rec.delegated + 1] = eventName
                        rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                        if eventName == 'contentsJoinAskInBasaClass' then return answer end

                        return nil
                    end
                    _G.getWorldManager = function()
                        return
                        {
                            warpToPrivateArea = function(_self, _player, area, level, x, y, z)
                                rec.warps[#rec.warps + 1] = { area = area, level = level, x = x, y = y, z = z }
                                rec.calls[#rec.calls + 1] = 'warpToPrivateArea'
                            end,
                            changeZone = function() rec.calls[#rec.calls + 1] = 'changeZone' end,
                            changeZoneContent = function() rec.calls[#rec.calls + 1] = 'changeZoneContent' end,
                            warpToPosition = function() rec.calls[#rec.calls + 1] = 'warpToPosition' end,
                        }
                    end

                    local ok, err = pcall(function()
                        local entity = loadTemplate(templatePath)
                        entity.onEventStarted(player, npc, 'pushDefault')
                    end)
                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldManager = oldGetWorldManager
                    assert(ok, err)
                    return rec, quest
                end

                it('routes EVENTDOOR_SHIP1 at prog 10 through ObjectEventDoor into the hold', function()
                    local rec = pushThroughTemplate(DOOR_TEMPLATE, 10,
                        bahamut.enpcClass.EVENTDOOR_SHIP1, 'Man2l0_Echo_Eventdoor1')
                    assert(not callsContain(rec, 'eventDoorMoveAsk'),
                        'a quest-held door must not fall through to the move question; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(rec.delegated[1] == 'processEvent012' and #rec.delegated == 1,
                        'the door push delegates processEvent012, got ' .. tostring(rec.delegated[1]))
                    assert(rec.transition and rec.transition.milestone == 'hob:hold'
                        and rec.transition.prog.from == 10 and rec.transition.prog.to == 15,
                        'the door push advances Prog 10 -> 15')
                    assert(#rec.warps == 1 and rec.warps[1].area == 'PrivateAreaMasterPast'
                        and rec.warps[1].level == 1,
                        'the door push warps to hold level 1')
                    assertWarpOrder(rec, 'hob:hold', 'warpToPrivateArea', 'the door push')
                end)

                it('ends the EVENTDOOR_SHIP1 event before the warp', function()
                    local rec = pushThroughTemplate(DOOR_TEMPLATE, 10,
                        bahamut.enpcClass.EVENTDOOR_SHIP1, 'Man2l0_Echo_Eventdoor1')
                    local endEventAt = callIndex(rec, 'endEvent')
                    local warpAt = callIndex(rec, 'warpToPrivateArea')
                    assert(rec.endEvents >= 1 and endEventAt and warpAt and endEventAt < warpAt,
                        'the first endEvent must precede the warp; calls: ' .. table.concat(rec.calls, ','))
                end)

                it('arms the hold stairs and the duty trigger after the 10 -> 15 push', function()
                    local rec = pushThroughTemplate(DOOR_TEMPLATE, 10,
                        bahamut.enpcClass.EVENTDOOR_SHIP1, 'Man2l0_Echo_Eventdoor1')
                    assert(rec.pushed[bahamut.enpcClass.EVENTDOOR_SHIP2] == true
                        and rec.pushed[bahamut.enpcClass.TRIGGER_DUTYSTART] == true,
                        'the refresh after the push arms the hold stairs and the duty trigger')
                end)

                it('routes EVENTDOOR_SHIP2 at prog 15 through ObjectEventDoor to the duty confirm', function()
                    local rec = pushThroughTemplate(DOOR_TEMPLATE, 15,
                        bahamut.enpcClass.EVENTDOOR_SHIP2, 'Man2l0_Echo_Eventdoor2', 0)
                    assert(not callsContain(rec, 'eventDoorMoveAsk'),
                        'a quest-held door must not fall through to the move question; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(rec.delegated[1] == 'contentsJoinAskInBasaClass' and #rec.delegated == 1,
                        'the hold stairs push asks the duty confirm, got ' .. tostring(rec.delegated[1]))
                    assert(#rec.warps == 1 and rec.warps[1].level == 0,
                        'a declined confirm walks back to the interior deck')
                end)

                it('routes TRIGGER_DUTYSTART at prog 15 through PopulaceStandard to the duty confirm', function()
                    local rec = pushThroughTemplate(POPULACE_TEMPLATE, 15,
                        bahamut.enpcClass.TRIGGER_DUTYSTART, 'Man2l0_Echo_Push_Dutystart', 0)
                    assert(rec.delegated[1] == 'contentsJoinAskInBasaClass' and #rec.delegated == 1,
                        'the duty trigger asks the duty confirm, got ' .. tostring(rec.delegated[1]))
                    assert(#rec.warps == 0 and rec.transition == nil,
                        'a declined duty confirm leaves the player and the journal alone')
                    assert(rec.endEvents >= 1, 'the push window closes')
                end)

                it('closes TRIGGER_DUTYSTART pushed at prog 10 without opening anything', function()
                    local rec = pushThroughTemplate(POPULACE_TEMPLATE, 10,
                        bahamut.enpcClass.TRIGGER_DUTYSTART, 'Man2l0_Echo_Push_Dutystart')
                    assert(rec.endEvents >= 1,
                        'an undeclared default-armed trigger must end the event; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(#rec.delegated == 0 and #rec.warps == 0 and rec.transition == nil,
                        'an undeclared trigger plays nothing, warps nowhere and moves no journal; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(#rec.calls == rec.endEvents,
                        'endEvent is the only call an undeclared trigger makes; calls: '
                        .. table.concat(rec.calls, ','))
                end)
            end)
        end,
    },
    {
        name = 'Treasures of the Main',
        questPath = 'scripts/quests/main_scenario/Limsa_Lominsa/02_Treasures_of_the_Main.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: Treasures of the Main
            -----------------------------------

            dofile('scripts/enum/message_type.lua')
            dofile('scripts/enum/game_message.lua')
            dofile('scripts/enum/inv_error.lua')
            dofile('scripts/enum/inventory_location.lua')
            dofile('scripts/globals/npc_registry.lua')
            dofile('scripts/globals/grand_company.lua')
            dofile('scripts/globals/interaction/quest_rewards.lua')

            describe('Interaction sections', function()
                local quest

                setup(function()
                    quest = Quest.getByQuestId(
                        bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN)
                    if quest == nil then
                        quest = loadDispatchQuest(row, { reset = false })
                    end
                end)

                local function hasRoute(zoneId, npcName)
                    for _, section in ipairs(quest.sections) do
                        local npcs = section[zoneId]
                        if npcs and npcs[npcName] then
                            return true
                        end
                    end

                    return false
                end

                local function findRoute(zoneId, npcName)
                    for _, section in ipairs(quest.sections) do
                        local npcs = section[zoneId]
                        if npcs and npcs[npcName] and section.check then
                            return npcs[npcName], section
                        end
                    end
                end

                it('declares the escort content area on the current area', function()
                    local escort = quest.contentAreas and quest.contentAreas.escort
                    assert(escort, 'Treasures should declare its escort content area')
                    assert(escort.path == '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent'
                        and escort.actor == 'Man0l101'
                        and escort.content == 'SimpleContentMan0l101'
                        and escort.contentZoneId == 128
                        and escort.from == 'currentArea',
                        'Treasures escort declaration must preserve path, actor, content, zone, and source')
                end)

                it('owns every assigned neutral and advancing route in Quest sections', function()
                    local limsa = bahamut.zone.LIMSA_LOMINSA
                    local limsaPublic = bahamut.zone.LIMSA_LOMINSA
                    local lower = bahamut.zone.LOWER_LA_NOSCEA
                    for _, name in ipairs(
                        {
                            'Baderon', 'Bodenolf', 'Man0l1_Bodenolf', 'Man0l1_Hnaanza',
                            'Man0l1_Adventurer1', 'Man0l1_Adventurer2', 'Man0l1_Adventurer3',
                            'Man0l1_Trigger_Armbsm', 'FSH_Trigger',
                            'Isaudorel', 'Msk_Trigger', 'Echo_Exit_Trigger', 'Man0l1_Fsh_Sisipu',
                            -- The gate trigger sits on the seam and must also answer
                            -- from the Limsa side.
                            'Seafld0_Push_Limsa_Entrance',
                        }) do
                        assert(hasRoute(limsa, name), name .. ' should be a Limsa Quest route')
                    end

                    for _, name in ipairs(
                        {
                            'Man0l1_Fld1_Windworn_Corpse', 'Man0l1_Fld1_Glassyeyed_Corpse',
                            'Man0l1_Fld1_Fearstricken_Corpse', 'Man0l1_Fld1_Sisipu',
                            'Seafld0_Push_Limsa_Entrance',
                        }) do
                        assert(hasRoute(lower, name), name .. ' should be a Lower La Noscea Quest route')
                    end

                    for _, name in ipairs(
                        {
                            'Crapulous_Adventurer', 'Skittish_Adventurer', 'Duplicitous_Trader',
                            'Debonair_Pirate', 'Onyx_Haired_Adventurer', 'Relaxing_Adventurer',
                            'Yshtola', 'Mytesyn', 'Cocksure_Cockswain', 'Solicitous_Sellsword',
                            'Sententious_Sellsword',
                        }) do
                        assert(hasRoute(limsaPublic, name), name .. ' should be a Limsa public Quest route')
                    end
                end)

                it('resolves the Zephyr Gate push from the Limsa side of the seam', function()
                    -- Reload into a clean registry because shared-VM specs may clear
                    -- the file-level setup registry before this lookup.
                    bahamut.questDispatch.reset()
                    loadDispatchQuest(row, { reset = false })

                    -- The trigger spawns in zone 128, but the client can fire the push
                    -- while the player's session zone id is still 133 (pre-crossing),
                    -- so findActiveRoute must resolve from either side of the seam.
                    local player =
                    {
                        hasQuest = function(_self, id) return id == quest.questId end,
                        getQuest = function() return {} end,
                        getCharVar = function() return 48 end,
                        getZoneId = function() return bahamut.zone.LIMSA_LOMINSA end,
                    }
                    local route = bahamut.questDispatch.findActiveRoute(
                        player, 'Seafld0_Push_Limsa_Entrance')
                    assert(route ~= nil,
                        'the Zephyr Gate push should resolve on the Limsa (133) side of the seam')
                end)

                it('routes both Baderon alias names to the same registered section', function()
                    -- Reload into a clean registry because shared-VM specs may clear
                    -- the file-level setup registry before this lookup.
                    bahamut.questDispatch.reset()
                    loadDispatchQuest(row, { reset = false })

                    local limsa = bahamut.zone.LIMSA_LOMINSA
                    local publicBucket = bahamut.questDispatch._sections[limsa].baderon
                    local privateBucket = bahamut.questDispatch._sections[limsa].man0l1_baderon
                    assert(publicBucket and #publicBucket > 0, 'Baderon should have a registered section')
                    assert(privateBucket and #privateBucket > 0, 'Man0l1_Baderon should have a registered section')

                    -- The quest also writes both concrete names directly for their own
                    -- distinct beats (arrival, turn-in), so only the entries built from
                    -- the Baderon alias group key share one hook table; find that pair
                    -- rather than assuming either bucket's first entry is it.
                    local sharedHookTable = false
                    for _, publicEntry in ipairs(publicBucket) do
                        for _, privateEntry in ipairs(privateBucket) do
                            if publicEntry.npc == privateEntry.npc then
                                sharedHookTable = true
                            end
                        end
                    end

                    assert(sharedHookTable,
                        'Baderon and Man0l1_Baderon should both resolve to the alias group hook table')
                end)

                it('routes the guild-arrival chatter only at SEQ_000', function()
                    local limsaPublic = bahamut.zone.LIMSA_LOMINSA
                    local route, section = findRoute(limsaPublic, 'Crapulous_Adventurer')
                    assert(route and route.id == 'processEvent010_2',
                        'Crapulous Adventurer should progress processEvent010_2')
                    assert(section.check(nil, 0) == true,
                        'the crowd chatter must route at SEQ_000')
                    assert(section.check(nil, 3) == false,
                        'the crowd chatter must not route past SEQ_000')
                end)

                it('sends the Marauders sub-step deeper into the Echo on the MSK trigger', function()
                    local limsa = bahamut.zone.LIMSA_LOMINSA
                    local completion
                    for _, section in ipairs(quest.sections) do
                        local zoneTable = section[limsa]
                        if zoneTable and zoneTable['Msk_Trigger'] then
                            completion = zoneTable.onFinish and zoneTable.onFinish['processEvent040']
                        end
                    end

                    assert(completion, 'the MSK trigger route should own its completion')

                    local counters = { [1] = 1 }
                    local zoneCalls = {}
                    local owned =
                    {
                        getCounter = function(_self, index) return counters[index] or 0 end,
                        incrementCounter = function(_self, index, delta)
                            counters[index] = (counters[index] or 0) + delta
                        end,
                        updateENpcs = function() end,
                    }
                    local oldGetWorldManager = _G.getWorldManager
                    _G.getWorldManager = function()
                        return
                        {
                            changeZone = function(_self, _player, _privateArea, _privateAreaType, _spawnType, _x, _y, _z, _rotation, zoneId)
                                zoneCalls[#zoneCalls + 1] = zoneId
                            end,
                        }
                    end

                    completion(nil, nil, owned)

                    _G.getWorldManager = oldGetWorldManager
                    assert(counters[1] == 2, 'the MSK trigger should advance the Marauders sub-step')
                    assert(#zoneCalls == 1 and zoneCalls[1] == bahamut.zone.LIMSA_LOMINSA_230,
                        'the MSK trigger should send the adventurer back into zone 230')
                end)

                it('refuses the MSK and Echo exit pushes off their sub-steps', function()
                    local limsa = bahamut.zone.LIMSA_LOMINSA
                    local mskRoute, echoRoute
                    for _, section in ipairs(quest.sections) do
                        local zoneTable = section[limsa]
                        if zoneTable and zoneTable['Msk_Trigger'] then
                            mskRoute = zoneTable['Msk_Trigger'].onPush
                        end

                        if zoneTable and zoneTable['Echo_Exit_Trigger'] then
                            echoRoute = zoneTable['Echo_Exit_Trigger'].onPush
                        end
                    end

                    assert(type(mskRoute) == 'function' and type(echoRoute) == 'function',
                        'both trigger pushes should carry counter-gated handlers')

                    local player = {}
                    local function ownedAt(step)
                        return
                        {
                            getCounter = function(_self, index)
                                return index == quest.counters.marauder and step or 0
                            end,
                        }
                    end

                    -- Wrong substeps must close the always-armed base circles quietly.
                    for _, step in ipairs({ 0, 2, 4 }) do
                        local refusal = mskRoute(player, nil, ownedAt(step))
                        assert(type(refusal) == 'table' and refusal.id == nil,
                            'the descent must refuse off sub-step 1')
                    end

                    for _, step in ipairs({ 0, 1, 4 }) do
                        local refusal = echoRoute(player, nil, ownedAt(step))
                        assert(type(refusal) == 'table' and refusal.id == nil,
                            'the Echo exit must refuse off sub-step 3')
                    end

                    local descent = mskRoute(player, nil, ownedAt(1))
                    assert(type(descent) == 'table' and descent.id == 'processEvent040',
                        'sub-step 1 must hand back the descent scene')
                    local exitScene = echoRoute(player, nil, ownedAt(3))
                    assert(type(exitScene) == 'table' and exitScene.id == 'processEvent060',
                        'sub-step 3 must hand back the Echo exit scene')
                end)

                it('latches the Marauders eject and warps out on the Echo exit trigger', function()
                    local limsa = bahamut.zone.LIMSA_LOMINSA
                    local completion
                    for _, section in ipairs(quest.sections) do
                        local zoneTable = section[limsa]
                        if zoneTable and zoneTable['Echo_Exit_Trigger'] then
                            completion = zoneTable.onFinish and zoneTable.onFinish['processEvent060']
                        end
                    end

                    assert(completion, 'the Echo exit trigger route should own its completion')

                    local counters = { [0] = 1, [1] = 3 }
                    local flagWrites = {}
                    local pearls = 0
                    local warps = 0
                    local owned =
                    {
                        getCounter = function(_self, index) return counters[index] or 0 end,
                        incrementCounter = function(_self, index, delta)
                            counters[index] = (counters[index] or 0) + delta
                        end,
                        getQuestFlag = function(_self, bit) return flagWrites[bit] == true end,
                        setQuestFlag = function(_self, bit, value) flagWrites[bit] = value end,
                        newNpcLsMsg = function() pearls = pearls + 1 end,
                        updateENpcs = function() end,
                    }
                    local player =
                    {
                        sendGameMessage = function() end,
                    }
                    local oldGetWorldManager = _G.getWorldManager
                    _G.getWorldManager = function()
                        return { warpToPublicArea = function() warps = warps + 1 end }
                    end

                    completion(player, nil, owned)

                    _G.getWorldManager = oldGetWorldManager
                    assert(counters[1] == 4, 'the Echo exit should finish the Marauders sub-steps')
                    assert(flagWrites[quest.flags.LeftMaraudersGuild] == true,
                        'the Echo exit must latch the eject flag')
                    assert(pearls == 1, 'both errands done should arm the pearl call')
                    assert(warps == 1, 'the Echo exit should warp to the public area')
                end)

                it('answers the hand-signal lesson prompts from the fisher route', function()
                    local limsa = bahamut.zone.LIMSA_LOMINSA
                    local sisipu, sisipuSection = findRoute(limsa, 'Man0l1_Fsh_Sisipu')
                    assert(sisipu and sisipu.onTrigger and sisipu.onEmote and sisipuSection.check,
                        'the fisher route must expose onTrigger and onEmote')
                    assert(sisipuSection.check(nil, 40) == true and sisipuSection.check(nil, 48) == false,
                        'the hand-signal lesson must route only at SEQ_040')

                    local events = {}
                    local counters = { [2] = 0 }
                    local owned =
                    {
                        getCounter = function(_self, index) return counters[index] or 0 end,
                        incrementCounter = function(_self, index, delta)
                            counters[index] = (counters[index] or 0) + delta
                        end,
                        updateENpcs = function() end,
                    }
                    local player =
                    {
                        endEvent = function() end,
                        doEmote = function() end,
                        sendGameMessage = function() end,
                        getQuest = function() return owned end,
                        getCharVar = function() return 40 end,
                    }
                    local npc = { Id = 0x40000001 }

                    local oldCallClientFunction = _G.callClientFunction
                    local oldWait = _G.wait
                    local oldGetWorldMaster = _G.getWorldMaster
                    local oldGetWorldManager = _G.getWorldManager
                    local warps = 0
                    _G.callClientFunction = function(_player, _name, _target, _quest, eventName)
                        events[#events + 1] = eventName
                    end
                    _G.wait = function() end
                    _G.getWorldMaster = function() return {} end
                    _G.getWorldManager = function()
                        return { warpToPublicArea = function() warps = warps + 1 end }
                    end
                    owned.transition = function(_self, _spec) return 'applied' end

                    -- The opening talk shows the first prompt and arms the step counter.
                    sisipu.onTrigger(player, npc, owned)
                    assert(events[#events] == 'processEvent601_1' and counters[2] == 1,
                        'the opening talk should show the first prompt and arm step 1')

                    -- A correct step-1 emote advances to the step-2 prompt.
                    sisipu.onEmote(player, npc, owned, 'emoteDefault1')
                    assert(events[#events] == 'processEvent601_2' and counters[2] == 2,
                        'a correct step-1 emote should advance to step 2')

                    -- A wrong step-2 emote replays the step-2 prompt without advancing.
                    sisipu.onEmote(player, npc, owned, 'emoteDefault6')
                    assert(events[#events] == 'processEvent601_2' and counters[2] == 2,
                        'a wrong emote should replay its own step without advancing')

                    -- Steps 3 through 6 walk the remaining signals to the last step.
                    sisipu.onEmote(player, npc, owned, 'emoteDefault2')
                    sisipu.onEmote(player, npc, owned, 'emoteDefault3')
                    sisipu.onEmote(player, npc, owned, 'emoteDefault4')
                    assert(counters[2] == 5, 'four correct signals should reach step 5')
                    sisipu.onEmote(player, npc, owned, 'emoteDefault5')
                    assert(counters[2] == 6, 'five correct signals should reach step 6')

                    -- The sixth signal ends the lesson and returns to the public area.
                    sisipu.onEmote(player, npc, owned, 'emoteDefault6')
                    assert(events[#events] == 'processEvent602', 'the final signal should close the lesson')
                    assert(warps == 1, 'the final signal should warp back to the public area')

                    _G.callClientFunction = oldCallClientFunction
                    _G.wait = oldWait
                    _G.getWorldMaster = oldGetWorldMaster
                    _G.getWorldManager = oldGetWorldManager
                end)

                it('forwards the escort completion transition result unchanged', function()
                    local owned =
                    {
                        transition = function(_self, spec)
                            assert(spec.milestone == 'escort:complete')
                            assert(spec.prog.from == 50 and spec.prog.to == 55)
                            assert(spec.journal.phase == 55)
                            assert(spec.cause == 'coroutineComplete')
                            return 'applied'
                        end,
                    }
                    local player =
                    {
                        getQuest = function(_self, id)
                            assert(id == bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN)
                            return owned
                        end,
                    }
                    assert(quest:transition(player,
                        {
                            milestone = 'escort:complete',
                            prog = { from = 50, to = 55 },
                            journal = { phase = 55 },
                            cause = 'coroutineComplete',
                        }) == 'applied', 'escort transition result should be applied')
                end)

                it('re-fetches the owned quest across the escort waiter yields', function()
                    local stale = {}
                    local fresh = {}
                    local calls = {}
                    local transition
                    local loadedQuest = quest
                    local oldGetProg = loadedQuest.getProg
                    loadedQuest.getProg = function() return 50 end
                    local oldTransition = loadedQuest.transition
                    local oldWaitForSignal = _G.waitForSignal
                    local oldWait = _G.wait
                    local oldKickEventContinue = _G.kickEventContinue
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    local oldGetWorldMaster = _G.getWorldMaster
                    loadedQuest.transition = function(_self, _player, spec)
                        transition = spec
                        return 'applied'
                    end
                    _G.waitForSignal = function(signal)
                        return coroutine.yield('signal:' .. signal)
                    end
                    _G.wait = function(seconds)
                        return coroutine.yield('wait:' .. tostring(seconds))
                    end
                    _G.kickEventContinue = function()
                        return coroutine.yield('kick')
                    end
                    _G.callClientFunction = function(_player, _name, _target, targetQuest, eventName)
                        calls[#calls + 1] = eventName
                        if eventName == 'processEvent605' then
                            assert(targetQuest == fresh,
                                'escort arrival must use the post-yield quest handle')
                        end
                    end
                    _G.getWorldManager = function()
                        return { changeZone = function() end }
                    end
                    _G.getWorldMaster = function() return {} end
                    local lookups = 0
                    local player =
                    {
                        getQuest = function(_self, id)
                            assert(id == bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN)
                            lookups = lookups + 1
                            return lookups == 1 and stale or fresh
                        end,
                        endEvent = function() end,
                        sendGameMessage = function() end,
                        getZone = function()
                            return { contentFinished = function() end }
                        end,
                    }
                    local co = coroutine.create(function()
                        loadedQuest.onEventStarted(player, {}, 'noticeEvent')
                    end)
                    local ok, err = coroutine.resume(co)
                    assert(ok, err)
                    while coroutine.status(co) ~= 'dead' do
                        ok, err = coroutine.resume(co)
                        assert(ok, err)
                    end

                    loadedQuest.transition = oldTransition
                    loadedQuest.getProg = oldGetProg
                    _G.waitForSignal = oldWaitForSignal
                    _G.wait = oldWait
                    _G.kickEventContinue = oldKickEventContinue
                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldManager = oldGetWorldManager
                    _G.getWorldMaster = oldGetWorldMaster
                    assert(transition and transition.prog.from == 50
                        and transition.prog.to == 55,
                        'escort waiter must transition the refreshed quest to SEQ_055')
                    assert(lookups >= 5, 'escort waiter should refresh after each yield')
                    assert(calls[1] == 'questBaseRewardSeting'
                        and calls[2] == 'processEvent605',
                        'escort waiter must retain the veil and arrival delegates')
                end)

                it('routes Treasures branches from Prog when journal phase diverges', function()
                    local limsa = bahamut.zone.LIMSA_LOMINSA
                    local hnaanza, hnaanzaSection = findRoute(limsa, 'Man0l1_Hnaanza')
                    assert(hnaanza and hnaanza.onTrigger and hnaanzaSection.check)

                    local prog = 80
                    local player =
                    {
                        getCharVar = function(_, name)
                            return name == 'Quest[110002]Prog' and prog or 0
                        end,
                    }
                    -- The section check is fed the Prog the dispatch read; the journal phase
                    -- behind the handle is deliberately the other value here.
                    local journal = { getPhase = function() return 85 end }
                    assert(hnaanzaSection.check(player, prog, journal),
                        'Prog 80 must select Hnaanza despite journal phase 85')

                    local oldGetStaticActor = _G.getStaticActor
                    _G.getStaticActor = function(name) return { name = name } end
                    local action = hnaanza.onTrigger(player, {}, journal)
                    assert(action and action.id == 'processEvent632',
                        'Prog 80 must select the initial Hnaanza event')

                    prog = 85
                    journal.getPhase = function() return 80 end
                    assert(hnaanzaSection.check(player, prog, journal),
                        'Prog 85 must keep the Hnaanza route active despite journal phase 80')
                    action = hnaanza.onTrigger(player, {}, journal)
                    assert(action and action.id == 'processEvent632_2',
                        'Prog 85 must select the follow-up Hnaanza event')
                    _G.getStaticActor = oldGetStaticActor
                end)

                -- The declared phases are the single home for icons and journal markers, and
                -- two of them derive from live state rather than from a fixed list.
                local function phaseFixture(phase, counters, flags)
                    local rec = { icons = {}, talked = {}, pushed = {}, flagWrites = {} }
                    local owned
                    owned =
                    {
                        questId = bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN,
                        getPhase = function() return phase end,
                        getCounter = function(_self, index) return (counters or {})[index] or 0 end,
                        getQuestFlag = function(_self, bit) return (flags or {})[bit] == true end,
                        setQuestFlag = function(_self, bit, value) rec.flagWrites[bit] = value end,
                        getFlag = bahamut.handleMethods.quest.getFlag,
                        transition = function(_self, spec)
                            rec.transition = spec
                            return 'applied'
                        end,
                        setENpc = function(_self, classId, state, talk, emote, push)
                            rec.icons[classId] = state
                            rec.talked[classId] = talk
                            rec.pushed[classId] = push
                        end,
                    }
                    local player =
                    {
                        getQuest = function() return owned end,
                        getCharVar = function(_self, name)
                            return name:match('Prog$') and phase or 0
                        end,
                    }
                    return rec, player, owned
                end

                local function markerSet(player, owned)
                    local out = {}
                    for _, id in ipairs({ quest.getJournalMarkers(player, owned) }) do
                        out[id] = true
                    end

                    return out
                end

                it('derives fixed-list phases and their markers from one declaration', function()
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon
                    local marker = bahamut.journalMarker.treasuresOfTheMain

                    local rec, player, owned = phaseFixture(0)
                    quest.onStateChange(player, owned)
                    assert(rec.icons[enpc.BADERON] == icon.MAP
                        and rec.icons[enpc.YSHTOLA] == icon.NONE,
                        'the guild arrival marks Baderon and leaves the crowd dark')
                    local markers = { quest.getJournalMarkers(player, owned) }
                    assert(#markers == 1 and markers[1] == marker.BADERON,
                        'the guild arrival marks Baderon in the journal')

                    rec, player, owned = phaseFixture(48)
                    quest.onStateChange(player, owned)
                    assert(rec.icons[enpc.ZEPHYR_TRIGGER] == icon.HIDE
                        and rec.talked[enpc.ZEPHYR_TRIGGER] == false
                        and rec.pushed[enpc.ZEPHYR_TRIGGER] == true,
                        'Zephyr Gate is a push-only trigger with the quest-active icon')
                    assert(markerSet(player, owned)[marker.ZEPHYR_GATE],
                        'SEQ_048 marks Zephyr Gate')

                    rec, player, owned = phaseFixture(40)
                    quest.onStateChange(player, owned)
                    assert(rec.icons[enpc.SISIPU_EMOTE] == icon.MAP
                        and rec.talked[enpc.SISIPU_EMOTE] == true,
                        'the hand-signal lesson marks Sisipu and still answers a talk')

                    rec, player, owned = phaseFixture(92)
                    quest.onStateChange(player, owned)
                    assert(rec.icons[enpc.BADERON] == icon.PLATE,
                        'the reward turn-in shows Baderon the plate icon')
                end)

                it('derives the errand phase from its two counters', function()
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon
                    local marker = bahamut.journalMarker.treasuresOfTheMain
                    local oldGetWorldManager = _G.getWorldManager
                    local warps = 0
                    _G.getWorldManager = function()
                        return { warpToPublicArea = function() warps = warps + 1 end }
                    end

                    local rec, player, owned = phaseFixture(7, { [0] = 0, [1] = 0 })
                    quest.onStateChange(player, owned)
                    assert(rec.icons[enpc.CHARLYS] == icon.MAP
                        and rec.icons[enpc.ISAUDOREL] == icon.MAP,
                        'both errands owed marks both guild contacts')
                    assert(rec.icons[enpc.MSK_TRIGGER] == icon.NONE
                        and rec.pushed[enpc.MSK_TRIGGER] == false
                        and rec.icons[enpc.MERLZIRN] == nil,
                        'the descent trigger stays declared but dark so its push-off rides restreams')
                    assert(rec.icons[enpc.ECHO_EXIT_TRIGGER] == icon.NONE
                        and rec.pushed[enpc.ECHO_EXIT_TRIGGER] == false,
                        'the Echo exit class stays dark off sub-step 3; HIDE would mark the public leg-04 trigger')
                    local markers = markerSet(player, owned)
                    assert(markers[marker.CUL_GUILD] and markers[marker.MSK_GUILD],
                        'both errands owed marks both guilds in the journal')

                    rec, player, owned = phaseFixture(7, { [0] = 1, [1] = 1 })
                    quest.onStateChange(player, owned)
                    assert(rec.icons[enpc.CHARLYS] == icon.NONE,
                        'the finished Culinarians errand goes dark')
                    assert(rec.icons[enpc.MSK_TRIGGER] == icon.HIDE
                        and rec.pushed[enpc.MSK_TRIGGER] == true,
                        'sub-step 1 opens the Marauders Echo trigger')
                    markers = markerSet(player, owned)
                    assert(not markers[marker.CUL_GUILD] and markers[marker.MSK_GUILD],
                        'only the unfinished errand keeps its journal marker')

                    rec, player, owned = phaseFixture(7, { [0] = 1, [1] = 2 })
                    quest.onStateChange(player, owned)
                    assert(rec.icons[enpc.MERLZIRN] == icon.NONE
                        and rec.icons[enpc.MSK_TRIGGER] == icon.NONE
                        and rec.pushed[enpc.MSK_TRIGGER] == false,
                        'sub-step 2 swaps the trigger for Merlzirn and keeps the push dark')
                    assert(rec.icons[enpc.ISAUDOREL] == icon.MAP,
                        'Isaudorel takes the objective back to send the adventurer deeper')

                    rec, player, owned = phaseFixture(7, { [0] = 1, [1] = 3 })
                    quest.onStateChange(player, owned)
                    assert(rec.pushed[enpc.ECHO_EXIT_TRIGGER] == true
                        and rec.icons[enpc.ECHO_EXIT_TRIGGER] == icon.HIDE,
                        'sub-step 3 opens the Echo exit')
                    assert(rec.icons[enpc.MSK_TRIGGER] == icon.NONE
                        and rec.pushed[enpc.MSK_TRIGGER] == false,
                        'sub-step 3 keeps the descent trigger dark')

                    warps = 0
                    rec, player, owned = phaseFixture(7, { [0] = 1, [1] = 4 })
                    quest.onStateChange(player, owned)
                    assert(rec.flagWrites[quest.flags.LeftMaraudersGuild] == true and warps == 1,
                        'the finished Marauders errand latches and ejects exactly once')
                    assert(rec.pushed[enpc.MSK_TRIGGER] == false
                        and rec.pushed[enpc.ECHO_EXIT_TRIGGER] == false,
                        'the finished errand keeps both trigger classes dark')

                    warps = 0
                    rec, player, owned = phaseFixture(7, { [0] = 1, [1] = 4 },
                        { [quest.flags.LeftMaraudersGuild] = true })
                    quest.onStateChange(player, owned)
                    assert(warps == 0, 'a latched eject never repeats')
                    _G.getWorldManager = oldGetWorldManager
                end)

                it('re-arms Zephyr Gate for an abandoned duty run', function()
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon

                    -- The mid-duty rebuild re-arms the gate push so an abandoned run can
                    -- restart a fresh instance, and never moves the journal.
                    local rec, player, owned = phaseFixture(50)
                    quest.onStateChange(player, owned)
                    assert(rec.icons[enpc.ZEPHYR_TRIGGER] == icon.HIDE
                        and rec.talked[enpc.ZEPHYR_TRIGGER] == false
                        and rec.pushed[enpc.ZEPHYR_TRIGGER] == true,
                        'SEQ_050 must re-arm the Zephyr Gate push')
                    assert(rec.transition == nil,
                        'the mid-duty rebuild must not move the journal')
                end)

                it('pays the guild report reward exactly once', function()
                    local limsa = bahamut.zone.LIMSA_LOMINSA
                    local completion
                    for _, section in ipairs(quest.sections) do
                        local zoneTable = section[limsa]
                        if zoneTable and zoneTable['FSH_Trigger'] then
                            completion = zoneTable.onFinish
                                and zoneTable.onFinish['processEvent620']
                        end
                    end

                    assert(completion, 'the guild-report route should own its completion')

                    local grants = {}
                    local outcome = 'applied'
                    local pearls = 0
                    local owned =
                    {
                        questId = bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN,
                        transition = function() return outcome end,
                        newNpcLsMsg = function() pearls = pearls + 1 end,
                        updateENpcs = function() end,
                    }
                    local player =
                    {
                        getID = function() return 0x5c1 end,
                        getQuest = function() return owned end,
                        getCharVar = function() return 65 end,
                    }
                    local oldGrant = bahamut.questReward.grant
                    bahamut.questReward.grant = function(_player, reward)
                        grants[#grants + 1] = reward
                    end

                    -- The dispatch records the provenance the completion runs at; the reward
                    -- rides the transition, so a replayed completion must pay nothing.
                    bahamut.quest.clearCompletions(0x5c1)
                    bahamut.quest.armCompletion(player, owned, 'eventFinish')
                    completion(player, {}, owned)
                    outcome = 'unchanged'
                    bahamut.quest.armCompletion(player, owned, 'eventFinish')
                    completion(player, {}, owned)
                    bahamut.questReward.grant = oldGrant

                    assert(#grants == 1 and grants[1].gil == 3000,
                        'the guild report should pay 3000 gil exactly once, got ' .. #grants
                        .. ' grants')
                    assert(pearls == 1,
                        'the pearl call should be armed only on the applied transition')
                end)

                it('declares its two transition-keyed rewards and no others', function()
                    local rewards = rawget(quest, 'rewards')
                    assert(rewards, 'Treasures should declare its transition-keyed rewards')
                    assert(rewards['fisher:guild'] and rewards['fisher:guild'].gil == 3000
                        and rewards['fisher:guild'].exp == nil,
                        'the guild report pays 3000 gil at its own milestone')
                    assert(rewards['completion:event']
                        and rewards['completion:event'].exp == 200
                        and rewards['completion:event'].gil == 6000,
                        'the turn-in pays 200 exp and 6000 gil at its own milestone')
                    local count = 0
                    for _ in pairs(rewards) do count = count + 1 end

                    assert(count == 2,
                        'only the two order-safe beats are declared rewards, got ' .. count)
                end)

                it('keeps the recommendation for a later talk when the bag is full', function()
                    local completion
                    for _, section in ipairs(quest.sections) do
                        local zoneTable = section[bahamut.zone.LIMSA_LOMINSA]
                        if zoneTable and zoneTable.onFinish and zoneTable.onFinish['processEvent027'] then
                            completion = zoneTable.onFinish['processEvent027']
                            break
                        end
                    end

                    assert(completion, 'the recommendation scene must own a completion')
                    local transitions = {}
                    local owned =
                    {
                        questId = bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN,
                        getPhase = function() return 6 end,
                        getCounter = function() return 0 end,
                        getQuestFlag = function() return false end,
                        transition = function(_self, spec)
                            transitions[#transitions + 1] = spec
                            return 'applied'
                        end,
                        saveData = function() end,
                        updateENpcs = function() end,
                    }
                    local package =
                    {
                        capacity = 1,
                        stacks = { { itemId = bahamut.item.POTION, quantity = 1, quality = 1 } },
                        added = {},
                        getItemAtSlot = function(self, slot) return self.stacks[slot + 1] end,
                        addItem = function(self, itemId, quantity, quality)
                            self.added[#self.added + 1] = itemId
                            self.stacks[#self.stacks + 1] = { itemId = itemId, quantity = quantity, quality = quality }
                            return bahamut.invError.SUCCESS
                        end,
                    }
                    local messages = {}
                    local player =
                    {
                        getID = function() return 0x5c3 end,
                        getQuest = function() return owned end,
                        getCharVar = function() return 6 end,
                        getItemPackage = function() return package end,
                        sendGameMessage = function(_self, _master, messageId)
                            messages[#messages + 1] = messageId
                        end,
                    }
                    local graphic
                    local npc = { setQuestGraphic = function(_self, _player, value) graphic = value end }
                    local savedItemData = getItemData
                    local savedWorldMaster = getWorldMaster
                    _G.getItemData = function() return { maxStack = 99, isRare = false } end
                    _G.getWorldMaster = function() return {} end
                    local ok, err = pcall(function()
                        bahamut.quest.clearCompletions(player:getID())
                        bahamut.quest.armCompletion(player, owned, 'eventFinish')
                        completion(player, npc, owned, 'processEvent027', 'eventFinish', nil)
                        assert(#transitions == 0 and #package.added == 0 and graphic == nil,
                            'a full bag must keep the phase, the item and the marker')
                        assert(#messages == 1 and messages[1] == bahamut.gameMessage.INVENTORY_FULL,
                            'a refused advance must say the bag is full')

                        package.stacks = {}
                        bahamut.quest.armCompletion(player, owned, 'eventFinish')
                        completion(player, npc, owned, 'processEvent027', 'eventFinish', nil)
                        assert(#transitions == 1 and transitions[1].milestone == 'baderon:recommendation' and
                            #package.added == 1 and package.added[1] == bahamut.item.BADERONS_RECOMMENDATION,
                            'a later talk with room must advance and hand over the recommendation once')
                        assert(#messages == 2 and messages[2] == bahamut.gameMessage.OBTAIN_KEY_ITEM and
                            graphic == 0x0, 'the recommendation keeps its key item line and clears the marker')
                    end)
                    _G.getItemData = savedItemData
                    _G.getWorldMaster = savedWorldMaster
                    bahamut.quest.clearCompletions(player:getID())
                    assert(ok, err)
                end)

                -- The Zephyr Gate push confirms the duty before it starts; the answer
                -- arrives as the completion's trailing result, so the drive invokes the
                -- live section completion handler the dispatch routes to.
                local function driveZephyrConfirm(answer)
                    local events = {}
                    local calls = {}
                    local transitions = {}
                    -- Shared order log: delegates and transitions record onto one
                    -- timeline so their relative order is assertable.
                    local sequence = {}
                    local owned =
                    {
                        questId = bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN,
                        getPhase = function() return 48 end,
                        getCounter = function() return 0 end,
                        getQuestFlag = function() return false end,
                        setQuestFlag = function() end,
                        transition = function(_self, spec)
                            transitions[#transitions + 1] = spec
                            sequence[#sequence + 1] = 'transition:' .. spec.milestone
                            return 'applied'
                        end,
                        saveData = function() end,
                        updateENpcs = function() end,
                    }
                    local player =
                    {
                        getID = function() return 0x5c2 end,
                        getQuest = function() return owned end,
                        getCharVar = function() return 48 end,
                        currentArea =
                        {
                            createContentArea = function()
                                calls[#calls + 1] = 'createContentArea'
                                return
                                {
                                    getContentDirector = function()
                                        return { startDirector = function() end }
                                    end,
                                }
                            end,
                        },
                        addDirector = function() end,
                        setLoginDirector = function() end,
                        kickEvent = function() calls[#calls + 1] = 'kickEvent' end,
                        endEvent = function() calls[#calls + 1] = 'endEvent' end,
                    }
                    local npc =
                    {
                        getActorClassId = function()
                            return bahamut.enpcClass.ZEPHYR_TRIGGER
                        end,
                    }

                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    _G.callClientFunction = function(_player, _name, _target, _quest, eventName)
                        events[#events + 1] = eventName
                        sequence[#sequence + 1] = 'delegate:' .. eventName
                        return answer
                    end
                    _G.getWorldManager = function()
                        return
                        {
                            changeZoneContent = function()
                                calls[#calls + 1] = 'changeZoneContent'
                            end,
                        }
                    end

                    local zephyr
                    for _, section in ipairs(quest.sections) do
                        local npcs = section[bahamut.zone.LOWER_LA_NOSCEA]
                        if npcs and npcs.Seafld0_Push_Limsa_Entrance and npcs.onFinish then
                            zephyr = npcs.onFinish['contentsJoinAskInBasaClass']
                            break
                        end
                    end

                    assert(zephyr, 'the Zephyr Gate section must key the confirm completion')

                    -- The live route is a resumed-coroutine completion, so the armed
                    -- record carries coroutineComplete; the transition must inherit it.
                    bahamut.quest.clearCompletions(player:getID())
                    bahamut.quest.armCompletion(player, owned, 'coroutineComplete')
                    zephyr(player, npc, owned, 'contentsJoinAskInBasaClass', 'coroutineComplete', answer)
                    bahamut.quest.clearCompletions(player:getID())

                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldManager = oldGetWorldManager
                    return events, calls, transitions, sequence
                end

                local function containsCall(calls, needle)
                    for _, call in ipairs(calls) do
                        if call == needle then
                            return true
                        end
                    end

                    return false
                end

                local function indexOf(list, needle)
                    for index, value in ipairs(list) do
                        if value == needle then
                            return index
                        end
                    end

                    return nil
                end

                it('starts the escort duty only on an accepted Zephyr Gate confirm', function()
                    local events, calls, transitions, sequence = driveZephyrConfirm(1)
                    assert(#events == 1 and events[1] == 'processEvent604',
                        'an accepted confirm plays the duty greeting; got ' ..
                        table.concat(events, ','))
                    assert(#transitions == 1 and transitions[1].prog.to == 50,
                        'an accepted confirm advances the journal to 50')
                    assert(transitions[1].cause == 'coroutineComplete',
                        'escort:start must inherit the completion cause, got ' ..
                        tostring(transitions[1].cause))
                    assert(containsCall(calls, 'createContentArea') and
                        containsCall(calls, 'changeZoneContent'),
                        'an accepted confirm warps into the duty')

                    -- Prog only advances from a completed slice, so the delegate's
                    -- park must resume before escort:start records.
                    local delegateAt = indexOf(sequence, 'delegate:processEvent604')
                    local transitionAt = indexOf(sequence, 'transition:escort:start')
                    assert(delegateAt ~= nil and transitionAt ~= nil,
                        'both the delegate and the transition must be recorded; got ' ..
                        table.concat(sequence, ','))
                    assert(delegateAt < transitionAt,
                        'escort:start must record after processEvent604 resumes, got order ' ..
                        table.concat(sequence, ','))

                    local declinedEvents, declinedCalls, declinedTransitions =
                        driveZephyrConfirm(0)
                    assert(#declinedEvents == 0,
                        'a declined confirm plays nothing; got ' ..
                        table.concat(declinedEvents, ','))
                    assert(#declinedTransitions == 0,
                        'a declined confirm must not advance the journal')
                    assert(not containsCall(declinedCalls, 'createContentArea') and
                        not containsCall(declinedCalls, 'changeZoneContent'),
                        'a declined confirm must not create the duty area or warp; calls: ' ..
                        table.concat(declinedCalls, ','))
                    assert(containsCall(declinedCalls, 'endEvent'),
                        'a declined confirm still closes the window')
                end)

                it('hides the Isaudorel bubble during the reminder step only', function()
                    local route = findRoute(bahamut.zone.LIMSA_LOMINSA, 'Isaudorel')
                    assert(type(route) == 'table' and type(route.onSpawnGraphic) == 'function',
                        'Isaudorel must gate its spawn graphic on the errand counter')

                    local function graphicAt(msk)
                        return route.onSpawnGraphic(nil,
                            {
                                getCounter = function(_self, _index) return msk end,
                            })
                    end

                    assert(graphicAt(0) == 0x2, 'errand start shows the bubble')
                    assert(graphicAt(1) == nil, 'the reminder step hides the bubble')
                    assert(graphicAt(2) == 0x2, 'the follow-up step shows the bubble again')
                end)

                it('Seq 92 Baderon turn-in delegates the reward window before completing', function()
                    local turnIn
                    for _, section in ipairs(quest.sections) do
                        local npcs = section[bahamut.zone.LIMSA_LOMINSA]
                        if npcs and npcs.onFinish and npcs.onFinish['processEventComplete'] and
                            section.check and section.check(nil, 92) then
                            turnIn = npcs.onFinish['processEventComplete']
                        end
                    end

                    assert(turnIn ~= nil, 'Baderon must register a Seq 92 turn-in')

                    local events, sequence = {}, {}
                    local completed, graphic, transitioned
                    local owned =
                    {
                        transition = function(_self, spec)
                            assert(spec.milestone == 'completion:event')
                            transitioned = spec
                            sequence[#sequence + 1] = 'transition:' .. spec.milestone
                            return 'applied'
                        end,
                    }
                    local npc = { setQuestGraphic = function(_self, _player, value) graphic = value end }
                    local player =
                    {
                        completeQuest = function(_self, questId) completed = questId end,
                        getCharVar = function() return 92 end,
                    }
                    local oldCallClientFunction = _G.callClientFunction
                    local oldQuestRewardGrant = bahamut.questReward.grant
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName, ...)
                        events[#events + 1] = { name = eventName, args = { ... } }
                        sequence[#sequence + 1] = 'delegateEvent:' .. tostring(eventName)
                    end
                    bahamut.questReward.grant = function() end

                    -- The live route is a resumed-coroutine completion, so the armed
                    -- record carries coroutineComplete; the transition must inherit it.
                    bahamut.quest.armCompletion(player, owned, 'coroutineComplete')
                    turnIn(player, npc, owned)
                    bahamut.quest.resetCompletions()

                    _G.callClientFunction = oldCallClientFunction
                    bahamut.questReward.grant = oldQuestRewardGrant

                    -- The panel prints its first argument as the exp, so it reads the
                    -- declared reward the grant pays.
                    assert(events[1] and events[1].name == 'sqrwa' and events[1].args[1] == 200 and
                        events[1].args[2] == 1 and events[1].args[3] == 1 and events[1].args[4] == 2,
                        'the turn-in must delegate sqrwa with args 200, 1, 1, 2 before completing')
                    assert(completed == bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN,
                        'the turn-in must complete Treasures of the Main by its quest id enum')
                    assert(graphic == nil,
                        'the turn-in handler makes no quest graphic write of its own')
                    assert(transitioned.cause == 'coroutineComplete',
                        'completion:event must inherit the completion cause, got ' ..
                        tostring(transitioned.cause))

                    local sqrwaAt, transitionAt
                    for index, call in ipairs(sequence) do
                        if call == 'delegateEvent:sqrwa' then sqrwaAt = sqrwaAt or index end

                        if call == 'transition:completion:event' then transitionAt = transitionAt or index end
                    end

                    assert(sqrwaAt ~= nil and transitionAt ~= nil and sqrwaAt < transitionAt,
                        'completion:event must record after sqrwa, sequence: ' .. table.concat(sequence, ','))
                end)
            end)
        end,
    },
}

for _, row in ipairs(dispatchRows) do
    describe(row.name, function()
        row.spec(row)
    end)
end
