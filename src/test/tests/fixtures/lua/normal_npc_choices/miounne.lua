dofile('scripts/zones/Gridania/DefaultActions.lua')

for _, scenario in ipairs({ 'first', 'second', 'dialogue', 'guide', 'cancel', 'stale', 'missing', 'mandatory' }) do
    bahamut.questDispatch.reset()
    local miounne = dofile('scripts/zones/Gridania/npcs/Miounne.lua')
    local fired = {}
    local eligible = { true, true }
    local owned = {}
    local live = true
    local npc =
    {
        getActorClassId = function() return 1000230 end,
        getID = function() return 123 end,
        setQuestGraphic = function() end,
    }
    local player =
    {
        characterId = 256,
        getZoneId = function() return bahamut.zone.GRIDANIA end,
        getEventName = function() return 'talkDefault' end,
        getEventType = function() return 1 end,
        getCharVar = function() return 0 end,
        getEventResult = function() return nil end,
        hasQuest = function(_self, id) return owned[id] ~= nil end,
        getQuest = function(_self, id) return owned[id] end,
        getActorInInstance = function() if live then return npc end end,
        endEvent = function() end,
    }
    getStaticActor = function(name) return { actorName = name } end
    getStaticActorById = function(id) return { actorId = id } end
    bahamut.cityGuides = bahamut.cityGuides or {}
    bahamut.cityGuides.talk = function() fired[#fired + 1] = 'guide' end
    for index = 1, 2 do
        local quest = Quest:new(999800 + index)
        quest:addOffer(
            {
                check = function() return eligible[index] end,
                [bahamut.zone.GRIDANIA] =
                {
                    Miounne = { onTrigger = function() fired[#fired + 1] = index end },
                },
            })
    end

    if scenario == 'mandatory' then
        local quest = Quest:new(999803)
        owned[999803] = { getPhase = function() return 1 end }
        quest:addSection(
            {
                [bahamut.zone.GRIDANIA] =
                {
                    Miounne =
                    {
                        mandatory = true,
                        onTrigger = function() fired[#fired + 1] = 'mandatory' end,
                    },
                },
            })
    end

    callClientFunction = function(_player, name, first, second, third, fourth)
        assert(scenario ~= 'mandatory', 'mandatory scenes do not open the chooser')
        if name == 'delegateEvent' then
            assert(second.actorName == 'DftFst' and third == 'defaultTalkWithMiounne_001')
            fired[#fired + 1] = 'dialogue'
            return
        end

        assert(name == 'switchEvent' and #fired == 0)
        assert(first.actorId ~= second.actorId and third.actorName == 'Trl0g1' and fourth.actorName == 'DftFst')
        if scenario == 'cancel' then return -1 end

        if scenario == 'stale' then eligible[1] = false end

        if scenario == 'missing' then live = false end

        return 0, scenario == 'second' and 2 or (scenario == 'dialogue' and 4 or (scenario == 'guide' and 3 or 1))
    end
    miounne.onSpawn(player, npc)
    miounne.onEventStarted(player, npc)
    if scenario == 'cancel' or scenario == 'stale' or scenario == 'missing' then
        assert(#fired == 0, 'cancel and stale selections cannot substitute a route')
    else
        assert(#fired == 1)
        assert(fired[1] == (scenario == 'first' and 1 or
            (scenario == 'second' and 2 or scenario)))
    end
end

-- Distinct same-priority active quests stay selectable, and completion follows
-- the selected section rather than a one-winner lookup.
for _, scenario in ipairs({ 'active_first', 'active_second', 'phase_stale', 'progress_stale', 'new_mandatory' }) do
    bahamut.questDispatch.reset()
    local miounne = dofile('scripts/zones/Gridania/npcs/Miounne.lua')
    local fired, completed, owned = {}, {}, {}
    local phase, progress = 1, 0
    local npc =
    {
        getActorClassId = function() return 1000230 end,
        getID = function() return 321 end,
        setQuestGraphic = function() end,
    }
    local player =
    {
        characterId = 257,
        getZoneId = function() return bahamut.zone.GRIDANIA end,
        getEventName = function() return 'talkDefault' end,
        getEventType = function() return 1 end,
        getCharVar = function() return progress end,
        getEventResult = function() return nil end,
        hasQuest = function(_self, id) return owned[id] ~= nil end,
        getQuest = function(_self, id) return owned[id] end,
        getActorInInstance = function() return npc end,
        endEvent = function() end,
    }
    for index = 1, 2 do
        local questId = 999810 + index
        local quest = Quest:new(questId)
        owned[questId] = { getPhase = function() return phase end, updateENpcs = function() end }
        quest:addSection(
            {
                [bahamut.zone.GRIDANIA] =
                {
                    Miounne =
                    {
                        onTrigger = function()
                            fired[#fired + 1] = index
                            bahamut.questDispatch.tryRouteCoroutineComplete(player, npc, 'Miounne', 'choiceScene')
                        end,
                        onFinish = function(_player, _npc, active, eventName, cause)
                            assert(active == owned[questId] and eventName == 'choiceScene' and cause == 'coroutineComplete')
                            completed[#completed + 1] = index
                        end,
                    },
                },
            })
    end

    callClientFunction = function(_player, name)
        assert(name == 'switchEvent' and #fired == 0 and #completed == 0)
        if scenario == 'phase_stale' then phase = phase + 1 end

        if scenario == 'progress_stale' then progress = progress + 1 end

        if scenario == 'new_mandatory' then
            local quest = Quest:new(999813)
            owned[999813] = { getPhase = function() return 1 end }
            quest:addSection(
                {
                    [bahamut.zone.GRIDANIA] =
                    {
                        Miounne = { mandatory = true, onTrigger = function() error('a stale menu must not substitute a mandatory scene') end },
                    },
                })
        end

        return 0, scenario == 'active_first' and 1 or 2
    end
    miounne.onEventStarted(player, npc)
    if scenario == 'active_first' or scenario == 'active_second' then
        local expected = scenario == 'active_first' and 1 or 2
        assert(#fired == 1 and fired[1] == expected and #completed == 1 and completed[1] == expected)
    else
        assert(#fired == 0 and #completed == 0, 'stale state cannot execute or complete any candidate')
    end
end
